// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/MainWindow.h"

#include "core/DocumentSession.h"
#include "render/PageTileCache.h"
#include "render/PdfWorker.h"
#include "ui/AppSettings.h"
#include "ui/DocumentView.h"
#include "ui/NavigationPanel.h"
#include "ui/ThumbnailModel.h"
#include "ui/ToolsPanel.h"
#include "ui/ViewerStatusBar.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>

namespace {

constexpr std::size_t kThumbnailCacheMaxBytes = 32ULL * 1024 * 1024;

QString emptyViewportMessage()
{
    return QStringLiteral("Open a PDF file (Ctrl+O) or pass a file path on the command line.");
}

} // namespace

MainWindow::MainWindow(const UiLayoutOptions& layoutOptions, QWidget* parent)
    : QMainWindow(parent)
    , m_layoutOptions(layoutOptions)
    , m_session(std::make_unique<easypdf::core::DocumentSession>())
    , m_cache(std::make_unique<PageTileCache>())
    , m_thumbnailCache(std::make_unique<PageTileCache>(kThumbnailCacheMaxBytes))
    , m_worker(std::make_unique<PdfWorker>())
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
    connect(m_worker.get(), &PdfWorker::pageImagesReady, this, &MainWindow::onPageImagesReady);
    connect(m_worker.get(), &PdfWorker::imageExtracted, this, &MainWindow::onImageExtracted);
    connect(m_worker.get(), &PdfWorker::imageExtractFailed, this, &MainWindow::onImageExtractFailed);

    loadWindowSettings(this, m_layoutOptions);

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
    m_statusBar->setZoomState(m_documentView->zoomPercent(), m_documentView->zoomMode());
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

    m_session->reset(std::filesystem::path(filePath.toStdWString()));
    resetDocumentState(
        tr("Loading %1...").arg(fileInfo.fileName()),
        tr("Opening %1...").arg(filePath),
        false);

    m_hasPendingOpen = true;
    m_worker->openDocument(filePath, m_documentGeneration);
}

void MainWindow::closeDocument()
{
    m_hasPendingOpen = false;
    m_worker->closeDocument();
    m_session->reset({});
    resetDocumentState(emptyViewportMessage(), tr("Ready"), true);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    savePanelWidths();
    saveWindowSettings(this, m_layoutOptions);
    QMainWindow::closeEvent(event);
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
    m_documentView->setDocumentPages(pageSizesPt);
    syncFitModeActions();

    m_navigationPanel->setDocumentPages(pageSizesPt);
    m_navigationPanel->setDocumentToc(toc);
    m_navigationPanel->setCurrentPage(m_currentPage);
    m_toolsPanel->setDocumentOpen(true);
    m_statusBar->setDocumentOpen(true, m_session->pageCount());
    m_statusBar->setCurrentPage(m_currentPage, m_session->pageCount());
    m_statusBar->setZoomState(m_documentView->zoomPercent(), m_documentView->zoomMode());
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
    m_session->reset({});
    resetDocumentState(errorMessage, errorMessage, true);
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
    if (std::abs(scale - m_documentView->scale()) < 1e-6) {
        m_documentView->updatePage(pageIndex);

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
    m_documentView->setPageText(pageIndex, pageText);
}

void MainWindow::onPageImagesReady(
    int pageIndex,
    const QList<PageImageRegion>& images,
    quint64 generation)
{
    if (!m_session->isOpen() || generation != m_documentGeneration) {
        return;
    }
    m_documentView->setPageImages(pageIndex, images);
}

void MainWindow::onSaveImageRequested(int pageIndex, const QList<int>& objectPath)
{
    if (!m_session->isOpen()) {
        return;
    }
    m_statusBar->setStatusText(tr("Extracting image..."));
    m_worker->extractImage(pageIndex, objectPath, m_documentGeneration);
}

void MainWindow::onImageExtracted(int pageIndex, const ExtractedImage& extracted, quint64 generation)
{
    if (!m_session->isOpen() || generation != m_documentGeneration) {
        return;
    }

    const bool hasRawJpeg = !extracted.rawJpegData.isEmpty();
    const QString docPath = QString::fromStdWString(m_session->filePath().wstring());
    const QString baseName = QFileInfo(docPath).completeBaseName();
    const QString defaultExt = hasRawJpeg ? QStringLiteral("jpg") : QStringLiteral("png");
    const QString defaultFileName = QStringLiteral("%1_page%2.%3")
                                        .arg(baseName.isEmpty() ? QStringLiteral("image") : baseName)
                                        .arg(pageIndex + 1)
                                        .arg(defaultExt);
    const QString initialDir = m_lastSaveImageDir.isEmpty() ? m_lastOpenDir : m_lastSaveImageDir;
    const QString initialPath = initialDir.isEmpty()
        ? defaultFileName
        : QDir(initialDir).filePath(defaultFileName);

    const QString filters = hasRawJpeg
        ? tr("JPEG Image (*.jpg *.jpeg);;PNG Image (*.png)")
        : tr("PNG Image (*.png);;JPEG Image (*.jpg *.jpeg)");

    QString selectedFilter;
    QString savePath = QFileDialog::getSaveFileName(
        this,
        tr("Save Image"),
        initialPath,
        filters,
        &selectedFilter);
    if (savePath.isEmpty()) {
        updateStatusBar(m_currentPage);
        return;
    }

    if (QFileInfo(savePath).suffix().isEmpty()) {
        const bool chooseJpg = selectedFilter.contains(QStringLiteral("*.jpg"), Qt::CaseInsensitive);
        savePath += chooseJpg ? QStringLiteral(".jpg") : QStringLiteral(".png");
        if (QFileInfo::exists(savePath)) {
            const auto answer = QMessageBox::question(
                this,
                tr("Overwrite File"),
                tr("%1 already exists.\nDo you want to replace it?").arg(QFileInfo(savePath).fileName()));
            if (answer != QMessageBox::Yes) {
                updateStatusBar(m_currentPage);
                return;
            }
        }
    }

    const QFileInfo saveInfo(savePath);
    if (!saveInfo.absolutePath().isEmpty()) {
        m_lastSaveImageDir = saveInfo.absolutePath();
    }

    const QString ext = saveInfo.suffix().toLower();
    bool saved = false;
    if (hasRawJpeg && (ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg"))) {
        QSaveFile outFile(savePath);
        if (outFile.open(QIODevice::WriteOnly)
            && outFile.write(extracted.rawJpegData) == extracted.rawJpegData.size()) {
            saved = outFile.commit();
        }
    } else {
        QImage img = extracted.image;
        if (img.isNull() && hasRawJpeg) {
            img.loadFromData(extracted.rawJpegData, "JPEG");
        }
        if (!img.isNull()) {
            saved = img.save(savePath);
        }
    }

    if (saved) {
        m_statusBar->setStatusText(tr("Saved image to %1").arg(saveInfo.fileName()));
    } else {
        updateStatusBar(m_currentPage);
        QMessageBox::warning(
            this,
            tr("Save Image"),
            tr("Failed to save image to %1.").arg(savePath));
    }
}

void MainWindow::onImageExtractFailed(int /*pageIndex*/, const QString& errorMessage, quint64 generation)
{
    if (!m_session->isOpen() || generation != m_documentGeneration) {
        return;
    }
    updateStatusBar(m_currentPage);
    QMessageBox::warning(this, tr("Save Image"), errorMessage);
}

void MainWindow::onCopyRequested()
{
    const QString text = m_documentView->selectedText();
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
    m_documentView->selectAllOnCurrentPage();
}

void MainWindow::onFitWidthToggled(bool checked)
{
    m_documentView->setFitMode(checked ? ZoomMode::FitWidth : ZoomMode::Custom);
    syncFitModeActions();
}

void MainWindow::onFitPageToggled(bool checked)
{
    m_documentView->setFitMode(checked ? ZoomMode::FitPage : ZoomMode::Custom);
    syncFitModeActions();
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

    m_zoomInAction = viewMenu->addAction(tr("Zoom &In"), this, [this]() { m_documentView->zoomIn(); });
    m_zoomInAction->setShortcuts({QKeySequence::ZoomIn, QKeySequence(Qt::CTRL | Qt::Key_Equal)});

    m_zoomOutAction = viewMenu->addAction(tr("Zoom &Out"), this, [this]() { m_documentView->zoomOut(); });
    m_zoomOutAction->setShortcut(QKeySequence::ZoomOut);

    m_actualSizeAction = viewMenu->addAction(tr("&Actual Size (100%)"), this, [this]() {
        m_documentView->setCustomZoomPercent(100.0);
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

    m_documentView = new DocumentView(
        m_cache.get(),
        m_layoutOptions.defaultZoomMode,
        m_layoutOptions.defaultZoomPercent,
        m_splitter);
    m_documentView->showMessage(emptyViewportMessage(), false);

    m_toolsPanel = new ToolsPanel(m_splitter);

    m_splitter->addWidget(m_navigationPanel);
    m_splitter->addWidget(m_documentView);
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

    connect(m_documentView, &DocumentView::visiblePagesChanged, this, &MainWindow::scheduleVisiblePages);
    connect(m_documentView, &DocumentView::zoomStateChanged, this, [this](double zoomPercent, ZoomMode mode) {
        m_statusBar->setZoomState(zoomPercent, mode);
        syncFitModeActions();
    });
    connect(m_documentView, &DocumentView::pageTextRequested, this, [this](int pageIndex) {
        if (m_session->isOpen()) {
            m_worker->requestPageText(pageIndex, m_documentGeneration);
        }
    });
    connect(m_documentView, &DocumentView::selectionChanged, this, [this](bool) {
        updateDocumentActions();
    });
    connect(m_documentView, &DocumentView::copyRequested, this, &MainWindow::onCopyRequested);
    connect(m_documentView, &DocumentView::saveImageRequested, this, &MainWindow::onSaveImageRequested);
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
    connect(m_statusBar, &ViewerStatusBar::zoomInRequested, this, [this]() { m_documentView->zoomIn(); });
    connect(m_statusBar, &ViewerStatusBar::zoomOutRequested, this, [this]() { m_documentView->zoomOut(); });
    connect(m_statusBar, &ViewerStatusBar::zoomPercentRequested, this, [this](double zoomPercent) {
        m_documentView->setCustomZoomPercent(zoomPercent);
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

void MainWindow::resetDocumentState(
    const QString& viewportMessage,
    const QString& statusText,
    bool resetZoomAndTitle)
{
    ++m_documentGeneration;
    m_worker->clearPendingRenders();
    m_hasPendingRenders = false;
    m_cache->clear();
    m_worker->clearPendingThumbnails();
    m_hasPendingThumbnails = false;
    m_thumbnailCache->clear();
    m_currentPage = 0;

    m_navigationPanel->setDocumentOpen(false);
    m_toolsPanel->setDocumentOpen(false);
    m_statusBar->setDocumentOpen(false, 0);

    if (resetZoomAndTitle) {
        setWindowTitle(QStringLiteral("EasyPDF"));
        m_documentView->showMessage(viewportMessage, true);
        syncFitModeActions();
    } else {
        m_documentView->showMessage(viewportMessage, false);
    }

    m_statusBar->setStatusText(statusText);
    updateDocumentActions();
}

void MainWindow::goToPage(int pageIndex)
{
    if (!m_session->isOpen() || m_session->pageCount() <= 0) {
        return;
    }

    const int clamped = std::clamp(pageIndex, 0, m_session->pageCount() - 1);
    m_currentPage = clamped;
    m_navigationPanel->setCurrentPage(m_currentPage);
    m_statusBar->setCurrentPage(m_currentPage, m_session->pageCount());
    updateStatusBar(m_currentPage);
    updateDocumentActions();
    m_documentView->goToPage(clamped);
}

void MainWindow::syncFitModeActions()
{
    const QSignalBlocker fitWidthBlocker(m_fitWidthAction);
    const QSignalBlocker fitPageBlocker(m_fitPageAction);
    m_fitWidthAction->setChecked(m_documentView->zoomMode() == ZoomMode::FitWidth);
    m_fitPageAction->setChecked(m_documentView->zoomMode() == ZoomMode::FitPage);
}

void MainWindow::scheduleVisiblePages(bool updateCurrentPage)
{
    if (!m_session->isOpen()) {
        return;
    }

    int currentPage = m_currentPage;
    const QList<int> needed = m_documentView->neededPages(&currentPage);

    if (updateCurrentPage && currentPage >= 0 && currentPage != m_currentPage) {
        m_currentPage = currentPage;
        m_documentView->setCurrentPage(m_currentPage);
        m_navigationPanel->setCurrentPage(m_currentPage);
        m_statusBar->setCurrentPage(m_currentPage, m_session->pageCount());
        updateStatusBar(m_currentPage);
        updateDocumentActions();
    }

    if (!needed.isEmpty()) {
        m_worker->setPendingRenders(
            needed,
            m_documentView->scale(),
            m_documentView->viewportDevicePixelRatio(),
            m_documentGeneration);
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
    m_copyAction->setEnabled(isOpen && m_documentView->hasSelection());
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
