// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/ThumbnailListView.h"

#include "ui/ThumbnailDelegate.h"
#include "ui/ThumbnailModel.h"

#include <QAbstractItemView>
#include <QEvent>
#include <QFrame>
#include <QItemSelectionModel>
#include <QModelIndex>
#include <QMouseEvent>
#include <QRect>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShowEvent>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr int kThumbnailBufferPages = 3;
} // namespace

ThumbnailListView::ThumbnailListView(PageTileCache* cache, QWidget* parent)
    : QListView(parent)
    , m_model(new ThumbnailModel(cache, this))
    , m_delegate(new ThumbnailDelegate(m_model, this))
{
    setModel(m_model);
    setItemDelegate(m_delegate);

    setViewMode(QListView::ListMode);
    setFlow(QListView::TopToBottom);
    setWrapping(false);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setUniformItemSizes(false);
    setMouseTracking(true);
    setFrameShape(QFrame::NoFrame);
    setSpacing(0);

    const double rawDpr = devicePixelRatioF();
    m_lastDpr = std::isfinite(rawDpr) ? std::max(1.0, rawDpr) : 1.0;
    m_model->setDevicePixelRatio(m_lastDpr);

    m_demandTimer.setSingleShot(true);
    m_demandTimer.setInterval(16);
    connect(&m_demandTimer, &QTimer::timeout, this, &ThumbnailListView::demandChanged);

    if (QScrollBar* vbar = verticalScrollBar()) {
        connect(vbar, &QScrollBar::valueChanged, this, [this](int) {
            scheduleDemandUpdate();
        });
    }

    if (QItemSelectionModel* selModel = selectionModel()) {
        connect(
            selModel,
            &QItemSelectionModel::currentChanged,
            this,
            [this](const QModelIndex& current, const QModelIndex&) {
                if (!m_syncingCurrentPage && current.isValid()) {
                    emit pageSelected(current.row());
                }
            });
    }

    connect(this, &QAbstractItemView::clicked, this, [this](const QModelIndex& index) {
        if (std::exchange(m_suppressNextClick, false)) {
            return;
        }
        if (!m_syncingCurrentPage && index.isValid()) {
            emit pageSelected(index.row());
        }
    });
}

void ThumbnailListView::setDocumentPages(const QList<QSizeF>& pageSizesPt)
{
    m_syncingCurrentPage = true;
    m_model->setDocumentPages(pageSizesPt);
    clearSelection();
    if (QScrollBar* vbar = verticalScrollBar()) {
        vbar->setValue(0);
    }
    m_syncingCurrentPage = false;

    syncDevicePixelRatio();
    scheduleDemandUpdate();
}

void ThumbnailListView::clear()
{
    m_demandTimer.stop();
    m_syncingCurrentPage = true;
    clearSelection();
    m_model->clear();
    m_syncingCurrentPage = false;
}

void ThumbnailListView::setCurrentPage(int pageIndex)
{
    const int count = m_model->pageCount();
    if (count <= 0) {
        return;
    }

    const int clamped = std::clamp(pageIndex, 0, count - 1);
    const QModelIndex idx = m_model->index(clamped, 0);

    m_syncingCurrentPage = true;
    if (QItemSelectionModel* selModel = selectionModel()) {
        selModel->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
    scrollTo(idx, QAbstractItemView::EnsureVisible);
    m_syncingCurrentPage = false;
}

void ThumbnailListView::notifyThumbnailReady(int pageIndex)
{
    m_model->notifyThumbnailReady(pageIndex);
}

QList<int> ThumbnailListView::neededVisiblePages() const
{
    const int count = m_model ? m_model->pageCount() : 0;
    if (count <= 0 || !viewport() || viewport()->height() <= 0) {
        return {};
    }

    const QRect vpRect = viewport()->rect();

    int lo = 0;
    int hi = count - 1;
    int firstVisible = count;
    bool layoutReady = true;
    while (lo <= hi) {
        const int mid = lo + (hi - lo) / 2;
        const QRect r = visualRect(m_model->index(mid, 0));
        if (r.isEmpty()) {
            layoutReady = false;
            break;
        }
        if (r.bottom() >= vpRect.top()) {
            firstVisible = mid;
            hi = mid - 1;
        } else {
            lo = mid + 1;
        }
    }

    if (!layoutReady) {
        firstVisible = 0;
    } else if (firstVisible >= count) {
        firstVisible = count - 1;
    }

    int lastVisible = firstVisible;
    if (!layoutReady) {
        lastVisible = std::min(count - 1, firstVisible + 8);
    } else {
        for (int row = firstVisible; row < count; ++row) {
            const QRect r = visualRect(m_model->index(row, 0));
            if (r.isEmpty()) {
                lastVisible = std::min(count - 1, firstVisible + 8);
                break;
            }
            if (r.top() > vpRect.bottom()) {
                break;
            }
            lastVisible = row;
        }
    }

    const int startRow = std::max(0, firstVisible - kThumbnailBufferPages);
    const int endRow = std::min(count - 1, lastVisible + kThumbnailBufferPages);

    QList<int> needed;
    needed.reserve(endRow - startRow + 1);
    for (int row = startRow; row <= endRow; ++row) {
        if (!m_model->hasThumbnail(row)) {
            needed.append(row);
        }
    }
    return needed;
}

double ThumbnailListView::currentDevicePixelRatio() const noexcept
{
    return m_lastDpr;
}

void ThumbnailListView::resizeEvent(QResizeEvent* event)
{
    QListView::resizeEvent(event);
    if (event && event->size().width() != event->oldSize().width()) {
        scheduleDelayedItemsLayout();
    }
    scheduleDemandUpdate();
}

void ThumbnailListView::showEvent(QShowEvent* event)
{
    QListView::showEvent(event);
    syncDevicePixelRatio();
    scheduleDemandUpdate();
}

void ThumbnailListView::changeEvent(QEvent* event)
{
    QListView::changeEvent(event);
    if (event && event->type() == QEvent::DevicePixelRatioChange) {
        syncDevicePixelRatio();
    }
}

void ThumbnailListView::mousePressEvent(QMouseEvent* event)
{
    const QModelIndex prev = currentIndex();
    QListView::mousePressEvent(event);
    m_suppressNextClick = (currentIndex() != prev);
}

void ThumbnailListView::syncDevicePixelRatio()
{
    const double rawDpr = devicePixelRatioF();
    const double dpr = std::isfinite(rawDpr) ? std::max(1.0, rawDpr) : 1.0;
    if (std::abs(dpr - m_lastDpr) < 1e-3) {
        return;
    }
    m_lastDpr = dpr;
    m_model->setDevicePixelRatio(dpr);
    scheduleDemandUpdate();
}
