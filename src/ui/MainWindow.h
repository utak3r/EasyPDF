// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "ui/UiLayoutOptions.h"

#include <QList>
#include <QMainWindow>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QtGlobal>

#include <memory>
#include <optional>

namespace easypdf::core {
class DocumentSession;
}

class NavigationPanel;
class PageTileCache;
class PageViewport;
class PdfWorker;
class QAction;
class QCloseEvent;
class QEvent;
class QImage;
class QObject;
class QScrollArea;
class QSplitter;
class ToolsPanel;
class ViewerStatusBar;
struct PageText;
struct TocItem;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(
        const UiLayoutOptions& layoutOptions = UiLayoutOptions{},
        QWidget* parent = nullptr);
    ~MainWindow() override;

    const UiLayoutOptions& layoutOptions() const noexcept { return m_layoutOptions; }

    void openPdf(const QString& filePath);
    void closeDocument();

protected:
    void closeEvent(QCloseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void onOpenFileRequested();
    void onAboutRequested();
    void onDocumentOpened(
        const QString& filePath,
        const QList<QSizeF>& pageSizesPt,
        const QString& pdfVersion,
        const QList<TocItem>& toc,
        quint64 generation);
    void onDocumentOpenFailed(const QString& errorMessage, quint64 generation);
    void onPageRendered(
        int pageIndex,
        double scale,
        double devicePixelRatio,
        const QImage& image,
        qint64 elapsedMs,
        quint64 generation);
    void onPageRenderFailed(int pageIndex, const QString& errorMessage, quint64 generation);
    void onThumbnailRendered(int pageIndex, double devicePixelRatio, const QImage& image, quint64 generation);
    void onPageTextReady(int pageIndex, const PageText& pageText, quint64 generation);
    void onCopyRequested();
    void onSelectAllRequested();
    void onFitWidthToggled(bool checked);
    void onFitPageToggled(bool checked);

private:
    void setupActionsAndMenus();
    void setupCentralWidgets();
    void setupStatusBar();

    void setNavigationPanelVisible(bool visible);
    void setToolsPanelVisible(bool visible);
    void savePanelWidths();
    void applyPanelSizes();
    void resetDocumentState(const QString& viewportMessage, const QString& statusText, bool resetZoomAndTitle);

    void goToPage(int pageIndex);
    void zoomIn(const std::optional<QPointF>& viewportAnchor = std::nullopt);
    void zoomOut(const std::optional<QPointF>& viewportAnchor = std::nullopt);
    void setCustomZoomPercent(double zoomPercent, const std::optional<QPointF>& viewportAnchor = std::nullopt);
    void applyZoomPercent(double zoomPercent, const std::optional<QPointF>& viewportAnchor = std::nullopt);
    void applyScale(double newScale, const std::optional<QPointF>& viewportAnchor = std::nullopt);
    void applyFitZoomIfActive();
    std::optional<double> computeFitZoomPercent(ZoomMode mode) const;
    void syncFitModeActions();

    void scheduleVisiblePages(bool updateCurrentPage = true);
    void scheduleVisibleThumbnails();
    void updateDocumentActions();
    void updateStatusBar(int pageIndex, qint64 lastRenderMs = -1);

    UiLayoutOptions m_layoutOptions;
    std::unique_ptr<easypdf::core::DocumentSession> m_session;
    std::unique_ptr<PageTileCache> m_cache;
    std::unique_ptr<PageTileCache> m_thumbnailCache;
    std::unique_ptr<PdfWorker> m_worker;

    QSplitter* m_splitter = nullptr;
    NavigationPanel* m_navigationPanel = nullptr;
    QScrollArea* m_scrollArea = nullptr;
    PageViewport* m_viewport = nullptr;
    ToolsPanel* m_toolsPanel = nullptr;
    ViewerStatusBar* m_statusBar = nullptr;

    QAction* m_closeAction = nullptr;
    QAction* m_copyAction = nullptr;
    QAction* m_selectAllAction = nullptr;
    QAction* m_zoomInAction = nullptr;
    QAction* m_zoomOutAction = nullptr;
    QAction* m_actualSizeAction = nullptr;
    QAction* m_fitWidthAction = nullptr;
    QAction* m_fitPageAction = nullptr;
    QAction* m_prevPageAction = nullptr;
    QAction* m_nextPageAction = nullptr;
    QAction* m_goToPageAction = nullptr;
    QAction* m_toggleNavAction = nullptr;
    QAction* m_toggleToolsAction = nullptr;

    QString m_lastOpenDir;
    bool m_hasPendingOpen = false;
    int m_currentPage = 0;
    ZoomMode m_zoomMode = ZoomMode::Custom;
    double m_zoomPercent = 100.0;
    bool m_applyingFitZoom = false;
    bool m_suppressScrollScheduling = false;
    bool m_hasPendingRenders = false;
    quint64 m_documentGeneration = 0;
    bool m_hasPendingThumbnails = false;
};
