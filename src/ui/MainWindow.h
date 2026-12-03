#pragma once

#include <QMainWindow>
#include <QString>

#include <memory>

namespace easypdf::core {
class DocumentSession;
}

class PageViewport;
class PdfWorker;
class QImage;
class QScrollArea;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void openPdf(const QString& filePath);

private slots:
    void onDocumentOpened(const QString& filePath, int pageCount, const QString& pdfVersion);
    void onDocumentOpenFailed(const QString& errorMessage);
    void onPageRendered(int pageIndex, const QImage& image, double pageWidthPt, double pageHeightPt, qint64 elapsedMs);
    void onPageRenderFailed(int pageIndex, const QString& errorMessage);

private:
    std::unique_ptr<easypdf::core::DocumentSession> m_session;
    PdfWorker* m_worker = nullptr;
    QScrollArea* m_scrollArea = nullptr;
    PageViewport* m_viewport = nullptr;
};
