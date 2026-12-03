#pragma once

#include <QImage>
#include <QObject>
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
    void requestPageRender(int pageIndex, double scale, double devicePixelRatio);

signals:
    void documentOpened(const QString& filePath, int pageCount, const QString& pdfVersion);
    void documentOpenFailed(const QString& errorMessage);
    void pageRendered(int pageIndex, const QImage& image, double pageWidthPt, double pageHeightPt, qint64 elapsedMs);
    void pageRenderFailed(int pageIndex, const QString& errorMessage);

private:
    class WorkerImpl;

    QThread m_thread;
    WorkerImpl* m_impl = nullptr;
};
