// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QList>
#include <QRect>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QWidget>

class PageTileCache;

class PageViewport final : public QWidget {
    Q_OBJECT

public:
    explicit PageViewport(PageTileCache* cache, QWidget* parent = nullptr);

    void setDocumentPages(const QList<QSizeF>& pageSizesPt, double scale);
    void setScale(double scale);
    void setMessage(const QString& text);
    void updatePage(int pageIndex);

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

protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    struct PageLayout {
        qreal top = 0.0;
        qreal width = 0.0;
        qreal height = 0.0;

        qreal bottom() const noexcept { return top + height; }
    };

    void rebuildLayout();
    QRectF pageRect(int pageIndex) const noexcept;
    int firstPageAtY(qreal y) const noexcept;

    PageTileCache* m_cache = nullptr;
    QList<QSizeF> m_pageSizesPt;
    QList<PageLayout> m_layouts;
    double m_scale = 96.0 / 72.0;
    QSize m_contentSize;
    QString m_message;
};
