#pragma once

#include <QList>
#include <QMainWindow>
#include <QSizeF>
#include <QString>

#include <memory>

namespace easypdf::core {
class DocumentSession;
}

class PageTileCache;
class PageViewport;
class PdfWorker;
class QEvent;
class QImage;
class QObject;
class QScrollArea;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void openPdf(const QString& filePath);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void onDocumentOpened(const QString& filePath, const QList<QSizeF>& pageSizesPt, const QString& pdfVersion);
    void onDocumentOpenFailed(const QString& errorMessage);
    void onPageRendered(int pageIndex, double scale, double devicePixelRatio, const QImage& image, qint64 elapsedMs);
    void onPageRenderFailed(int pageIndex, const QString& errorMessage);

private:
    void scheduleVisiblePages();
    void updateStatusBar(int pageIndex, qint64 lastRenderMs = -1);

    std::unique_ptr<easypdf::core::DocumentSession> m_session;
    std::unique_ptr<PageTileCache> m_cache;
    PdfWorker* m_worker = nullptr;
    QScrollArea* m_scrollArea = nullptr;
    PageViewport* m_viewport = nullptr;
    int m_currentPage = 0;
};
