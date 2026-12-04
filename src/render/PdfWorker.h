#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QSizeF>
#include <QString>
#include <QThread>

class PdfWorker final : public QObject {
    Q_OBJECT

public:
    explicit PdfWorker(QObject* parent = nullptr);
    ~PdfWorker() override;

    PdfWorker(const PdfWorker&) = delete;
    PdfWorker& operator=(const PdfWorker&) = delete;

    void openDocument(const QString& filePath);
    void closeDocument();

    // Replaces any queued (not yet started) render requests with the given
    // page list in LIFO priority order (last element renders first).
    void setPendingRenders(const QList<int>& pageIndices, double scale, double devicePixelRatio);
    void clearPendingRenders();

signals:
    void documentOpened(const QString& filePath, const QList<QSizeF>& pageSizesPt, const QString& pdfVersion);
    void documentOpenFailed(const QString& errorMessage);
    void pageRendered(int pageIndex, double scale, double devicePixelRatio, const QImage& image, qint64 elapsedMs);
    void pageRenderFailed(int pageIndex, const QString& errorMessage);

private:
    class WorkerImpl;

    QThread m_thread;
    WorkerImpl* m_impl = nullptr;
};
