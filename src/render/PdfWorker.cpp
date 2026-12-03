#include "render/PdfWorker.h"

#include <QElapsedTimer>
#include <QFile>
#include <QMetaObject>

#include <fpdfview.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>

namespace {

constexpr int kMaxRenderDimension = 8192;
constexpr std::int64_t kMaxBitmapBytes = 256LL * 1024 * 1024; // 256 MB (ARGB32)

struct FpdfDocDeleter {
    void operator()(FPDF_DOCUMENT doc) const noexcept { FPDF_CloseDocument(doc); }
};
struct FpdfPageDeleter {
    void operator()(FPDF_PAGE page) const noexcept { FPDF_ClosePage(page); }
};
struct FpdfBitmapDeleter {
    void operator()(FPDF_BITMAP bmp) const noexcept { FPDFBitmap_Destroy(bmp); }
};

using UniqueFpdfDocument = std::unique_ptr<std::remove_pointer_t<FPDF_DOCUMENT>, FpdfDocDeleter>;
using UniqueFpdfPage = std::unique_ptr<std::remove_pointer_t<FPDF_PAGE>, FpdfPageDeleter>;
using UniqueFpdfBitmap = std::unique_ptr<std::remove_pointer_t<FPDF_BITMAP>, FpdfBitmapDeleter>;

int readPdfBlock(void* param, unsigned long position, unsigned char* pBuf, unsigned long size)
{
    auto* file = static_cast<QFile*>(param);
    if (!file || !pBuf) {
        return 0;
    }
    if (size == 0) {
        return 1;
    }
    if (!file->seek(static_cast<qint64>(position))) {
        return 0;
    }

    qint64 remaining = static_cast<qint64>(size);
    char* out = reinterpret_cast<char*>(pBuf);
    while (remaining > 0) {
        const qint64 n = file->read(out, remaining);
        if (n <= 0) {
            return 0;
        }
        out += n;
        remaining -= n;
    }
    return 1;
}

QString pdfiumErrorMessage(unsigned long errorCode)
{
    switch (errorCode) {
    case FPDF_ERR_FILE:
        return QStringLiteral("File not found or could not be opened.");
    case FPDF_ERR_FORMAT:
        return QStringLiteral("File is not a valid PDF or is corrupted.");
    case FPDF_ERR_PASSWORD:
        return QStringLiteral("PDF is password-protected (password required).");
    case FPDF_ERR_SECURITY:
        return QStringLiteral("PDF uses an unsupported security scheme.");
    case FPDF_ERR_PAGE:
        return QStringLiteral("Requested page was not found or has a content error.");
    default:
        return QStringLiteral("Unknown PDFium error (code %1).").arg(errorCode);
    }
}

} // namespace

class PdfWorker::WorkerImpl final : public QObject {
public:
    explicit WorkerImpl(PdfWorker* owner)
        : m_owner(owner)
    {
    }

    void initialize()
    {
        FPDF_LIBRARY_CONFIG config{};
        config.version = 2;
        FPDF_InitLibraryWithConfig(&config);
        m_initialized = true;
    }

    void shutdown()
    {
        m_document.reset();
        m_file.reset();
        if (m_initialized) {
            FPDF_DestroyLibrary();
            m_initialized = false;
        }
    }

    void openDocument(const QString& filePath)
    {
        m_document.reset();
        m_file.reset();

        auto file = std::make_unique<QFile>(filePath);
        if (!file->open(QIODevice::ReadOnly)) {
            emit m_owner->documentOpenFailed(
                QStringLiteral("Failed to open file: %1").arg(filePath));
            return;
        }

        const qint64 fileSize = file->size();
        if (fileSize <= 0) {
            emit m_owner->documentOpenFailed(
                QStringLiteral("File is empty: %1").arg(filePath));
            return;
        }
        if (fileSize > static_cast<qint64>(std::numeric_limits<unsigned long>::max())) {
            emit m_owner->documentOpenFailed(
                QStringLiteral("File exceeds 4 GB PDFium stream limit: %1").arg(filePath));
            return;
        }

        m_file = std::move(file);
        m_fileAccess = {};
        m_fileAccess.m_FileLen = static_cast<unsigned long>(fileSize);
        m_fileAccess.m_GetBlock = &readPdfBlock;
        m_fileAccess.m_Param = m_file.get();

        m_document.reset(FPDF_LoadCustomDocument(&m_fileAccess, nullptr));
        if (!m_document) {
            m_file.reset();
            emit m_owner->documentOpenFailed(
                QStringLiteral("Failed to load PDF: %1")
                    .arg(pdfiumErrorMessage(FPDF_GetLastError())));
            return;
        }

        const int pageCount = FPDF_GetPageCount(m_document.get());
        if (pageCount <= 0) {
            m_document.reset();
            m_file.reset();
            emit m_owner->documentOpenFailed(
                QStringLiteral("PDF document contains no pages."));
            return;
        }

        QString pdfVersion = QStringLiteral("unknown");
        int rawVersion = 0;
        if (FPDF_GetFileVersion(m_document.get(), &rawVersion) && rawVersion > 0) {
            pdfVersion = QStringLiteral("%1.%2").arg(rawVersion / 10).arg(rawVersion % 10);
        }

        emit m_owner->documentOpened(filePath, pageCount, pdfVersion);
    }

    void renderPage(int pageIndex, double scale, double devicePixelRatio)
    {
        if (!m_document) {
            emit m_owner->pageRenderFailed(pageIndex, QStringLiteral("No PDF document is open."));
            return;
        }

        QElapsedTimer timer;
        timer.start();

        UniqueFpdfPage page(FPDF_LoadPage(m_document.get(), pageIndex));
        if (!page) {
            emit m_owner->pageRenderFailed(
                pageIndex,
                QStringLiteral("Failed to load page %1.").arg(pageIndex + 1));
            return;
        }

        const double pageWidthPt = FPDF_GetPageWidthF(page.get());
        const double pageHeightPt = FPDF_GetPageHeightF(page.get());
        if (!std::isfinite(pageWidthPt) || !std::isfinite(pageHeightPt)
            || pageWidthPt <= 0.0 || pageHeightPt <= 0.0) {
            emit m_owner->pageRenderFailed(
                pageIndex,
                QStringLiteral("Page %1 has invalid dimensions.").arg(pageIndex + 1));
            return;
        }

        double effectiveScale = std::max(0.05, scale) * std::max(1.0, devicePixelRatio);

        // Enforce per-dimension ceiling while preserving aspect ratio (avoids int overflow).
        const double maxDimPt = std::max(pageWidthPt, pageHeightPt);
        if (maxDimPt * effectiveScale > static_cast<double>(kMaxRenderDimension)) {
            effectiveScale = static_cast<double>(kMaxRenderDimension) / maxDimPt;
        }

        // Enforce total bitmap byte budget (4 bytes/pixel for ARGB32).
        const double maxPixels = static_cast<double>(kMaxBitmapBytes / 4);
        const double projectedPixels = (pageWidthPt * effectiveScale) * (pageHeightPt * effectiveScale);
        if (projectedPixels > maxPixels) {
            effectiveScale *= std::sqrt(maxPixels / projectedPixels);
        }

        const int pixelWidth = static_cast<int>(
            std::clamp<std::int64_t>(
                std::llround(pageWidthPt * effectiveScale), 1, kMaxRenderDimension));
        const int pixelHeight = static_cast<int>(
            std::clamp<std::int64_t>(
                std::llround(pageHeightPt * effectiveScale), 1, kMaxRenderDimension));

        if (static_cast<std::int64_t>(pixelWidth) * pixelHeight * 4 > kMaxBitmapBytes) {
            emit m_owner->pageRenderFailed(
                pageIndex,
                QStringLiteral("Page %1 exceeds maximum render bitmap size.").arg(pageIndex + 1));
            return;
        }

        QImage image(pixelWidth, pixelHeight, QImage::Format_ARGB32_Premultiplied);
        if (image.isNull()) {
            emit m_owner->pageRenderFailed(
                pageIndex,
                QStringLiteral("Failed to allocate image buffer (%1x%2).")
                    .arg(pixelWidth)
                    .arg(pixelHeight));
            return;
        }
        image.fill(Qt::white);

        UniqueFpdfBitmap bitmap(FPDFBitmap_CreateEx(
            pixelWidth,
            pixelHeight,
            FPDFBitmap_BGRA,
            image.bits(),
            static_cast<int>(image.bytesPerLine())));
        if (!bitmap) {
            emit m_owner->pageRenderFailed(
                pageIndex,
                QStringLiteral("PDFium failed to create render bitmap."));
            return;
        }

        FPDF_RenderPageBitmap(
            bitmap.get(),
            page.get(),
            0,
            0,
            pixelWidth,
            pixelHeight,
            0,
            FPDF_ANNOT | FPDF_LCD_TEXT);

        image.setDevicePixelRatio(devicePixelRatio);
        emit m_owner->pageRendered(pageIndex, image, pageWidthPt, pageHeightPt, timer.elapsed());
    }

private:
    PdfWorker* m_owner = nullptr;
    bool m_initialized = false;
    // m_file and m_fileAccess must outlive m_document.
    std::unique_ptr<QFile> m_file;
    FPDF_FILEACCESS m_fileAccess{};
    UniqueFpdfDocument m_document;
};

PdfWorker::PdfWorker(QObject* parent)
    : QObject(parent)
    , m_impl(new WorkerImpl(this))
{
    m_thread.setObjectName(QStringLiteral("PdfWorkerThread"));
    m_impl->moveToThread(&m_thread);

    connect(&m_thread, &QThread::started, m_impl, &WorkerImpl::initialize, Qt::DirectConnection);
    connect(&m_thread, &QThread::finished, m_impl, &WorkerImpl::shutdown, Qt::DirectConnection);
    connect(&m_thread, &QThread::finished, m_impl, &QObject::deleteLater);

    m_thread.start();
}

PdfWorker::~PdfWorker()
{
    m_thread.quit();
    m_thread.wait();
}

void PdfWorker::openDocument(const QString& filePath)
{
    QMetaObject::invokeMethod(
        m_impl,
        [impl = m_impl, filePath]() { impl->openDocument(filePath); },
        Qt::QueuedConnection);
}

void PdfWorker::requestPageRender(int pageIndex, double scale, double devicePixelRatio)
{
    QMetaObject::invokeMethod(
        m_impl,
        [impl = m_impl, pageIndex, scale, devicePixelRatio]() {
            impl->renderPage(pageIndex, scale, devicePixelRatio);
        },
        Qt::QueuedConnection);
}
