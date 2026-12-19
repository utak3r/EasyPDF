// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/MainWindow.h"

#include "core/DocumentSession.h"
#include "render/PageTileCache.h"
#include "render/PdfWorker.h"
#include "ui/NavigationPanel.h"
#include "ui/PageViewport.h"
#include "ui/ThumbnailModel.h"
#include "ui/ToolsPanel.h"
#include "ui/ViewerStatusBar.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>

namespace {

constexpr double kBaseScale = 96.0 / 72.0;
constexpr std::size_t kThumbnailCacheMaxBytes = 32ULL * 1024 * 1024;
constexpr std::array<double, 13> kZoomSteps = {
    25.0, 33.0, 50.0, 67.0, 75.0, 90.0, 100.0, 125.0, 150.0, 200.0, 250.0, 300.0, 400.0
};

QString emptyViewportMessage()
{
    return QStringLiteral("Open a PDF file (Ctrl+O) or pass a file path on the command line.");
}

QString settingsFilePath()
{
    return QDir(QDir::homePath()).filePath(QStringLiteral(".EasyPDF/settings.ini"));
}

} // namespace

MainWindow::MainWindow(const UiLayoutOptions& layoutOptions, QWidget* parent)
    : QMainWindow(parent)
    , m_layoutOptions(layoutOptions)
    , m_session(std::make_unique<easypdf::core::DocumentSession>())
    , m_cache(std::make_unique<PageTileCache>())
    , m_thumbnailCache(std::make_unique<PageTileCache>(kThumbnailCacheMaxBytes))
    , m_worker(std::make_unique<PdfWorker>())
    , m_zoomMode(layoutOptions.defaultZoomMode)
    , m_zoomPercent(std::clamp(layoutOptions.defaultZoomPercent, kMinZoomPercent, kMaxZoomPercent))
{
    setWindowTitle(QStringLiteral("EasyPDF"));
    resize(1000, 800);

    setupActionsAndMenus();
    setupCentralWidgets();
    setupStatusBar();

    connect(m_worker.get(), &PdfWorker::documentOpened, this, &MainWindow::onDocumentOpened);
    connect(m_worker.get(), &PdfWorker::documentOpenFailed, this, &MainWindow::onDocumentOpenFailed);
    connect(m_worker.get(), &PdfWorker::pageRendered, this, &MainWindow::onPageRendered);
    connect(m_worker.get(), &PdfWorker::pageRenderFailed, this, &MainWindow::onPageRenderFailed);
    connect(m_worker.get(), &PdfWorker::thumbnailRendered, this, &MainWindow::onThumbnailRendered);
    connect(m_worker.get(), &PdfWorker::pageTextReady, this, &MainWindow::onPageTextReady);

    loadSettings();

    m_navigationPanel->setVisible(m_layoutOptions.showNavigationPanel);
    m_toolsPanel->setVisible(m_layoutOptions.showToolsPanel);
    {
        const QSignalBlocker navBlocker(m_toggleNavAction);
        m_toggleNavAction->setChecked(m_layoutOptions.showNavigationPanel);
        const QSignalBlocker toolsBlocker(m_toggleToolsAction);
        m_toggleToolsAction->setChecked(m_layoutOptions.showToolsPanel);
    }
    applyPanelSizes();

    m_navigationPanel->setDocumentOpen(false);
    m_toolsPanel->setDocumentOpen(false);
    m_statusBar->setDocumentOpen(false, 0);
    m_statusBar->setZoomState(m_zoomPercent, m_zoomMode);
    m_statusBar->setStatusText(tr("Ready"));
    syncFitModeActions();
    updateDocumentActions();
}

MainWindow::~MainWindow()
{
    m_worker.reset();
    delete takeCentralWidget();
}

void MainWindow::openPdf(const QString& filePath)
{
    if (filePath.isEmpty()) {
        return;
    }

    const QFileInfo fileInfo(filePath);
    if (!fileInfo.absolutePath().isEmpty()) {
        m_lastOpenDir = fileInfo.absolutePath();
    }

    ++m_documentGeneration;
    m_worker->clearPendingRenders();
    m_hasPendingRenders = false;
    m_cache->clear();
    m_worker->clearPendingThumbnails();
    m_hasPendingThumbnails = false;
    m_thumbnailCache->clear();
    m_currentPage = 0;

    m_session->reset(std::filesystem::path(filePath.toStdWString()));
    m_navigationPanel->setDocumentOpen(false);
    m_toolsPanel->setDocumentOpen(false);
    m_statusBar->setDocumentOpen(false, 0);
    updateDocumentActions();

    m_scrollArea->setWidgetResizable(true);
    m_viewport->setMessage(tr("Loading %1...").arg(fileInfo.fileName()));
    m_statusBar->setStatusText(tr("Opening %1...").arg(filePath));

    m_hasPendingOpen = true;
    m_worker->openDocument(filePath, m_documentGeneration);
}

void MainWindow::closeDocument()
{
    ++m_documentGeneration;
    m_hasPendingOpen = false;
    m_worker->closeDocument();
    m_hasPendingRenders = false;
    m_cache->clear();
    m_hasPendingThumbnails = false;
    m_thumbnailCache->clear();
    m_session->reset({});

    m_currentPage = 0;
    m_zoomMode = m_layoutOptions.defaultZoomMode;
    m_zoomPercent = std::clamp(m_layoutOptions.defaultZoomPercent, kMinZoomPercent, kMaxZoomPercent);

    setWindowTitle(QStringLiteral("EasyPDF"));
    m_scrollArea->setWidgetResizable(true);
    m_viewport->setMessage(emptyViewportMessage());

    m_navigationPanel->setDocumentOpen(false);
    m_toolsPanel->setDocumentOpen(false);
    m_statusBar->setDocumentOpen(false, 0);
    m_statusBar->setZoomState(m_zoomPercent, m_zoomMode);
    m_statusBar->setStatusText(tr("Ready"));
    syncFitModeActions();
    updateDocumentActions();
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    saveSettings();
    QMainWindow::closeEvent(event);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_scrollArea->viewport()) {
        if (event->type() == QEvent::Resize) {
            if (!m_applyingFitZoom) {
                applyFitZoomIfActive();
            }
            scheduleVisiblePages();
        } else if (event->type() == QEvent::Wheel) {
            auto* wheelEvent = static_cast<QWheelEvent*>(event);
            if ((wheelEvent->modifiers() & Qt::ControlModifier) != 0 && m_session->isOpen()) {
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
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::onOpenFileRequested()
{
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        tr("Open PDF"),
        m_lastOpenDir,
        tr("PDF Files (*.pdf);;All Files (*.*)"));
    if (!filePath.isEmpty()) {
        openPdf(filePath);
    }
}

void MainWindow::onAboutRequested()
{
    QMessageBox::about(
        this,
        tr("About EasyPDF"),
        tr("EasyPDF %1\n\nFast PDF viewer")
            .arg(QApplication::applicationVersion()));
}

void MainWindow::onDocumentOpened(
    const QString& filePath,
    const QList<QSizeF>& pageSizesPt,
    const QString& pdfVersion,
    const QList<TocItem>& toc,
    quint64 generation)
{
    if (!m_hasPendingOpen || generation != m_documentGeneration) {
        return;
    }
    m_hasPendingOpen = false;

    m_session->setMetadata(static_cast<int>(pageSizesPt.size()), pdfVersion.toStdString());
    setWindowTitle(QStringLiteral("%1 - EasyPDF").arg(QFileInfo(filePath).fileName()));

    m_currentPage = 0;
    m_zoomMode = m_layoutOptions.defaultZoomMode;
    m_zoomPercent = std::clamp(m_layoutOptions.defaultZoomPercent, kMinZoomPercent, kMaxZoomPercent);
    syncFitModeActions();

    m_scrollArea->setWidgetResizable(false);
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
        m_scrollArea->verticalScrollBar()->setValue(0);
        m_scrollArea->horizontalScrollBar()->setValue(0);
    }

    m_navigationPanel->setDocumentPages(pageSizesPt);
    m_navigationPanel->setDocumentToc(toc);
    m_navigationPanel->setCurrentPage(m_currentPage);
    m_toolsPanel->setDocumentOpen(true);
    m_statusBar->setDocumentOpen(true, m_session->pageCount());
    m_statusBar->setCurrentPage(m_currentPage, m_session->pageCount());
    m_statusBar->setZoomState(m_zoomPercent, m_zoomMode);
    updateStatusBar(m_currentPage);
    updateDocumentActions();
    scheduleVisiblePages();
}

void MainWindow::onDocumentOpenFailed(const QString& errorMessage, quint64 generation)
{
    if (!m_hasPendingOpen || generation != m_documentGeneration) {
        return;
    }
    m_hasPendingOpen = false;

    ++m_documentGeneration;
    m_worker->clearPendingThumbnails();
    m_hasPendingThumbnails = false;
    m_thumbnailCache->clear();

    m_session->reset({});
    m_currentPage = 0;
    m_zoomMode = m_layoutOptions.defaultZoomMode;
    m_zoomPercent = std::clamp(m_layoutOptions.defaultZoomPercent, kMinZoomPercent, kMaxZoomPercent);

    setWindowTitle(QStringLiteral("EasyPDF"));
    m_scrollArea->setWidgetResizable(true);
    m_viewport->setMessage(errorMessage);

    m_navigationPanel->setDocumentOpen(false);
    m_toolsPanel->setDocumentOpen(false);
    m_statusBar->setDocumentOpen(false, 0);
    m_statusBar->setZoomState(m_zoomPercent, m_zoomMode);
    m_statusBar->setStatusText(errorMessage);
    syncFitModeActions();
    updateDocumentActions();
}

void MainWindow::onPageRendered(
    int pageIndex,
    double scale,
    double devicePixelRatio,
    const QImage& image,
    qint64 elapsedMs,
    quint64 generation)
{
    if (!m_session->isOpen() || generation != m_documentGeneration) {
        return;
    }

    m_cache->insert(PageCacheKey::make(pageIndex, scale, devicePixelRatio), image);
    if (std::abs(scale - m_viewport->scale()) < 1e-6) {
        m_viewport->updatePage(pageIndex);

        if (pageIndex == m_currentPage) {
            updateStatusBar(m_currentPage, elapsedMs);
        }
    }
}

void MainWindow::onPageRenderFailed(int pageIndex, const QString& errorMessage, quint64 generation)
{
    if (!m_session->isOpen() || generation != m_documentGeneration) {
        return;
    }

    m_statusBar->setStatusText(
        QStringLiteral("Page %1: %2").arg(pageIndex + 1).arg(errorMessage));
}

void MainWindow::onThumbnailRendered(
    int pageIndex,
    double devicePixelRatio,
    const QImage& image,
    quint64 generation)
{
    if (!m_session->isOpen() || generation != m_documentGeneration) {
        return;
    }

    m_thumbnailCache->insert(
        PageCacheKey::make(
            pageIndex,
            static_cast<double>(ThumbnailModel::kRenderMaxWidthPx),
            devicePixelRatio),
        image);
    m_navigationPanel->notifyThumbnailReady(pageIndex);
}

void MainWindow::onPageTextReady(int pageIndex, const PageText& pageText, quint64 generation)
{
    if (!m_session->isOpen() || generation != m_documentGeneration) {
        return;
    }
    m_viewport->setPageText(pageIndex, pageText);
}

void MainWindow::onCopyRequested()
{
    const QString text = m_viewport->selectedText();
    if (text.isEmpty()) {
        return;
    }
    if (QClipboard* clipboard = QApplication::clipboard()) {
        clipboard->setText(text);
    }
    m_statusBar->setStatusText(tr("Copied %1 character(s) to clipboard").arg(text.size()));
}

void MainWindow::onSelectAllRequested()
{
    if (!m_session->isOpen()) {
        return;
    }
    m_viewport->selectAllOnPage(m_currentPage);
}

void MainWindow::onFitWidthToggled(bool checked)
{
    m_zoomMode = checked ? ZoomMode::FitWidth : ZoomMode::Custom;
    syncFitModeActions();
    if (m_zoomMode == ZoomMode::FitWidth) {
        applyFitZoomIfActive();
    } else {
        m_statusBar->setZoomState(m_zoomPercent, m_zoomMode);
    }
}

void MainWindow::onFitPageToggled(bool checked)
{
    m_zoomMode = checked ? ZoomMode::FitPage : ZoomMode::Custom;
    syncFitModeActions();
    if (m_zoomMode == ZoomMode::FitPage) {
        applyFitZoomIfActive();
    } else {
        m_statusBar->setZoomState(m_zoomPercent, m_zoomMode);
    }
}

void MainWindow::setupActionsAndMenus()
{
    // File menu
    QMenu* fileMenu = menuBar()->addMenu(tr("&File"));

    QAction* openAction = fileMenu->addAction(tr("&Open..."), this, &MainWindow::onOpenFileRequested);
    openAction->setShortcut(QKeySequence::Open);

    m_closeAction = fileMenu->addAction(tr("&Close"), this, &MainWindow::closeDocument);
    m_closeAction->setShortcut(QKeySequence::Close);

    fileMenu->addSeparator();

    QAction* saveAction = fileMenu->addAction(tr("&Save"));
    saveAction->setShortcut(QKeySequence::Save);
    saveAction->setEnabled(false);

    QAction* saveAsAction = fileMenu->addAction(tr("Save &As..."));
    saveAsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    saveAsAction->setEnabled(false);

    QAction* exportPagesAction = fileMenu->addAction(tr("&Export Pages..."));
    exportPagesAction->setEnabled(false);

    fileMenu->addSeparator();

    QAction* exitAction = fileMenu->addAction(tr("E&xit"), this, &QWidget::close);
    exitAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_F4));

    // Edit menu
    QMenu* editMenu = menuBar()->addMenu(tr("&Edit"));

    QAction* undoAction = editMenu->addAction(tr("&Undo"));
    undoAction->setShortcut(QKeySequence::Undo);
    undoAction->setEnabled(false);

    QAction* redoAction = editMenu->addAction(tr("&Redo"));
    redoAction->setShortcut(QKeySequence::Redo);
    redoAction->setEnabled(false);

    editMenu->addSeparator();

    m_copyAction = editMenu->addAction(tr("&Copy"), this, &MainWindow::onCopyRequested);
    m_copyAction->setShortcut(QKeySequence::Copy);
    m_copyAction->setEnabled(false);

    m_selectAllAction = editMenu->addAction(tr("Select &All on This Page"), this, &MainWindow::onSelectAllRequested);
    m_selectAllAction->setShortcut(QKeySequence::SelectAll);
    m_selectAllAction->setEnabled(false);

    // View menu
    QMenu* viewMenu = menuBar()->addMenu(tr("&View"));

    m_zoomInAction = viewMenu->addAction(tr("Zoom &In"), this, [this]() { zoomIn(); });
    m_zoomInAction->setShortcuts({QKeySequence::ZoomIn, QKeySequence(Qt::CTRL | Qt::Key_Equal)});

    m_zoomOutAction = viewMenu->addAction(tr("Zoom &Out"), this, [this]() { zoomOut(); });
    m_zoomOutAction->setShortcut(QKeySequence::ZoomOut);

    m_actualSizeAction = viewMenu->addAction(tr("&Actual Size (100%)"), this, [this]() {
        setCustomZoomPercent(100.0);
    });
    m_actualSizeAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));

    m_fitWidthAction = viewMenu->addAction(tr("Fit &Width"));
    m_fitWidthAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    m_fitWidthAction->setCheckable(true);
    connect(m_fitWidthAction, &QAction::toggled, this, &MainWindow::onFitWidthToggled);

    m_fitPageAction = viewMenu->addAction(tr("Fit &Page"));
    m_fitPageAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
    m_fitPageAction->setCheckable(true);
    connect(m_fitPageAction, &QAction::toggled, this, &MainWindow::onFitPageToggled);

    viewMenu->addSeparator();

    m_prevPageAction = viewMenu->addAction(tr("&Previous Page"), this, [this]() {
        goToPage(m_currentPage - 1);
    });
    m_prevPageAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Left));

    m_nextPageAction = viewMenu->addAction(tr("&Next Page"), this, [this]() {
        goToPage(m_currentPage + 1);
    });
    m_nextPageAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Right));

    m_goToPageAction = viewMenu->addAction(tr("&Go to Page..."), this, [this]() {
        if (m_statusBar != nullptr) {
            m_statusBar->focusPageInput();
        }
    });
    m_goToPageAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_G));

    viewMenu->addSeparator();

    m_toggleNavAction = viewMenu->addAction(tr("&Navigation Panel"));
    m_toggleNavAction->setShortcut(QKeySequence(Qt::Key_F9));
    m_toggleNavAction->setCheckable(true);
    connect(m_toggleNavAction, &QAction::toggled, this, &MainWindow::setNavigationPanelVisible);

    m_toggleToolsAction = viewMenu->addAction(tr("&Tools Panel"));
    m_toggleToolsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_B));
    m_toggleToolsAction->setCheckable(true);
    connect(m_toggleToolsAction, &QAction::toggled, this, &MainWindow::setToolsPanelVisible);

    // Tools menu
    QMenu* toolsMenu = menuBar()->addMenu(tr("&Tools"));
    toolsMenu->addAction(m_toggleToolsAction);

    // Help menu
    QMenu* helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(tr("&About EasyPDF"), this, &MainWindow::onAboutRequested);
}

void MainWindow::setupCentralWidgets()
{
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);

    m_navigationPanel = new NavigationPanel(m_thumbnailCache.get(), m_splitter);

    m_viewport = new PageViewport(m_cache.get(), this);
    m_viewport->setMessage(emptyViewportMessage());

    m_scrollArea = new QScrollArea(m_splitter);
    m_scrollArea->setWidget(m_viewport);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setAlignment(Qt::AlignCenter);
    m_scrollArea->viewport()->installEventFilter(this);

    m_toolsPanel = new ToolsPanel(m_splitter);

    m_splitter->addWidget(m_navigationPanel);
    m_splitter->addWidget(m_scrollArea);
    m_splitter->addWidget(m_toolsPanel);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setStretchFactor(2, 0);
    setCentralWidget(m_splitter);

    connect(m_splitter, &QSplitter::splitterMoved, this, [this](int, int) {
        savePanelWidths();
    });
    connect(m_navigationPanel, &NavigationPanel::closeRequested, this, [this]() {
        m_toggleNavAction->setChecked(false);
    });
    connect(m_navigationPanel, &NavigationPanel::pageSelected, this, &MainWindow::goToPage);
    connect(
        m_navigationPanel,
        &NavigationPanel::thumbnailDemandChanged,
        this,
        &MainWindow::scheduleVisibleThumbnails);
    connect(m_toolsPanel, &ToolsPanel::closeRequested, this, [this]() {
        m_toggleToolsAction->setChecked(false);
    });

    connect(m_scrollArea->verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        if (!m_suppressScrollScheduling) {
            scheduleVisiblePages();
        }
    });
    connect(m_scrollArea->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        if (!m_suppressScrollScheduling) {
            scheduleVisiblePages();
        }
    });
    connect(m_viewport, &PageViewport::devicePixelRatioChanged, this, [this](double) {
        scheduleVisiblePages();
    });
    connect(m_viewport, &PageViewport::pageTextRequested, this, [this](int pageIndex) {
        if (m_session->isOpen()) {
            m_worker->requestPageText(pageIndex, m_documentGeneration);
        }
    });
    connect(m_viewport, &PageViewport::selectionChanged, this, [this](bool) {
        updateDocumentActions();
    });
    connect(m_viewport, &PageViewport::copyRequested, this, &MainWindow::onCopyRequested);
    connect(m_viewport, &PageViewport::dragAutoScrollRequested, this, [this](const QPoint& globalPos) {
        if (!m_session->isOpen()) {
            return;
        }
        QWidget* vp = m_scrollArea->viewport();
        const QPoint vpPos = vp->mapFromGlobal(globalPos);
        constexpr int kEdgeMargin = 24;
        int deltaY = 0;
        if (vpPos.y() < kEdgeMargin) {
            deltaY = -std::clamp(kEdgeMargin - vpPos.y(), 6, 48);
        } else if (vpPos.y() > vp->height() - kEdgeMargin) {
            deltaY = std::clamp(vpPos.y() - (vp->height() - kEdgeMargin), 6, 48);
        }
        if (deltaY != 0) {
            QScrollBar* vBar = m_scrollArea->verticalScrollBar();
            const int oldVal = vBar->value();
            vBar->setValue(std::clamp(oldVal + deltaY, vBar->minimum(), vBar->maximum()));
            if (vBar->value() != oldVal) {
                m_viewport->updateDragSelection(m_viewport->mapFromGlobal(globalPos));
            }
        }
    });
}

void MainWindow::setupStatusBar()
{
    m_statusBar = new ViewerStatusBar(
        statusBar(),
        m_toggleNavAction,
        m_toggleToolsAction,
        m_fitWidthAction,
        m_fitPageAction,
        this);

    connect(m_statusBar, &ViewerStatusBar::previousPageRequested, this, [this]() {
        goToPage(m_currentPage - 1);
    });
    connect(m_statusBar, &ViewerStatusBar::nextPageRequested, this, [this]() {
        goToPage(m_currentPage + 1);
    });
    connect(m_statusBar, &ViewerStatusBar::goToPageRequested, this, &MainWindow::goToPage);
    connect(m_statusBar, &ViewerStatusBar::zoomInRequested, this, [this]() { zoomIn(); });
    connect(m_statusBar, &ViewerStatusBar::zoomOutRequested, this, [this]() { zoomOut(); });
    connect(m_statusBar, &ViewerStatusBar::zoomPercentRequested, this, [this](double zoomPercent) {
        setCustomZoomPercent(zoomPercent);
    });
}

void MainWindow::setNavigationPanelVisible(bool visible)
{
    if (!visible && !m_navigationPanel->isHidden()) {
        savePanelWidths();
    }
    m_layoutOptions.showNavigationPanel = visible;
    m_navigationPanel->setVisible(visible);
    if (visible) {
        applyPanelSizes();
    }
}

void MainWindow::setToolsPanelVisible(bool visible)
{
    if (!visible && !m_toolsPanel->isHidden()) {
        savePanelWidths();
    }
    m_layoutOptions.showToolsPanel = visible;
    m_toolsPanel->setVisible(visible);
    if (visible) {
        applyPanelSizes();
    }
}

void MainWindow::savePanelWidths()
{
    const QList<int> sizes = m_splitter->sizes();
    if (sizes.size() != 3) {
        return;
    }
    if (!m_navigationPanel->isHidden() && sizes[0] > 0) {
        m_layoutOptions.navigationPanelWidth = sizes[0];
    }
    if (!m_toolsPanel->isHidden() && sizes[2] > 0) {
        m_layoutOptions.toolsPanelWidth = sizes[2];
    }
}

void MainWindow::applyPanelSizes()
{
    const int navWidth = !m_navigationPanel->isHidden()
        ? std::max(1, m_layoutOptions.navigationPanelWidth)
        : 0;
    const int toolsWidth = !m_toolsPanel->isHidden()
        ? std::max(1, m_layoutOptions.toolsPanelWidth)
        : 0;
    const int totalWidth = m_splitter->width() > 0 ? m_splitter->width() : width();
    const int centerWidth = std::max(1, totalWidth - navWidth - toolsWidth);
    m_splitter->setSizes({navWidth, centerWidth, toolsWidth});
}

void MainWindow::loadSettings()
{
    QSettings settings(settingsFilePath(), QSettings::IniFormat);

    const QByteArray geometry = settings.value(QStringLiteral("window/geometry")).toByteArray();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    }

    m_layoutOptions.showNavigationPanel = settings.value(
        QStringLiteral("panels/navigationVisible"),
        m_layoutOptions.showNavigationPanel).toBool();
    m_layoutOptions.showToolsPanel = settings.value(
        QStringLiteral("panels/toolsVisible"),
        m_layoutOptions.showToolsPanel).toBool();
    const int maxPanelWidth = std::max(1, std::min(600, width() / 2));
    m_layoutOptions.navigationPanelWidth = std::clamp(
        settings.value(
            QStringLiteral("panels/navigationWidth"),
            m_layoutOptions.navigationPanelWidth).toInt(),
        1,
        maxPanelWidth);
    m_layoutOptions.toolsPanelWidth = std::clamp(
        settings.value(
            QStringLiteral("panels/toolsWidth"),
            m_layoutOptions.toolsPanelWidth).toInt(),
        1,
        maxPanelWidth);

    if (m_layoutOptions.showNavigationPanel && m_layoutOptions.showToolsPanel) {
        const int maxTotalWidth = std::max(2, width() - 200);
        const int totalPanelWidth = m_layoutOptions.navigationPanelWidth + m_layoutOptions.toolsPanelWidth;
        if (totalPanelWidth > maxTotalWidth) {
            const double scale = static_cast<double>(maxTotalWidth) / static_cast<double>(totalPanelWidth);
            m_layoutOptions.navigationPanelWidth = std::max(
                1,
                static_cast<int>(std::round(m_layoutOptions.navigationPanelWidth * scale)));
            m_layoutOptions.toolsPanelWidth = std::max(
                1,
                maxTotalWidth - m_layoutOptions.navigationPanelWidth);
        }
    }
}

void MainWindow::saveSettings()
{
    savePanelWidths();

    const QString path = settingsFilePath();
    QDir().mkpath(QFileInfo(path).absolutePath());

    QSettings settings(path, QSettings::IniFormat);
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("panels/navigationVisible"), m_layoutOptions.showNavigationPanel);
    settings.setValue(QStringLiteral("panels/toolsVisible"), m_layoutOptions.showToolsPanel);
    settings.setValue(QStringLiteral("panels/navigationWidth"), m_layoutOptions.navigationPanelWidth);
    settings.setValue(QStringLiteral("panels/toolsWidth"), m_layoutOptions.toolsPanelWidth);
    settings.sync();
}

void MainWindow::goToPage(int pageIndex)
{
    if (!m_session->isOpen() || m_session->pageCount() <= 0) {
        return;
    }

    const int clamped = std::clamp(pageIndex, 0, m_session->pageCount() - 1);
    const int targetY = std::max(
        0,
        static_cast<int>(std::round(m_viewport->pageTop(clamped) - PageViewport::canvasPadding())));

    QScrollBar* vBar = m_scrollArea->verticalScrollBar();
    {
        const QScopedValueRollback<bool> scrollGuard(m_suppressScrollScheduling, true);
        vBar->setValue(std::clamp(targetY, vBar->minimum(), vBar->maximum()));
    }

    m_currentPage = clamped;
    m_navigationPanel->setCurrentPage(m_currentPage);
    m_statusBar->setCurrentPage(m_currentPage, m_session->pageCount());
    updateStatusBar(m_currentPage);
    updateDocumentActions();
    scheduleVisiblePages(false);
}

void MainWindow::zoomIn(const std::optional<QPointF>& viewportAnchor)
{
    if (!m_session->isOpen()) {
        return;
    }

    double nextZoom = kMaxZoomPercent;
    for (double step : kZoomSteps) {
        if (step > m_zoomPercent + 0.1) {
            nextZoom = step;
            break;
        }
    }
    setCustomZoomPercent(nextZoom, viewportAnchor);
}

void MainWindow::zoomOut(const std::optional<QPointF>& viewportAnchor)
{
    if (!m_session->isOpen()) {
        return;
    }

    double prevZoom = kMinZoomPercent;
    for (auto it = kZoomSteps.crbegin(); it != kZoomSteps.crend(); ++it) {
        if (*it < m_zoomPercent - 0.1) {
            prevZoom = *it;
            break;
        }
    }
    setCustomZoomPercent(prevZoom, viewportAnchor);
}

void MainWindow::setCustomZoomPercent(double zoomPercent, const std::optional<QPointF>& viewportAnchor)
{
    m_zoomMode = ZoomMode::Custom;
    syncFitModeActions();
    applyZoomPercent(zoomPercent, viewportAnchor);
}

void MainWindow::applyZoomPercent(double zoomPercent, const std::optional<QPointF>& viewportAnchor)
{
    m_zoomPercent = std::clamp(zoomPercent, kMinZoomPercent, kMaxZoomPercent);
    m_statusBar->setZoomState(m_zoomPercent, m_zoomMode);
    if (!m_session->isOpen()) {
        return;
    }
    applyScale(kBaseScale * (m_zoomPercent / 100.0), viewportAnchor);
}

void MainWindow::applyScale(double newScale, const std::optional<QPointF>& viewportAnchor)
{
    if (std::abs(newScale - m_viewport->scale()) < 1e-6) {
        return;
    }

    QScrollBar* hBar = m_scrollArea->horizontalScrollBar();
    QScrollBar* vBar = m_scrollArea->verticalScrollBar();
    const QSize vpSize = m_scrollArea->viewport()->size();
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

    scheduleVisiblePages();
}

void MainWindow::applyFitZoomIfActive()
{
    if (m_applyingFitZoom || m_zoomMode == ZoomMode::Custom || !m_session->isOpen()) {
        return;
    }

    if (const auto fitPercent = computeFitZoomPercent(m_zoomMode); fitPercent.has_value()) {
        m_applyingFitZoom = true;
        applyZoomPercent(*fitPercent);
        m_applyingFitZoom = false;
    }
}

std::optional<double> MainWindow::computeFitZoomPercent(ZoomMode mode) const
{
    if (mode == ZoomMode::Custom || !m_session->isOpen() || m_viewport->pageCount() <= 0) {
        return std::nullopt;
    }

    const int pageIdx = std::clamp(m_currentPage, 0, m_viewport->pageCount() - 1);
    const QSizeF pagePt = m_viewport->pageSizePt(pageIdx);
    if (pagePt.width() <= 0.0 || (mode == ZoomMode::FitPage && pagePt.height() <= 0.0)) {
        return std::nullopt;
    }

    const QSize maxVp = m_scrollArea->maximumViewportSize();
    const QSize vpSize = (maxVp.width() > 0 && maxVp.height() > 0)
        ? maxVp
        : m_scrollArea->viewport()->size();
    const qreal padding = 2.0 * PageViewport::canvasPadding();
    const qreal fullAvailW = static_cast<qreal>(vpSize.width()) - padding;
    const qreal fullAvailH = static_cast<qreal>(vpSize.height()) - padding;

    if (fullAvailW <= 0.0 || (mode == ZoomMode::FitPage && fullAvailH <= 0.0)) {
        return kMinZoomPercent;
    }

    qreal availW = fullAvailW;
    const int vScrollW = std::max(0, m_scrollArea->verticalScrollBar()->sizeHint().width());

    double scale = 0.0;
    if (mode == ZoomMode::FitWidth) {
        const double tentativeScale = availW / pagePt.width();
        const bool needsVScroll = (m_viewport->pageCount() > 1)
            || (pagePt.height() * tentativeScale + padding > static_cast<qreal>(vpSize.height()));
        if (needsVScroll) {
            availW -= static_cast<qreal>(vScrollW);
            if (availW <= 0.0) {
                return kMinZoomPercent;
            }
        }
        scale = availW / pagePt.width();
    } else {
        if (m_viewport->pageCount() > 1) {
            availW -= static_cast<qreal>(vScrollW);
            if (availW <= 0.0) {
                return kMinZoomPercent;
            }
        }
        scale = std::min(availW / pagePt.width(), fullAvailH / pagePt.height());
    }

    const double percent = (scale / kBaseScale) * 100.0;
    return std::clamp(percent, kMinZoomPercent, kMaxZoomPercent);
}

void MainWindow::syncFitModeActions()
{
    const QSignalBlocker fitWidthBlocker(m_fitWidthAction);
    const QSignalBlocker fitPageBlocker(m_fitPageAction);
    m_fitWidthAction->setChecked(m_zoomMode == ZoomMode::FitWidth);
    m_fitPageAction->setChecked(m_zoomMode == ZoomMode::FitPage);
}

void MainWindow::scheduleVisiblePages(bool updateCurrentPage)
{
    if (!m_session->isOpen()) {
        return;
    }

    const QRect visibleRect(
        m_scrollArea->horizontalScrollBar()->value(),
        m_scrollArea->verticalScrollBar()->value(),
        m_scrollArea->viewport()->width(),
        m_scrollArea->viewport()->height());

    int currentPage = m_currentPage;
    const QList<int> needed = m_viewport->neededPagesForRect(visibleRect, &currentPage);

    if (updateCurrentPage && currentPage >= 0 && currentPage != m_currentPage) {
        m_currentPage = currentPage;
        m_navigationPanel->setCurrentPage(m_currentPage);
        m_statusBar->setCurrentPage(m_currentPage, m_session->pageCount());
        updateStatusBar(m_currentPage);
        updateDocumentActions();
    }

    if (!needed.isEmpty()) {
        m_worker->setPendingRenders(needed, m_viewport->scale(), m_viewport->devicePixelRatioF(), m_documentGeneration);
        m_hasPendingRenders = true;
    } else if (m_hasPendingRenders) {
        m_worker->clearPendingRenders();
        m_hasPendingRenders = false;
    }
}

void MainWindow::scheduleVisibleThumbnails()
{
    if (!m_session->isOpen()) {
        if (m_hasPendingThumbnails) {
            m_worker->clearPendingThumbnails();
            m_hasPendingThumbnails = false;
        }
        return;
    }

    const QList<int> needed = m_navigationPanel->neededThumbnailPages();
    if (!needed.isEmpty()) {
        m_worker->setPendingThumbnails(
            needed,
            ThumbnailModel::kRenderMaxWidthPx,
            m_navigationPanel->thumbnailDevicePixelRatio(),
            m_documentGeneration);
        m_hasPendingThumbnails = true;
    } else if (m_hasPendingThumbnails) {
        m_worker->clearPendingThumbnails();
        m_hasPendingThumbnails = false;
    }
}

void MainWindow::updateDocumentActions()
{
    const bool isOpen = m_session->isOpen();
    const int pageCount = m_session->pageCount();
    const bool hasPages = isOpen && pageCount > 0;

    m_closeAction->setEnabled(isOpen);
    m_copyAction->setEnabled(isOpen && m_viewport->hasSelection());
    m_selectAllAction->setEnabled(hasPages);
    m_zoomInAction->setEnabled(isOpen);
    m_zoomOutAction->setEnabled(isOpen);
    m_actualSizeAction->setEnabled(isOpen);
    m_fitWidthAction->setEnabled(isOpen);
    m_fitPageAction->setEnabled(isOpen);
    m_prevPageAction->setEnabled(hasPages && m_currentPage > 0);
    m_nextPageAction->setEnabled(hasPages && m_currentPage + 1 < pageCount);
    m_goToPageAction->setEnabled(hasPages);
}

void MainWindow::updateStatusBar(int /*pageIndex*/, qint64 lastRenderMs)
{
    QString msg = QStringLiteral("PDF %1")
                      .arg(QString::fromStdString(m_session->pdfVersion()));
    if (lastRenderMs >= 0) {
        msg += QStringLiteral(" | Rendered in %1 ms").arg(lastRenderMs);
    }
    m_statusBar->setStatusText(msg);
}
