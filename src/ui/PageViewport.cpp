// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/PageViewport.h"

#include "render/PageTileCache.h"

#include <QEvent>
#include <QPainter>
#include <QPaintEvent>

#include <algorithm>
#include <cmath>

namespace {
constexpr qreal kPageGap = 14.0;
constexpr qreal kCanvasPadding = PageViewport::canvasPadding();
} // namespace

PageViewport::PageViewport(PageTileCache* cache, QWidget* parent)
    : QWidget(parent)
    , m_cache(cache)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void PageViewport::setDocumentPages(const QList<QSizeF>& pageSizesPt, double scale)
{
    m_pageSizesPt = pageSizesPt;
    m_scale = std::max(0.05, scale);
    m_message.clear();
    rebuildLayout();
    updateGeometry();
    resize(m_contentSize);
    update();
}

void PageViewport::setScale(double scale)
{
    const double clamped = std::max(0.05, scale);
    if (std::abs(clamped - m_scale) < 1e-6) {
        return;
    }
    m_scale = clamped;
    if (m_pageSizesPt.isEmpty()) {
        return;
    }
    rebuildLayout();
    updateGeometry();
    resize(m_contentSize);
    update();
}

void PageViewport::setMessage(const QString& text)
{
    m_pageSizesPt.clear();
    m_layouts.clear();
    m_contentSize = QSize();
    m_message = text;
    updateGeometry();
    update();
}

void PageViewport::updatePage(int pageIndex)
{
    if (pageIndex < 0 || pageIndex >= m_layouts.size()) {
        return;
    }
    update(pageRect(pageIndex).toAlignedRect().adjusted(-2, -2, 2, 2));
}

QSizeF PageViewport::pageSizePt(int pageIndex) const noexcept
{
    if (pageIndex < 0 || pageIndex >= m_pageSizesPt.size()) {
        return {};
    }
    return m_pageSizesPt[pageIndex];
}

qreal PageViewport::pageTop(int pageIndex) const noexcept
{
    if (pageIndex < 0 || pageIndex >= m_layouts.size()) {
        return 0.0;
    }
    return m_layouts[pageIndex].top;
}

QList<int> PageViewport::neededPagesForRect(const QRect& visibleRect, int* currentPageOut) const
{
    QList<int> result;
    const int count = static_cast<int>(m_layouts.size());
    if (count == 0) {
        if (currentPageOut) {
            *currentPageOut = -1;
        }
        return result;
    }

    const qreal topY = visibleRect.top();
    const qreal bottomY = visibleRect.bottom();
    const int firstVisible = firstPageAtY(topY);

    int lastVisible = firstVisible;
    while (lastVisible + 1 < count && m_layouts[lastVisible + 1].top <= bottomY) {
        ++lastVisible;
    }

    if (currentPageOut) {
        const qreal centerY = visibleRect.center().y();
        *currentPageOut = firstPageAtY(centerY);
    }

    const double dpr = devicePixelRatioF();
    auto needsRender = [&](int idx) {
        if (idx < 0 || idx >= count || !m_cache) {
            return false;
        }
        return !m_cache->contains(PageCacheKey::make(idx, m_scale, dpr));
    };

    // Push prefetch pages first so LIFO pops visible pages first.
    if (lastVisible + 1 < count && needsRender(lastVisible + 1)) {
        result.append(lastVisible + 1);
    }
    if (firstVisible - 1 >= 0 && needsRender(firstVisible - 1)) {
        result.append(firstVisible - 1);
    }
    for (int i = lastVisible; i >= firstVisible; --i) {
        if (needsRender(i)) {
            result.append(i);
        }
    }

    return result;
}

QSize PageViewport::sizeHint() const
{
    if (!m_contentSize.isEmpty()) {
        return m_contentSize;
    }
    return QSize(400, 300);
}

void PageViewport::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::DevicePixelRatioChange) {
        emit devicePixelRatioChanged(devicePixelRatioF());
    }
}

void PageViewport::paintEvent(QPaintEvent* event)
{
    QPainter painter(this);
    const QRect dirtyRect = event->rect();
    painter.fillRect(dirtyRect, QColor(224, 224, 224));

    if (m_layouts.isEmpty()) {
        if (!m_message.isEmpty()) {
            painter.setPen(palette().windowText().color());
            painter.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, m_message);
        }
        return;
    }

    const double dpr = devicePixelRatioF();
    const int count = static_cast<int>(m_layouts.size());
    const int firstIdx = firstPageAtY(dirtyRect.top());

    for (int i = firstIdx; i < count; ++i) {
        const QRectF r = pageRect(i);
        if (r.top() > dirtyRect.bottom()) {
            break;
        }

        // White page background + subtle border
        painter.fillRect(r, Qt::white);

        if (m_cache) {
            const auto cached = m_cache->get(PageCacheKey::make(i, m_scale, dpr));
            if (cached.has_value()) {
                painter.drawImage(r, *cached);
            }
        }

        painter.setPen(QColor(170, 170, 170));
        painter.drawRect(r);
    }
}

void PageViewport::rebuildLayout()
{
    m_layouts.clear();
    m_layouts.reserve(m_pageSizesPt.size());

    qreal y = kCanvasPadding;
    qreal maxWidth = 0.0;

    for (const QSizeF& pt : m_pageSizesPt) {
        const qreal w = std::max(1.0, std::round(pt.width() * m_scale));
        const qreal h = std::max(1.0, std::round(pt.height() * m_scale));
        m_layouts.push_back(PageLayout{y, w, h});
        maxWidth = std::max(maxWidth, w);
        y += h + kPageGap;
    }

    if (!m_layouts.isEmpty()) {
        y = y - kPageGap + kCanvasPadding;
    }

    m_contentSize = QSize(
        static_cast<int>(std::ceil(maxWidth + 2.0 * kCanvasPadding)),
        static_cast<int>(std::ceil(y)));
}

QRectF PageViewport::pageRect(int pageIndex) const noexcept
{
    const PageLayout& layout = m_layouts[pageIndex];
    const qreal x = std::max(kCanvasPadding, (static_cast<qreal>(width()) - layout.width) * 0.5);
    return QRectF(x, layout.top, layout.width, layout.height);
}

int PageViewport::firstPageAtY(qreal y) const noexcept
{
    const auto it = std::lower_bound(
        m_layouts.cbegin(),
        m_layouts.cend(),
        y,
        [](const PageLayout& layout, qreal targetY) { return layout.bottom() < targetY; });
    if (it == m_layouts.cend()) {
        return std::max(0, static_cast<int>(m_layouts.size()) - 1);
    }
    return static_cast<int>(std::distance(m_layouts.cbegin(), it));
}
