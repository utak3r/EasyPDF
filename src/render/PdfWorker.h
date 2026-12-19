// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QThread>
#include <QtGlobal>

struct TocItem {
    QString title;
    int pageIndex = -1;
    bool expanded = false;
    QList<TocItem> children;
};

struct PageText {
    int pageIndex = -1;
    QString text;
    // Parallel to text.size() (UTF-16 code units). Each rect is in top-down
    // PDF page coordinates (points), matching FPDF_RenderPageBitmap space.
    QList<QRectF> charRectsPt;
};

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

    // Replaces any queued (not yet started) thumbnail requests in top-to-bottom
    // FIFO order. Main page renders always run first.
    void setPendingThumbnails(const QList<int>& pageIndices, int maxWidthPx, double devicePixelRatio, quint64 generation);
    void clearPendingThumbnails();

    // Lazily extracts character text and bounding boxes for a single page.
    void requestPageText(int pageIndex, quint64 generation);

signals:
    void documentOpened(
        const QString& filePath,
        const QList<QSizeF>& pageSizesPt,
        const QString& pdfVersion,
        const QList<TocItem>& toc);
    void documentOpenFailed(const QString& errorMessage);
    void pageRendered(int pageIndex, double scale, double devicePixelRatio, const QImage& image, qint64 elapsedMs);
    void pageRenderFailed(int pageIndex, const QString& errorMessage);
    void thumbnailRendered(int pageIndex, double devicePixelRatio, const QImage& image, quint64 generation);
    void pageTextReady(int pageIndex, const PageText& pageText, quint64 generation);

private:
    class WorkerImpl;

    QThread m_thread;
    WorkerImpl* m_impl = nullptr;
};
