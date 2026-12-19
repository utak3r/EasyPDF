// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "render/PdfTypes.h"
#include "ui/UiLayoutOptions.h"

#include <QList>
#include <QPointF>
#include <QRect>
#include <QScrollArea>
#include <QSizeF>
#include <QString>

#include <optional>

class PageTileCache;
class PageViewport;
class QEvent;
class QObject;

// Self-contained scrollable PDF document view (ready for tabbed/MDI layouts).
class DocumentView final : public QScrollArea {
    Q_OBJECT

public:
    explicit DocumentView(
        PageTileCache* cache,
        ZoomMode defaultZoomMode = ZoomMode::Custom,
        double defaultZoomPercent = 100.0,
        QWidget* parent = nullptr);

    void setDocumentPages(const QList<QSizeF>& pageSizesPt);
    void showMessage(const QString& text, bool resetZoom);
    void updatePage(int pageIndex);
    void setPageText(int pageIndex, const PageText& pageText);
    void setPageImages(int pageIndex, const QList<PageImageRegion>& images);

    bool hasSelection() const noexcept;
    QString selectedText() const;
    void selectAllOnCurrentPage();

    void goToPage(int pageIndex);
    void zoomIn(const std::optional<QPointF>& viewportAnchor = std::nullopt);
    void zoomOut(const std::optional<QPointF>& viewportAnchor = std::nullopt);
    void setCustomZoomPercent(double zoomPercent, const std::optional<QPointF>& viewportAnchor = std::nullopt);
    void setFitMode(ZoomMode mode);
    void resetZoom();

    QList<int> neededPages(int* currentPageOut = nullptr) const;
    void setCurrentPage(int pageIndex);

    int pageCount() const noexcept;
    int currentPage() const noexcept { return m_currentPage; }
    double scale() const noexcept;
    double viewportDevicePixelRatio() const;
    ZoomMode zoomMode() const noexcept { return m_zoomMode; }
    double zoomPercent() const noexcept { return m_zoomPercent; }

signals:
    void visiblePagesChanged(bool updateCurrentPage);
    void zoomStateChanged(double zoomPercent, ZoomMode mode);
    void pageTextRequested(int pageIndex);
    void selectionChanged(bool hasSelection);
    void copyRequested();
    void saveImageRequested(int pageIndex, const QList<int>& objectPath);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void applyZoomPercent(double zoomPercent, const std::optional<QPointF>& viewportAnchor = std::nullopt);
    void applyScale(double newScale, const std::optional<QPointF>& viewportAnchor = std::nullopt);
    void applyFitZoomIfActive();
    std::optional<double> computeFitZoomPercent(ZoomMode mode) const;
    void handleAutoScroll(const QPoint& globalPos);

    PageViewport* m_viewport = nullptr;
    ZoomMode m_defaultZoomMode = ZoomMode::Custom;
    double m_defaultZoomPercent = 100.0;
    ZoomMode m_zoomMode = ZoomMode::Custom;
    double m_zoomPercent = 100.0;
    int m_currentPage = 0;
    bool m_applyingFitZoom = false;
    bool m_suppressScrollScheduling = false;
};
