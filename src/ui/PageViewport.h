// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "render/PdfTypes.h"

#include <QHash>
#include <QList>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSet>
#include <QSizeF>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <optional>
#include <utility>

class PageTileCache;
class QContextMenuEvent;
class QMouseEvent;

class PageViewport final : public QWidget {
    Q_OBJECT

public:
    explicit PageViewport(PageTileCache* cache, QWidget* parent = nullptr);

    void setDocumentPages(const QList<QSizeF>& pageSizesPt, double scale);
    void setScale(double scale);
    void setMessage(const QString& text);
    void updatePage(int pageIndex);

    void setPageText(int pageIndex, const PageText& pageText);
    void setPageImages(int pageIndex, const QList<PageImageRegion>& images);
    std::optional<QList<int>> imageObjectPathAtPos(const QPointF& pos, int* pageIndexOut = nullptr) const;
    bool hasSelection() const noexcept;
    QString selectedText() const;
    void clearSelection();
    void selectAllOnPage(int pageIndex);
    void updateDragSelection(const QPointF& pos);

    double scale() const noexcept { return m_scale; }
    int pageCount() const noexcept { return static_cast<int>(m_pageSizesPt.size()); }
    QSizeF pageSizePt(int pageIndex) const noexcept;
    qreal pageTop(int pageIndex) const noexcept;
    static constexpr qreal canvasPadding() noexcept { return 16.0; }

    // Returns uncached page indices needed for visibleRect (+1 prefetch above/below)
    // in LIFO order (last element = highest priority).
    QList<int> neededPagesForRect(const QRect& visibleRect, int* currentPageOut = nullptr) const;

    QSize sizeHint() const override;

signals:
    void devicePixelRatioChanged(double dpr);
    void pageTextRequested(int pageIndex);
    void selectionChanged(bool hasSelection);
    void copyRequested();
    void saveImageRequested(int pageIndex, const QList<int>& objectPath);
    void dragAutoScrollRequested(const QPoint& globalPos);

protected:
    void changeEvent(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    struct PageLayout {
        qreal top = 0.0;
        qreal width = 0.0;
        qreal height = 0.0;

        qreal bottom() const noexcept { return top + height; }
    };

    struct TextPos {
        int page = -1;
        int charIndex = 0;

        bool isValid() const noexcept { return page >= 0; }
        bool operator==(const TextPos& other) const noexcept
        {
            return page == other.page && charIndex == other.charIndex;
        }
        bool operator!=(const TextPos& other) const noexcept { return !(*this == other); }
        bool operator<(const TextPos& other) const noexcept
        {
            return page != other.page ? page < other.page : charIndex < other.charIndex;
        }
    };

    void rebuildLayout();
    QRectF pageRect(int pageIndex) const noexcept;
    int firstPageAtY(qreal y) const noexcept;
    int pageIndexAtPos(const QPointF& pos) const noexcept;
    int nearestPageIndexAtY(qreal y) const noexcept;
    std::pair<TextPos, TextPos> normalizedSelection() const noexcept;
    bool selectionRangeForPage(int pageIndex, int textLength, int* startOut, int* endOut) const noexcept;
    void updatePageRange(int fromPage, int toPage);
    void ensurePageTextRequested(int pageIndex);
    void touchPageTextLru(int pageIndex);
    void evictPageTextsIfNeeded();
    void applyDragPosition(const QPointF& pos);
    void clearTextCache();
    void paintSelection(QPainter& painter, int pageIndex, const QRectF& pageScreenRect) const;
    void emitSelectionChanged();

    PageTileCache* m_cache = nullptr;
    QList<QSizeF> m_pageSizesPt;
    QList<PageLayout> m_layouts;
    double m_scale = 96.0 / 72.0;
    QSize m_contentSize;
    QString m_message;

    QHash<int, PageText> m_pageTexts;
    QHash<int, QList<PageImageRegion>> m_pageImages;
    QList<int> m_pageTextLru;
    QSet<int> m_requestedTextPages;

    bool m_selecting = false;
    TextPos m_selAnchor;
    TextPos m_selCursor;
    bool m_lastHasSelection = false;
    QTimer m_autoScrollTimer;

    int m_pendingSelectPage = -1;
    QPointF m_pendingSelectStartPt;
    QPointF m_pendingSelectCurrentPos;
    QPointF m_lastDragPos;
    bool m_hasLastDragPos = false;
    bool m_pendingSelectAll = false;
};
