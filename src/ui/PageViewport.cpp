// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/PageViewport.h"

#include "render/PageTileCache.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
constexpr qreal kPageGap = 14.0;
constexpr qreal kCanvasPadding = PageViewport::canvasPadding();
constexpr qsizetype kMaxCachedTextPages = 64;

bool isWordChar(QChar ch) noexcept
{
    return ch.isLetterOrNumber() || ch == QLatin1Char('_');
}

// Returns the character index closest to pagePt, or -1 if no character rects exist.
// If exactHitOut is non-null, it is set true when pagePt lies directly inside a char box.
int hitTestCharIndex(const PageText& pageText, const QPointF& pagePt, bool* exactHitOut = nullptr)
{
    if (exactHitOut) {
        *exactHitOut = false;
    }
    const qsizetype count = pageText.charRectsPt.size();
    if (count == 0) {
        return -1;
    }

    int bestIdx = -1;
    double bestDistY = std::numeric_limits<double>::max();
    double bestDistX = std::numeric_limits<double>::max();

    for (qsizetype i = 0; i < count; ++i) {
        const QRectF& r = pageText.charRectsPt[i];
        if (r.isEmpty()) {
            continue;
        }
        if (r.contains(pagePt)) {
            if (exactHitOut) {
                *exactHitOut = true;
            }
            return static_cast<int>(i);
        }

        const double dy = (pagePt.y() < r.top()) ? (r.top() - pagePt.y())
                        : (pagePt.y() > r.bottom()) ? (pagePt.y() - r.bottom()) : 0.0;
        const double dx = (pagePt.x() < r.left()) ? (r.left() - pagePt.x())
                        : (pagePt.x() > r.right()) ? (pagePt.x() - r.right()) : 0.0;

        // Prioritize the closest line vertically, then closest character horizontally.
        if (dy < bestDistY - 1.0 || (std::abs(dy - bestDistY) <= 1.0 && dx < bestDistX)) {
            bestDistY = dy;
            bestDistX = dx;
            bestIdx = static_cast<int>(i);
        }
    }

    return bestIdx;
}

// Returns the caret index in [0, text.size()] closest to pagePt.
int hitTestCaretIndex(const PageText& pageText, const QPointF& pagePt, bool* exactHitOut = nullptr)
{
    const int idx = hitTestCharIndex(pageText, pagePt, exactHitOut);
    if (idx < 0) {
        return 0;
    }
    const bool rightHalf = pagePt.x() > pageText.charRectsPt[idx].center().x();
    int caret = rightHalf ? idx + 1 : idx;
    if (caret > 0 && caret < pageText.text.size() && pageText.text[caret].isLowSurrogate()) {
        caret = rightHalf ? caret + 1 : caret - 1;
    }
    return caret;
}

} // namespace

PageViewport::PageViewport(PageTileCache* cache, QWidget* parent)
    : QWidget(parent)
    , m_cache(cache)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);

    m_autoScrollTimer.setInterval(30);
    connect(&m_autoScrollTimer, &QTimer::timeout, this, [this]() {
        if (!m_selecting || (QApplication::mouseButtons() & Qt::LeftButton) == 0) {
            m_selecting = false;
            m_autoScrollTimer.stop();
            return;
        }
        emit dragAutoScrollRequested(QCursor::pos());
    });
}

void PageViewport::setDocumentPages(const QList<QSizeF>& pageSizesPt, double scale)
{
    m_pageSizesPt = pageSizesPt;
    m_scale = std::max(0.05, scale);
    m_message.clear();
    clearTextCache();
    m_pageImages.clear();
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
    clearTextCache();
    m_pageImages.clear();
    unsetCursor();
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

void PageViewport::setPageText(int pageIndex, const PageText& pageText)
{
    if (pageIndex < 0 || pageIndex >= m_pageSizesPt.size()) {
        return;
    }
    m_pageTexts.insert(pageIndex, pageText);
    touchPageTextLru(pageIndex);
    evictPageTextsIfNeeded();

    if (m_pendingSelectAll && m_pendingSelectPage == pageIndex) {
        m_pendingSelectAll = false;
        m_pendingSelectPage = -1;
        selectAllOnPage(pageIndex);
        return;
    }

    if (m_pendingSelectPage == pageIndex) {
        m_pendingSelectPage = -1;
        if (!pageText.text.isEmpty()) {
            m_selAnchor = TextPos{pageIndex, hitTestCaretIndex(pageText, m_pendingSelectStartPt)};
            m_selCursor = m_selAnchor;
            applyDragPosition(m_pendingSelectCurrentPos);
            if (!m_selecting && m_selAnchor == m_selCursor) {
                m_selAnchor = {};
                m_selCursor = {};
            }
            updatePage(pageIndex);
            emitSelectionChanged();
        }
        return;
    }

    if (m_hasLastDragPos && m_selAnchor.isValid() && m_selCursor.isValid()
        && pageIndex == m_selCursor.page) {
        applyDragPosition(m_lastDragPos);
    }

    if (m_selAnchor.isValid() && m_selCursor.isValid()) {
        const auto [start, end] = normalizedSelection();
        if (pageIndex >= start.page && pageIndex <= end.page) {
            updatePage(pageIndex);
            emitSelectionChanged();
        }
    }
}

void PageViewport::setPageImages(int pageIndex, const QList<PageImageRegion>& images)
{
    if (pageIndex < 0 || pageIndex >= m_pageSizesPt.size()) {
        return;
    }
    if (images.isEmpty()) {
        m_pageImages.remove(pageIndex);
        return;
    }
    m_pageImages.insert(pageIndex, images);
}

std::optional<QList<int>> PageViewport::imageObjectPathAtPos(const QPointF& pos, int* pageIndexOut) const
{
    const int pageIdx = pageIndexAtPos(pos);
    if (pageIndexOut) {
        *pageIndexOut = pageIdx;
    }
    if (pageIdx < 0) {
        return std::nullopt;
    }

    const auto it = m_pageImages.constFind(pageIdx);
    if (it == m_pageImages.cend() || it->isEmpty()) {
        return std::nullopt;
    }

    const QRectF r = pageRect(pageIdx);
    const QPointF pagePt = (pos - r.topLeft()) / m_scale;

    // Iterate in reverse draw order so the topmost overlapping image wins.
    for (qsizetype i = it->size() - 1; i >= 0; --i) {
        const PageImageRegion& region = (*it)[i];
        if (!region.boundsPt.contains(pagePt)) {
            continue;
        }
        if (region.quadPt.size() >= 3) {
            if (region.quadPt.containsPoint(pagePt, Qt::OddEvenFill)) {
                return region.objectPath;
            }
        } else {
            return region.objectPath;
        }
    }
    return std::nullopt;
}

bool PageViewport::hasSelection() const noexcept
{
    if (!m_selAnchor.isValid() || !m_selCursor.isValid() || m_selAnchor == m_selCursor) {
        return false;
    }
    const auto [start, end] = normalizedSelection();
    for (int p = start.page; p <= end.page; ++p) {
        const auto it = m_pageTexts.constFind(p);
        if (it != m_pageTexts.cend()
            && selectionRangeForPage(p, static_cast<int>(it->text.size()), nullptr, nullptr)) {
            return true;
        }
    }
    return false;
}

QString PageViewport::selectedText() const
{
    if (!m_selAnchor.isValid() || !m_selCursor.isValid() || m_selAnchor == m_selCursor) {
        return {};
    }

    const auto [start, end] = normalizedSelection();
    QStringList parts;
    for (int p = start.page; p <= end.page; ++p) {
        const auto it = m_pageTexts.constFind(p);
        if (it == m_pageTexts.cend() || it->text.isEmpty()) {
            continue;
        }
        int s = 0;
        int e = 0;
        if (selectionRangeForPage(p, static_cast<int>(it->text.size()), &s, &e)) {
            parts.append(it->text.mid(s, e - s));
        }
    }
    return parts.join(QStringLiteral("\n\n"));
}

void PageViewport::clearSelection()
{
    const bool hadSel = m_selAnchor.isValid() && m_selCursor.isValid();
    const auto [oldStart, oldEnd] = normalizedSelection();

    m_selecting = false;
    m_autoScrollTimer.stop();
    m_selAnchor = {};
    m_selCursor = {};
    m_pendingSelectPage = -1;
    m_pendingSelectAll = false;
    m_hasLastDragPos = false;

    if (hadSel) {
        updatePageRange(oldStart.page, oldEnd.page);
    }
    emitSelectionChanged();
}

void PageViewport::selectAllOnPage(int pageIndex)
{
    if (pageIndex < 0 || pageIndex >= m_pageSizesPt.size()) {
        return;
    }
    const auto it = m_pageTexts.constFind(pageIndex);
    if (it == m_pageTexts.cend()) {
        m_pendingSelectPage = pageIndex;
        m_pendingSelectAll = true;
        ensurePageTextRequested(pageIndex);
        return;
    }
    if (it->text.isEmpty()) {
        clearSelection();
        return;
    }
    touchPageTextLru(pageIndex);

    const bool hadSel = m_selAnchor.isValid() && m_selCursor.isValid();
    const auto [oldStart, oldEnd] = normalizedSelection();

    m_selecting = false;
    m_autoScrollTimer.stop();
    m_hasLastDragPos = false;
    m_selAnchor = TextPos{pageIndex, 0};
    m_selCursor = TextPos{pageIndex, static_cast<int>(it->text.size())};

    if (hadSel) {
        updatePageRange(oldStart.page, oldEnd.page);
    }
    updatePage(pageIndex);
    emitSelectionChanged();
}

void PageViewport::updateDragSelection(const QPointF& pos)
{
    if (!m_selecting || m_layouts.isEmpty()) {
        return;
    }

    m_lastDragPos = pos;
    m_hasLastDragPos = true;

    if (m_pendingSelectPage >= 0) {
        m_pendingSelectCurrentPos = pos;
        return;
    }

    applyDragPosition(pos);
}

void PageViewport::applyDragPosition(const QPointF& pos)
{
    if (m_layouts.isEmpty() || !m_selAnchor.isValid()) {
        return;
    }

    const int targetPage = nearestPageIndexAtY(pos.y());
    if (targetPage < 0) {
        return;
    }

    TextPos newCursor{targetPage, 0};
    const auto it = m_pageTexts.constFind(targetPage);
    if (it != m_pageTexts.cend()) {
        touchPageTextLru(targetPage);
        const QRectF r = pageRect(targetPage);
        const QPointF pagePt = (pos - r.topLeft()) / m_scale;
        newCursor.charIndex = hitTestCaretIndex(*it, pagePt);
    } else {
        ensurePageTextRequested(targetPage);
        newCursor.charIndex = 0;
    }

    if (newCursor == m_selCursor) {
        return;
    }

    const TextPos oldCursor = m_selCursor;
    m_selCursor = newCursor;

    const auto [start, end] = normalizedSelection();
    for (int p = start.page; p <= end.page; ++p) {
        ensurePageTextRequested(p);
    }

    updatePageRange(oldCursor.page, m_selCursor.page);
    emitSelectionChanged();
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

void PageViewport::contextMenuEvent(QContextMenuEvent* event)
{
    if (m_layouts.isEmpty()) {
        QWidget::contextMenuEvent(event);
        return;
    }

    int clickedPage = -1;
    const auto imagePath = imageObjectPathAtPos(event->pos(), &clickedPage);

    QMenu menu(this);
    QAction* copyAction = menu.addAction(tr("Copy"), this, [this]() { emit copyRequested(); });
    copyAction->setEnabled(hasSelection());
    QAction* selectAllAction = menu.addAction(
        tr("Select All on This Page"),
        this,
        [this, clickedPage]() { selectAllOnPage(clickedPage); });
    selectAllAction->setEnabled(clickedPage >= 0);

    if (imagePath.has_value()) {
        menu.addSeparator();
        menu.addAction(tr("Save Image..."), this, [this, clickedPage, path = *imagePath]() {
            emit saveImageRequested(clickedPage, path);
        });
    }

    menu.exec(event->globalPos());
}

void PageViewport::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || m_layouts.isEmpty()) {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }

    const int pageIdx = pageIndexAtPos(event->position());
    if (pageIdx < 0) {
        return;
    }
    const auto it = m_pageTexts.constFind(pageIdx);
    if (it == m_pageTexts.cend()) {
        ensurePageTextRequested(pageIdx);
        return;
    }
    touchPageTextLru(pageIdx);

    const QRectF r = pageRect(pageIdx);
    const QPointF pagePt = (event->position() - r.topLeft()) / m_scale;
    const int idx = hitTestCharIndex(*it, pagePt);
    if (idx < 0 || idx >= it->text.size()) {
        return;
    }

    int start = idx;
    int end = idx + 1;
    if (it->text[idx].isLowSurrogate() && start > 0) {
        --start;
    } else if (it->text[idx].isHighSurrogate() && end < it->text.size()) {
        ++end;
    }
    if (isWordChar(it->text[start])) {
        while (start > 0 && isWordChar(it->text[start - 1])) {
            --start;
        }
        while (end < it->text.size() && isWordChar(it->text[end])) {
            ++end;
        }
    }

    const bool hadSel = m_selAnchor.isValid() && m_selCursor.isValid();
    const auto [oldStart, oldEnd] = normalizedSelection();

    m_selecting = false;
    m_autoScrollTimer.stop();
    m_selAnchor = TextPos{pageIdx, start};
    m_selCursor = TextPos{pageIdx, end};

    if (hadSel) {
        updatePageRange(oldStart.page, oldEnd.page);
    }
    updatePage(pageIdx);
    emitSelectionChanged();
}

void PageViewport::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || m_layouts.isEmpty()) {
        QWidget::mousePressEvent(event);
        return;
    }

    const int pageIdx = pageIndexAtPos(event->position());
    if (pageIdx < 0) {
        clearSelection();
        return;
    }

    const bool hadSel = m_selAnchor.isValid() && m_selCursor.isValid();
    const auto [oldStart, oldEnd] = normalizedSelection();
    const QRectF r = pageRect(pageIdx);
    const QPointF pagePt = (event->position() - r.topLeft()) / m_scale;

    const auto it = m_pageTexts.constFind(pageIdx);
    if (it == m_pageTexts.cend()) {
        clearSelection();
        m_selecting = true;
        m_autoScrollTimer.start();
        m_pendingSelectPage = pageIdx;
        m_pendingSelectAll = false;
        m_pendingSelectStartPt = pagePt;
        m_pendingSelectCurrentPos = event->position();
        ensurePageTextRequested(pageIdx);
        return;
    }

    m_pendingSelectPage = -1;
    m_pendingSelectAll = false;
    touchPageTextLru(pageIdx);
    m_selecting = true;
    m_autoScrollTimer.start();
    m_lastDragPos = event->position();
    m_hasLastDragPos = true;
    const int anchorChar = hitTestCaretIndex(*it, pagePt);
    m_selAnchor = TextPos{pageIdx, anchorChar};
    m_selCursor = m_selAnchor;

    if (hadSel) {
        updatePageRange(oldStart.page, oldEnd.page);
    }
    updatePage(pageIdx);
    emitSelectionChanged();
}

void PageViewport::mouseMoveEvent(QMouseEvent* event)
{
    if (m_layouts.isEmpty()) {
        QWidget::mouseMoveEvent(event);
        return;
    }

    if (m_selecting) {
        updateDragSelection(event->position());
        return;
    }

    const int pageIdx = pageIndexAtPos(event->position());
    if (pageIdx < 0) {
        unsetCursor();
        return;
    }

    const auto it = m_pageTexts.constFind(pageIdx);
    if (it == m_pageTexts.cend()) {
        ensurePageTextRequested(pageIdx);
        unsetCursor();
        return;
    }

    const QRectF r = pageRect(pageIdx);
    const QPointF pagePt = (event->position() - r.topLeft()) / m_scale;
    bool exactHit = false;
    hitTestCaretIndex(*it, pagePt, &exactHit);
    if (exactHit) {
        setCursor(Qt::IBeamCursor);
    } else {
        unsetCursor();
    }
}

void PageViewport::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && m_selecting) {
        m_selecting = false;
        m_autoScrollTimer.stop();
        if (m_selAnchor.isValid() && m_selAnchor == m_selCursor) {
            clearSelection();
        }
        return;
    }
    QWidget::mouseReleaseEvent(event);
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

        if (hasSelection()) {
            const auto [start, end] = normalizedSelection();
            if (i >= start.page && i <= end.page) {
                paintSelection(painter, i, r);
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

int PageViewport::pageIndexAtPos(const QPointF& pos) const noexcept
{
    if (m_layouts.isEmpty()) {
        return -1;
    }
    const int idx = firstPageAtY(pos.y());
    if (idx < 0 || idx >= m_layouts.size()) {
        return -1;
    }
    return pageRect(idx).contains(pos) ? idx : -1;
}

int PageViewport::nearestPageIndexAtY(qreal y) const noexcept
{
    if (m_layouts.isEmpty()) {
        return -1;
    }
    const int idx = firstPageAtY(y);
    if (idx < 0 || idx >= m_layouts.size()) {
        return std::max(0, static_cast<int>(m_layouts.size()) - 1);
    }
    if (y > m_layouts[idx].bottom() && idx + 1 < m_layouts.size()) {
        const qreal distCurr = y - m_layouts[idx].bottom();
        const qreal distNext = m_layouts[idx + 1].top - y;
        return (distNext < distCurr) ? (idx + 1) : idx;
    }
    return idx;
}

std::pair<PageViewport::TextPos, PageViewport::TextPos> PageViewport::normalizedSelection() const noexcept
{
    if (m_selCursor < m_selAnchor) {
        return {m_selCursor, m_selAnchor};
    }
    return {m_selAnchor, m_selCursor};
}

bool PageViewport::selectionRangeForPage(
    int pageIndex,
    int textLength,
    int* startOut,
    int* endOut) const noexcept
{
    if (!m_selAnchor.isValid() || !m_selCursor.isValid() || m_selAnchor == m_selCursor || textLength <= 0) {
        return false;
    }
    const auto [start, end] = normalizedSelection();
    if (pageIndex < start.page || pageIndex > end.page) {
        return false;
    }
    const int s = (pageIndex == start.page) ? std::clamp(start.charIndex, 0, textLength) : 0;
    const int e = (pageIndex == end.page) ? std::clamp(end.charIndex, 0, textLength) : textLength;
    if (s >= e) {
        return false;
    }
    if (startOut) {
        *startOut = s;
    }
    if (endOut) {
        *endOut = e;
    }
    return true;
}

void PageViewport::updatePageRange(int fromPage, int toPage)
{
    if (m_layouts.isEmpty()) {
        return;
    }
    const int maxIdx = static_cast<int>(m_layouts.size()) - 1;
    const int lo = std::clamp(std::min(fromPage, toPage), 0, maxIdx);
    const int hi = std::clamp(std::max(fromPage, toPage), 0, maxIdx);
    for (int p = lo; p <= hi; ++p) {
        updatePage(p);
    }
}

void PageViewport::ensurePageTextRequested(int pageIndex)
{
    if (pageIndex < 0 || pageIndex >= m_pageSizesPt.size()) {
        return;
    }
    if (m_pageTexts.contains(pageIndex) || m_requestedTextPages.contains(pageIndex)) {
        return;
    }
    m_requestedTextPages.insert(pageIndex);
    emit pageTextRequested(pageIndex);
}

void PageViewport::touchPageTextLru(int pageIndex)
{
    m_pageTextLru.removeAll(pageIndex);
    m_pageTextLru.append(pageIndex);
}

void PageViewport::evictPageTextsIfNeeded()
{
    if (m_pageTexts.size() <= kMaxCachedTextPages) {
        return;
    }

    const bool hasActiveRange = m_selAnchor.isValid() && m_selCursor.isValid();
    const auto [selStart, selEnd] = normalizedSelection();

    qsizetype idx = 0;
    while (m_pageTexts.size() > kMaxCachedTextPages && idx < m_pageTextLru.size()) {
        const int candidate = m_pageTextLru[idx];
        const bool inActiveSelection = hasActiveRange && candidate >= selStart.page && candidate <= selEnd.page;
        if (inActiveSelection || candidate == m_pendingSelectPage) {
            ++idx;
            continue;
        }
        m_pageTextLru.removeAt(idx);
        m_pageTexts.remove(candidate);
        m_requestedTextPages.remove(candidate);
    }
}

void PageViewport::clearTextCache()
{
    m_pageTexts.clear();
    m_pageTextLru.clear();
    m_requestedTextPages.clear();
    m_selecting = false;
    m_autoScrollTimer.stop();
    m_selAnchor = {};
    m_selCursor = {};
    m_pendingSelectPage = -1;
    m_pendingSelectAll = false;
    m_hasLastDragPos = false;
    emitSelectionChanged();
}

void PageViewport::paintSelection(QPainter& painter, int pageIndex, const QRectF& pageScreenRect) const
{
    const auto it = m_pageTexts.constFind(pageIndex);
    if (it == m_pageTexts.cend()) {
        return;
    }

    int start = 0;
    int end = 0;
    if (!selectionRangeForPage(pageIndex, static_cast<int>(it->charRectsPt.size()), &start, &end)) {
        return;
    }

    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 120, 215, 76));

    QRectF currentLine;
    for (int i = start; i < end; ++i) {
        const QRectF& cr = it->charRectsPt[i];
        if (cr.isEmpty()) {
            continue;
        }
        if (currentLine.isEmpty()) {
            currentLine = cr;
            continue;
        }

        const qreal overlap = std::min(currentLine.bottom(), cr.bottom()) - std::max(currentLine.top(), cr.top());
        const qreal minHeight = std::min(currentLine.height(), cr.height());
        if (minHeight > 0.0 && overlap > minHeight * 0.3) {
            currentLine = currentLine.united(cr);
        } else {
            const QRectF screenRect(
                pageScreenRect.left() + currentLine.left() * m_scale,
                pageScreenRect.top() + currentLine.top() * m_scale,
                currentLine.width() * m_scale,
                currentLine.height() * m_scale);
            painter.drawRect(screenRect);
            currentLine = cr;
        }
    }

    if (!currentLine.isEmpty()) {
        const QRectF screenRect(
            pageScreenRect.left() + currentLine.left() * m_scale,
            pageScreenRect.top() + currentLine.top() * m_scale,
            currentLine.width() * m_scale,
            currentLine.height() * m_scale);
        painter.drawRect(screenRect);
    }

    painter.restore();
}

void PageViewport::emitSelectionChanged()
{
    const bool nowHasSelection = hasSelection();
    if (nowHasSelection != m_lastHasSelection) {
        m_lastHasSelection = nowHasSelection;
        emit selectionChanged(nowHasSelection);
    }
}
