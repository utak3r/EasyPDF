#include "ui/MainWindow.h"

#include "core/DocumentSession.h"
#include "render/PdfWorker.h"
#include "ui/PageViewport.h"

#include <QFileInfo>
#include <QImage>
#include <QScrollArea>
#include <QStatusBar>

#include <cmath>
#include <filesystem>

namespace {
constexpr double kDefaultScale = 96.0 / 72.0;
}

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , m_session(std::make_unique<easypdf::core::DocumentSession>())
    , m_worker(new PdfWorker(this))
{
    setWindowTitle(QStringLiteral("EasyPDF"));
    resize(1000, 800);

    m_viewport = new PageViewport(this);
    m_viewport->setMessage(QStringLiteral("Usage: EasyPDF <path-to-file.pdf>"));

    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidget(m_viewport);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setAlignment(Qt::AlignCenter);
    setCentralWidget(m_scrollArea);

    connect(m_worker, &PdfWorker::documentOpened, this, &MainWindow::onDocumentOpened);
    connect(m_worker, &PdfWorker::documentOpenFailed, this, &MainWindow::onDocumentOpenFailed);
    connect(m_worker, &PdfWorker::pageRendered, this, &MainWindow::onPageRendered);
    connect(m_worker, &PdfWorker::pageRenderFailed, this, &MainWindow::onPageRenderFailed);
    connect(m_viewport, &PageViewport::devicePixelRatioChanged, this, [this](double dpr) {
        if (m_session->isOpen()) {
            m_worker->requestPageRender(0, kDefaultScale, dpr);
        }
    });
}

MainWindow::~MainWindow() = default;

void MainWindow::openPdf(const QString& filePath)
{
    m_session->reset(std::filesystem::path(filePath.toStdWString()));
    m_scrollArea->setWidgetResizable(true);
    m_viewport->setMessage(
        QStringLiteral("Loading %1...").arg(QFileInfo(filePath).fileName()));
    statusBar()->showMessage(QStringLiteral("Opening %1...").arg(filePath));

    m_worker->openDocument(filePath);
}

void MainWindow::onDocumentOpened(const QString& filePath, int pageCount, const QString& pdfVersion)
{
    m_session->setMetadata(pageCount, pdfVersion.toStdString());
    setWindowTitle(QStringLiteral("%1 - EasyPDF").arg(QFileInfo(filePath).fileName()));
    m_worker->requestPageRender(0, kDefaultScale, devicePixelRatioF());
}

void MainWindow::onDocumentOpenFailed(const QString& errorMessage)
{
    m_scrollArea->setWidgetResizable(true);
    m_viewport->setMessage(errorMessage);
    statusBar()->showMessage(errorMessage);
}

void MainWindow::onPageRendered(
    int pageIndex,
    const QImage& image,
    double pageWidthPt,
    double pageHeightPt,
    qint64 elapsedMs)
{
    m_scrollArea->setWidgetResizable(false);
    m_viewport->setPageImage(image);

    statusBar()->showMessage(
        QStringLiteral("Page %1 / %2 | PDF %3 | %4x%5 pt | Rendered in %6 ms")
            .arg(pageIndex + 1)
            .arg(m_session->pageCount())
            .arg(QString::fromStdString(m_session->pdfVersion()))
            .arg(std::lround(pageWidthPt))
            .arg(std::lround(pageHeightPt))
            .arg(elapsedMs));
}

void MainWindow::onPageRenderFailed(int pageIndex, const QString& errorMessage)
{
    const QString msg = QStringLiteral("Page %1: %2").arg(pageIndex + 1).arg(errorMessage);
    m_scrollArea->setWidgetResizable(true);
    m_viewport->setMessage(msg);
    statusBar()->showMessage(msg);
}
