// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/DocumentView.h"

#include "ui/PageViewport.h"
#include "ui/ZoomHelpers.h"

#include <QEvent>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

DocumentView::DocumentView(
    PageTileCache* cache,
    ZoomMode defaultZoomMode,
    double defaultZoomPercent,
    QWidget* parent)
    : QScrollArea(parent)
    , m_viewport(new PageViewport(cache, this))
    , m_defaultZoomMode(defaultZoomMode)
    , m_defaultZoomPercent(std::clamp(defaultZoomPercent, kMinZoomPercent, kMaxZoomPercent))
    , m_zoomMode(defaultZoomMode)
    , m_zoomPercent(m_defaultZoomPercent)
{
    setWidget(m_viewport);
    setWidgetResizable(true);
    setAlignment(Qt::AlignCenter);
    viewport()->installEventFilter(this);

    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        if (!m_suppressScrollScheduling) {
            emit visiblePagesChanged(true);
        }
    });
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        if (!m_suppressScrollScheduling) {
            emit visiblePagesChanged(true);
        }
    });
    connect(m_viewport, &PageViewport::devicePixelRatioChanged, this, [this](double) {
        emit visiblePagesChanged(true);
    });
    connect(m_viewport, &PageViewport::pageTextRequested, this, &DocumentView::pageTextRequested);
    connect(m_viewport, &PageViewport::selectionChanged, this, &DocumentView::selectionChanged);
    connect(m_viewport, &PageViewport::copyRequested, this, &DocumentView::copyRequested);
    connect(m_viewport, &PageViewport::saveImageRequested, this, &DocumentView::saveImageRequested);
    connect(m_viewport, &PageViewport::dragAutoScrollRequested, this, &DocumentView::handleAutoScroll);
}

void DocumentView::setDocumentPages(const QList<QSizeF>& pageSizesPt)
{
    m_currentPage = 0;
    m_zoomMode = m_defaultZoomMode;
    m_zoomPercent = m_defaultZoomPercent;

    setWidgetResizable(false);
    m_viewport->setDocumentPages(pageSizesPt, kBaseScale * (m_zoomPercent / 100.0));

    if (m_zoomMode != ZoomMode::Custom) {
        if (const auto fitPercent = computeFitZoomPercent(m_zoomMode); fitPercent.has_value()) {
            m_zoomPercent = *fitPercent;
            m_applyingFitZoom = true;
            m_viewport->setScale(kBaseScale * (m_zoomPercent / 100.0));
            m_applyingFitZoom = false;
        }
    }

    {
        const QScopedValueRollback<bool> scrollGuard(m_suppressScrollScheduling, true);
        verticalScrollBar()->setValue(0);
        horizontalScrollBar()->setValue(0);
    }

    emit zoomStateChanged(m_zoomPercent, m_zoomMode);
}

void DocumentView::showMessage(const QString& text, bool resetZoomState)
{
    m_currentPage = 0;
    if (resetZoomState) {
        m_zoomMode = m_defaultZoomMode;
        m_zoomPercent = m_defaultZoomPercent;
        emit zoomStateChanged(m_zoomPercent, m_zoomMode);
    }
    setWidgetResizable(true);
    m_viewport->setMessage(text);
}

void DocumentView::updatePage(int pageIndex)
{
    m_viewport->updatePage(pageIndex);
}

void DocumentView::setPageText(int pageIndex, const PageText& pageText)
{
    m_viewport->setPageText(pageIndex, pageText);
}

void DocumentView::setPageImages(int pageIndex, const QList<PageImageRegion>& images)
{
    m_viewport->setPageImages(pageIndex, images);
}

bool DocumentView::hasSelection() const noexcept
{
    return m_viewport->hasSelection();
}

QString DocumentView::selectedText() const
{
    return m_viewport->selectedText();
}

void DocumentView::selectAllOnCurrentPage()
{
    if (m_viewport->pageCount() > 0) {
        m_viewport->selectAllOnPage(m_currentPage);
    }
}

void DocumentView::goToPage(int pageIndex)
{
    const int count = m_viewport->pageCount();
    if (count <= 0) {
        return;
    }

    const int clamped = std::clamp(pageIndex, 0, count - 1);
    const int targetY = std::max(
        0,
        static_cast<int>(std::round(m_viewport->pageTop(clamped) - PageViewport::canvasPadding())));

    QScrollBar* vBar = verticalScrollBar();
    {
        const QScopedValueRollback<bool> scrollGuard(m_suppressScrollScheduling, true);
        vBar->setValue(std::clamp(targetY, vBar->minimum(), vBar->maximum()));
    }

    m_currentPage = clamped;
    emit visiblePagesChanged(false);
}

void DocumentView::zoomIn(const std::optional<QPointF>& viewportAnchor)
{
    if (m_viewport->pageCount() <= 0) {
        return;
    }
    setCustomZoomPercent(nextZoomStep(m_zoomPercent), viewportAnchor);
}

void DocumentView::zoomOut(const std::optional<QPointF>& viewportAnchor)
{
    if (m_viewport->pageCount() <= 0) {
        return;
    }
    setCustomZoomPercent(prevZoomStep(m_zoomPercent), viewportAnchor);
}

void DocumentView::setCustomZoomPercent(double zoomPercent, const std::optional<QPointF>& viewportAnchor)
{
    m_zoomMode = ZoomMode::Custom;
    applyZoomPercent(zoomPercent, viewportAnchor);
}

void DocumentView::setFitMode(ZoomMode mode)
{
    m_zoomMode = mode;
    if (m_zoomMode == ZoomMode::Custom) {
        emit zoomStateChanged(m_zoomPercent, m_zoomMode);
    } else {
        applyFitZoomIfActive();
    }
}

void DocumentView::resetZoom()
{
    m_zoomMode = m_defaultZoomMode;
    m_zoomPercent = m_defaultZoomPercent;
    emit zoomStateChanged(m_zoomPercent, m_zoomMode);
}

QList<int> DocumentView::neededPages(int* currentPageOut) const
{
    const QRect visibleRect(
        horizontalScrollBar()->value(),
        verticalScrollBar()->value(),
        viewport()->width(),
        viewport()->height());
    return m_viewport->neededPagesForRect(visibleRect, currentPageOut);
}

void DocumentView::setCurrentPage(int pageIndex)
{
    m_currentPage = pageIndex;
}

int DocumentView::pageCount() const noexcept
{
    return m_viewport->pageCount();
}

double DocumentView::scale() const noexcept
{
    return m_viewport->scale();
}

double DocumentView::viewportDevicePixelRatio() const
{
    return m_viewport->devicePixelRatioF();
}

bool DocumentView::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == viewport()) {
        if (event->type() == QEvent::Resize) {
            if (!m_applyingFitZoom) {
                applyFitZoomIfActive();
            }
            emit visiblePagesChanged(true);
        } else if (event->type() == QEvent::Wheel) {
            auto* wheelEvent = static_cast<QWheelEvent*>(event);
            if ((wheelEvent->modifiers() & Qt::ControlModifier) != 0 && m_viewport->pageCount() > 0) {
                const int deltaY = wheelEvent->angleDelta().y();
                if (deltaY != 0) {
                    if (deltaY > 0) {
                        zoomIn(wheelEvent->position());
                    } else {
                        zoomOut(wheelEvent->position());
                    }
                    wheelEvent->accept();
                    return true;
                }
            }
        }
    }
    return QScrollArea::eventFilter(watched, event);
}

void DocumentView::applyZoomPercent(double zoomPercent, const std::optional<QPointF>& viewportAnchor)
{
    m_zoomPercent = std::clamp(zoomPercent, kMinZoomPercent, kMaxZoomPercent);
    emit zoomStateChanged(m_zoomPercent, m_zoomMode);
    if (m_viewport->pageCount() <= 0) {
        return;
    }
    applyScale(kBaseScale * (m_zoomPercent / 100.0), viewportAnchor);
}

void DocumentView::applyScale(double newScale, const std::optional<QPointF>& viewportAnchor)
{
    if (std::abs(newScale - m_viewport->scale()) < 1e-6) {
        return;
    }

    QScrollBar* hBar = horizontalScrollBar();
    QScrollBar* vBar = verticalScrollBar();
    const QSize vpSize = viewport()->size();
    const QPointF anchor = viewportAnchor.value_or(
        QPointF(static_cast<qreal>(vpSize.width()) * 0.5, static_cast<qreal>(vpSize.height()) * 0.5));

    const int oldWidth = m_viewport->width();
    const int oldHeight = m_viewport->height();
    const QPointF docAnchor = anchor - QPointF(m_viewport->pos());
    const double clampedDocX = std::clamp(
        static_cast<double>(docAnchor.x()), 0.0, static_cast<double>(std::max(0, oldWidth)));
    const double clampedDocY = std::clamp(
        static_cast<double>(docAnchor.y()), 0.0, static_cast<double>(std::max(0, oldHeight)));
    const double normX = oldWidth > 0 ? clampedDocX / static_cast<double>(oldWidth) : 0.0;
    const double normY = oldHeight > 0 ? clampedDocY / static_cast<double>(oldHeight) : 0.0;

    {
        const QScopedValueRollback<bool> scrollGuard(m_suppressScrollScheduling, true);

        m_viewport->setScale(newScale);

        const int newWidth = m_viewport->width();
        const int newHeight = m_viewport->height();
        if (oldWidth > 0 && newWidth > 0) {
            const int targetH = static_cast<int>(std::round(normX * static_cast<double>(newWidth) - anchor.x()));
            hBar->setValue(std::clamp(targetH, hBar->minimum(), hBar->maximum()));
        }
        if (oldHeight > 0 && newHeight > 0) {
            const int targetV = static_cast<int>(std::round(normY * static_cast<double>(newHeight) - anchor.y()));
            vBar->setValue(std::clamp(targetV, vBar->minimum(), vBar->maximum()));
        }
    }

    emit visiblePagesChanged(true);
}

void DocumentView::applyFitZoomIfActive()
{
    if (m_applyingFitZoom || m_zoomMode == ZoomMode::Custom || m_viewport->pageCount() <= 0) {
        return;
    }

    if (const auto fitPercent = computeFitZoomPercent(m_zoomMode); fitPercent.has_value()) {
        m_applyingFitZoom = true;
        applyZoomPercent(*fitPercent);
        m_applyingFitZoom = false;
    }
}

std::optional<double> DocumentView::computeFitZoomPercent(ZoomMode mode) const
{
    if (mode == ZoomMode::Custom || m_viewport->pageCount() <= 0) {
        return std::nullopt;
    }

    const int pageIdx = std::clamp(m_currentPage, 0, m_viewport->pageCount() - 1);
    const QSize maxVp = maximumViewportSize();
    const QSize vpSize = (maxVp.width() > 0 && maxVp.height() > 0)
        ? maxVp
        : viewport()->size();
    return ::computeFitZoomPercent(
        mode,
        m_viewport->pageSizePt(pageIdx),
        m_viewport->pageCount(),
        vpSize,
        verticalScrollBar()->sizeHint().width(),
        PageViewport::canvasPadding());
}

void DocumentView::handleAutoScroll(const QPoint& globalPos)
{
    if (m_viewport->pageCount() <= 0) {
        return;
    }
    QWidget* vp = viewport();
    const QPoint vpPos = vp->mapFromGlobal(globalPos);
    constexpr int kEdgeMargin = 24;
    int deltaY = 0;
    if (vpPos.y() < kEdgeMargin) {
        deltaY = -std::clamp(kEdgeMargin - vpPos.y(), 6, 48);
    } else if (vpPos.y() > vp->height() - kEdgeMargin) {
        deltaY = std::clamp(vpPos.y() - (vp->height() - kEdgeMargin), 6, 48);
    }
    if (deltaY != 0) {
        QScrollBar* vBar = verticalScrollBar();
        const int oldVal = vBar->value();
        vBar->setValue(std::clamp(oldVal + deltaY, vBar->minimum(), vBar->maximum()));
        if (vBar->value() != oldVal) {
            m_viewport->updateDragSelection(m_viewport->mapFromGlobal(globalPos));
        }
    }
}
