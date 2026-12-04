#include "ui/MainWindow.h"

#include "core/DocumentSession.h"
#include "render/PageTileCache.h"
#include "render/PdfWorker.h"
#include "ui/PageViewport.h"

#include <QEvent>
#include <QFileInfo>
#include <QImage>
#include <QScrollArea>
#include <QScrollBar>
#include <QStatusBar>

#include <filesystem>

namespace {
constexpr double kDefaultScale = 96.0 / 72.0;
}

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , m_session(std::make_unique<easypdf::core::DocumentSession>())
    , m_cache(std::make_unique<PageTileCache>())
    , m_worker(new PdfWorker(this))
{
    setWindowTitle(QStringLiteral("EasyPDF"));
    resize(1000, 800);

    m_viewport = new PageViewport(m_cache.get(), this);
    m_viewport->setMessage(QStringLiteral("Usage: EasyPDF <path-to-file.pdf>"));

    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidget(m_viewport);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setAlignment(Qt::AlignCenter);
    m_scrollArea->viewport()->installEventFilter(this);
    setCentralWidget(m_scrollArea);

    connect(m_worker, &PdfWorker::documentOpened, this, &MainWindow::onDocumentOpened);
    connect(m_worker, &PdfWorker::documentOpenFailed, this, &MainWindow::onDocumentOpenFailed);
    connect(m_worker, &PdfWorker::pageRendered, this, &MainWindow::onPageRendered);
    connect(m_worker, &PdfWorker::pageRenderFailed, this, &MainWindow::onPageRenderFailed);

    connect(m_scrollArea->verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        scheduleVisiblePages();
    });
    connect(m_scrollArea->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        scheduleVisiblePages();
    });
    connect(m_viewport, &PageViewport::devicePixelRatioChanged, this, [this](double) {
        scheduleVisiblePages();
    });
}

MainWindow::~MainWindow() = default;

void MainWindow::openPdf(const QString& filePath)
{
    m_worker->clearPendingRenders();
    m_cache->clear();
    m_currentPage = 0;

    m_session->reset(std::filesystem::path(filePath.toStdWString()));
    m_scrollArea->setWidgetResizable(true);
    m_viewport->setMessage(
        QStringLiteral("Loading %1...").arg(QFileInfo(filePath).fileName()));
    statusBar()->showMessage(QStringLiteral("Opening %1...").arg(filePath));

    m_worker->openDocument(filePath);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_scrollArea->viewport() && event->type() == QEvent::Resize) {
        scheduleVisiblePages();
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::onDocumentOpened(
    const QString& filePath,
    const QList<QSizeF>& pageSizesPt,
    const QString& pdfVersion)
{
    m_session->setMetadata(static_cast<int>(pageSizesPt.size()), pdfVersion.toStdString());
    setWindowTitle(QStringLiteral("%1 - EasyPDF").arg(QFileInfo(filePath).fileName()));

    m_scrollArea->setWidgetResizable(false);
    m_viewport->setDocumentPages(pageSizesPt, kDefaultScale);
    m_scrollArea->verticalScrollBar()->setValue(0);
    m_scrollArea->horizontalScrollBar()->setValue(0);

    m_currentPage = 0;
    updateStatusBar(0);
    scheduleVisiblePages();
}

void MainWindow::onDocumentOpenFailed(const QString& errorMessage)
{
    m_scrollArea->setWidgetResizable(true);
    m_viewport->setMessage(errorMessage);
    statusBar()->showMessage(errorMessage);
}

void MainWindow::onPageRendered(
    int pageIndex,
    double scale,
    double devicePixelRatio,
    const QImage& image,
    qint64 elapsedMs)
{
    m_cache->insert(PageCacheKey::make(pageIndex, scale, devicePixelRatio), image);
    m_viewport->updatePage(pageIndex);

    if (pageIndex == m_currentPage) {
        updateStatusBar(m_currentPage, elapsedMs);
    }
}

void MainWindow::onPageRenderFailed(int pageIndex, const QString& errorMessage)
{
    statusBar()->showMessage(
        QStringLiteral("Page %1: %2").arg(pageIndex + 1).arg(errorMessage));
}

void MainWindow::scheduleVisiblePages()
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

    if (currentPage >= 0 && currentPage != m_currentPage) {
        m_currentPage = currentPage;
        updateStatusBar(m_currentPage);
    }

    m_worker->setPendingRenders(needed, m_viewport->scale(), m_viewport->devicePixelRatioF());
}

void MainWindow::updateStatusBar(int pageIndex, qint64 lastRenderMs)
{
    QString msg = QStringLiteral("Page %1 / %2 | PDF %3")
                      .arg(pageIndex + 1)
                      .arg(m_session->pageCount())
                      .arg(QString::fromStdString(m_session->pdfVersion()));
    if (lastRenderMs >= 0) {
        msg += QStringLiteral(" | Rendered in %1 ms").arg(lastRenderMs);
    }
    statusBar()->showMessage(msg);
}
