// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "render/PdfWorker.h"

#include <QElapsedTimer>
#include <QFile>
#include <QMetaObject>
#include <QTransform>

#include <fpdf_doc.h>
#include <fpdf_edit.h>
#include <fpdf_text.h>
#include <fpdfview.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

constexpr int kMaxRenderDimension = 8192;
constexpr int kMaxThumbnailPixelDim = 1024;
constexpr std::int64_t kMaxBitmapBytes = 256LL * 1024 * 1024; // 256 MB (ARGB32)
constexpr double kFallbackPageWidthPt = 612.0;
constexpr double kFallbackPageHeightPt = 792.0;
constexpr int kMaxTocDepth = 64;
constexpr int kMaxTocItems = 10000;
constexpr int kMaxFormDepth = 32;
constexpr int kMaxPageImageObjects = 10000;

struct RenderRequest {
    int pageIndex = 0;
    double scale = 1.0;
    double devicePixelRatio = 1.0;
    quint64 generation = 0;
};

struct ThumbnailRequest {
    int pageIndex = 0;
    int maxWidthPx = 200;
    double devicePixelRatio = 1.0;
    quint64 generation = 0;
};

struct FpdfDocDeleter {
    void operator()(FPDF_DOCUMENT doc) const noexcept { FPDF_CloseDocument(doc); }
};
struct FpdfPageDeleter {
    void operator()(FPDF_PAGE page) const noexcept { FPDF_ClosePage(page); }
};
struct FpdfBitmapDeleter {
    void operator()(FPDF_BITMAP bmp) const noexcept { FPDFBitmap_Destroy(bmp); }
};
struct FpdfTextPageDeleter {
    void operator()(FPDF_TEXTPAGE textPage) const noexcept { FPDFText_ClosePage(textPage); }
};

using UniqueFpdfDocument = std::unique_ptr<std::remove_pointer_t<FPDF_DOCUMENT>, FpdfDocDeleter>;
using UniqueFpdfPage = std::unique_ptr<std::remove_pointer_t<FPDF_PAGE>, FpdfPageDeleter>;
using UniqueFpdfBitmap = std::unique_ptr<std::remove_pointer_t<FPDF_BITMAP>, FpdfBitmapDeleter>;
using UniqueFpdfTextPage = std::unique_ptr<std::remove_pointer_t<FPDF_TEXTPAGE>, FpdfTextPageDeleter>;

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

QString readBookmarkTitle(FPDF_BOOKMARK bookmark)
{
    const unsigned long byteLen = FPDFBookmark_GetTitle(bookmark, nullptr, 0);
    if (byteLen <= sizeof(char16_t)) {
        return {};
    }

    const std::size_t charCount = (byteLen + sizeof(char16_t) - 1) / sizeof(char16_t);
    std::vector<char16_t> buffer(charCount, u'\0');
    FPDFBookmark_GetTitle(bookmark, buffer.data(), static_cast<unsigned long>(buffer.size() * sizeof(char16_t)));
    buffer.back() = u'\0';
    return QString::fromUtf16(buffer.data()).trimmed();
}

int readBookmarkPageIndex(FPDF_DOCUMENT doc, FPDF_BOOKMARK bookmark, int pageCount)
{
    FPDF_DEST dest = FPDFBookmark_GetDest(doc, bookmark);
    if (!dest) {
        FPDF_ACTION action = FPDFBookmark_GetAction(bookmark);
        if (action && FPDFAction_GetType(action) == PDFACTION_GOTO) {
            dest = FPDFAction_GetDest(doc, action);
        }
    }
    if (!dest) {
        return -1;
    }

    const int pageIndex = FPDFDest_GetDestPageIndex(doc, dest);
    return (pageIndex >= 0 && pageIndex < pageCount) ? pageIndex : -1;
}

QList<TocItem> extractBookmarksRecursive(
    FPDF_DOCUMENT doc,
    FPDF_BOOKMARK parent,
    int pageCount,
    int depth,
    int& totalItems,
    std::unordered_set<FPDF_BOOKMARK>& visited)
{
    QList<TocItem> items;
    if (depth >= kMaxTocDepth || totalItems >= kMaxTocItems) {
        return items;
    }

    for (FPDF_BOOKMARK current = FPDFBookmark_GetFirstChild(doc, parent);
         current != nullptr && totalItems < kMaxTocItems;
         current = FPDFBookmark_GetNextSibling(doc, current)) {
        if (!visited.insert(current).second) {
            break;
        }
        ++totalItems;

        TocItem item;
        item.title = readBookmarkTitle(current);
        item.pageIndex = readBookmarkPageIndex(doc, current, pageCount);
        item.expanded = FPDFBookmark_GetCount(current) > 0;
        item.children = extractBookmarksRecursive(doc, current, pageCount, depth + 1, totalItems, visited);
        items.push_back(std::move(item));
    }

    return items;
}

QList<TocItem> extractTableOfContents(FPDF_DOCUMENT doc, int pageCount)
{
    int totalItems = 0;
    std::unordered_set<FPDF_BOOKMARK> visited;
    return extractBookmarksRecursive(doc, nullptr, pageCount, 0, totalItems, visited);
}

std::optional<QPointF> pdfPointToPagePt(
    FPDF_PAGE page,
    int scaledWidth,
    int scaledHeight,
    double coordScale,
    const QPointF& pdfPt)
{
    int devX = 0;
    int devY = 0;
    if (!FPDF_PageToDevice(page, 0, 0, scaledWidth, scaledHeight, 0, pdfPt.x(), pdfPt.y(), &devX, &devY)) {
        return std::nullopt;
    }
    return QPointF(static_cast<qreal>(devX) / coordScale, static_cast<qreal>(devY) / coordScale);
}

void collectPageImagesRecursive(
    FPDF_PAGE page,
    FPDF_PAGEOBJECT obj,
    int scaledWidth,
    int scaledHeight,
    double coordScale,
    const QTransform& parentTransform,
    int depth,
    int& visitedObjects,
    QList<int>& currentPath,
    QList<PageImageRegion>& outRegions)
{
    if (!obj || depth >= kMaxFormDepth || visitedObjects >= kMaxPageImageObjects) {
        return;
    }
    ++visitedObjects;

    const int type = FPDFPageObj_GetType(obj);
    if (type == FPDF_PAGEOBJ_IMAGE) {
        std::array<QPointF, 4> pdfCorners;
        FS_MATRIX m{};
        if (FPDFPageObj_GetMatrix(obj, &m)) {
            const QTransform total = QTransform(m.a, m.b, m.c, m.d, m.e, m.f) * parentTransform;
            pdfCorners = {
                total.map(QPointF(0.0, 0.0)),
                total.map(QPointF(1.0, 0.0)),
                total.map(QPointF(1.0, 1.0)),
                total.map(QPointF(0.0, 1.0)),
            };
        } else {
            float left = 0.0f;
            float bottom = 0.0f;
            float right = 0.0f;
            float top = 0.0f;
            if (!FPDFPageObj_GetBounds(obj, &left, &bottom, &right, &top)) {
                return;
            }
            pdfCorners = {
                parentTransform.map(QPointF(left, bottom)),
                parentTransform.map(QPointF(right, bottom)),
                parentTransform.map(QPointF(right, top)),
                parentTransform.map(QPointF(left, top)),
            };
        }

        QPolygonF quadPt;
        quadPt.reserve(4);
        for (const QPointF& corner : pdfCorners) {
            const auto pt = pdfPointToPagePt(page, scaledWidth, scaledHeight, coordScale, corner);
            if (!pt.has_value()) {
                return;
            }
            quadPt.append(*pt);
        }

        const QRectF boundsPt = quadPt.boundingRect();
        if (boundsPt.width() > 0.0 && boundsPt.height() > 0.0) {
            outRegions.append(PageImageRegion{currentPath, std::move(quadPt), boundsPt});
        }
        return;
    }

    if (type == FPDF_PAGEOBJ_FORM) {
        FS_MATRIX m{};
        const QTransform formTransform = FPDFPageObj_GetMatrix(obj, &m)
            ? (QTransform(m.a, m.b, m.c, m.d, m.e, m.f) * parentTransform)
            : parentTransform;

        const int childCount = FPDFFormObj_CountObjects(obj);
        for (int i = 0; i < childCount && visitedObjects < kMaxPageImageObjects; ++i) {
            FPDF_PAGEOBJECT child = FPDFFormObj_GetObject(obj, static_cast<unsigned long>(i));
            if (!child) {
                continue;
            }
            currentPath.append(i);
            collectPageImagesRecursive(
                page,
                child,
                scaledWidth,
                scaledHeight,
                coordScale,
                formTransform,
                depth + 1,
                visitedObjects,
                currentPath,
                outRegions);
            currentPath.removeLast();
        }
    }
}

QList<PageImageRegion> extractPageImages(FPDF_PAGE page)
{
    QList<PageImageRegion> regions;
    const double pageWidthPt = FPDF_GetPageWidthF(page);
    const double pageHeightPt = FPDF_GetPageHeightF(page);
    if (!std::isfinite(pageWidthPt) || !std::isfinite(pageHeightPt)
        || pageWidthPt <= 0.0 || pageHeightPt <= 0.0) {
        return regions;
    }

    const double maxDimPt = std::max(pageWidthPt, pageHeightPt);
    const double coordScale = std::min(16.0, 1000000.0 / maxDimPt);
    const int scaledWidth = std::max(1, static_cast<int>(std::llround(pageWidthPt * coordScale)));
    const int scaledHeight = std::max(1, static_cast<int>(std::llround(pageHeightPt * coordScale)));

    const int count = FPDFPage_CountObjects(page);
    int visitedObjects = 0;
    QList<int> path;
    path.reserve(4);
    const QTransform identity;
    for (int i = 0; i < count && visitedObjects < kMaxPageImageObjects; ++i) {
        FPDF_PAGEOBJECT obj = FPDFPage_GetObject(page, i);
        if (!obj) {
            continue;
        }
        path.append(i);
        collectPageImagesRecursive(
            page,
            obj,
            scaledWidth,
            scaledHeight,
            coordScale,
            identity,
            0,
            visitedObjects,
            path,
            regions);
        path.removeLast();
    }
    return regions;
}

QImage fpdfBitmapToQImage(FPDF_BITMAP bmp)
{
    if (!bmp) {
        return {};
    }
    const int width = FPDFBitmap_GetWidth(bmp);
    const int height = FPDFBitmap_GetHeight(bmp);
    const int stride = FPDFBitmap_GetStride(bmp);
    const int format = FPDFBitmap_GetFormat(bmp);
    const auto* buf = static_cast<const uchar*>(FPDFBitmap_GetBuffer(bmp));
    if (width <= 0 || height <= 0 || stride <= 0 || !buf) {
        return {};
    }

    QImage::Format qFmt = QImage::Format_Invalid;
    switch (format) {
    case FPDFBitmap_BGRA:
        qFmt = QImage::Format_ARGB32;
        break;
    case FPDFBitmap_BGRx:
        qFmt = QImage::Format_RGB32;
        break;
    case FPDFBitmap_BGR:
        qFmt = QImage::Format_BGR888;
        break;
    case FPDFBitmap_Gray:
        qFmt = QImage::Format_Grayscale8;
        break;
    default:
        return {};
    }

    return QImage(buf, width, height, stride, qFmt).copy();
}

QByteArray tryExtractRawJpeg(FPDF_PAGE page, FPDF_PAGEOBJECT imgObj)
{
    if (FPDFPageObj_HasTransparency(imgObj)) {
        return {};
    }
    if (FPDFImageObj_GetImageFilterCount(imgObj) != 1) {
        return {};
    }

    const unsigned long filterLen = FPDFImageObj_GetImageFilter(imgObj, 0, nullptr, 0);
    if (filterLen == 0) {
        return {};
    }
    std::string filterName(filterLen, '\0');
    FPDFImageObj_GetImageFilter(imgObj, 0, filterName.data(), filterLen);
    while (!filterName.empty() && filterName.back() == '\0') {
        filterName.pop_back();
    }
    if (filterName != "DCTDecode") {
        return {};
    }

    FPDF_IMAGEOBJ_METADATA meta{};
    if (!FPDFImageObj_GetImageMetadata(imgObj, page, &meta)) {
        return {};
    }
    if (meta.colorspace != FPDF_COLORSPACE_DEVICERGB
        && meta.colorspace != FPDF_COLORSPACE_DEVICEGRAY) {
        return {};
    }

    const unsigned long rawLen = FPDFImageObj_GetImageDataRaw(imgObj, nullptr, 0);
    if (rawLen < 2 || rawLen > static_cast<unsigned long>(kMaxBitmapBytes)) {
        return {};
    }

    QByteArray raw(static_cast<qsizetype>(rawLen), Qt::Uninitialized);
    const unsigned long written = FPDFImageObj_GetImageDataRaw(imgObj, raw.data(), rawLen);
    if (written != rawLen) {
        return {};
    }

    // Verify JPEG SOI marker (0xFF 0xD8).
    if (static_cast<unsigned char>(raw[0]) != 0xFF || static_cast<unsigned char>(raw[1]) != 0xD8) {
        return {};
    }
    return raw;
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
        clearAllPending();
        m_document.reset();
        m_file.reset();
        if (m_initialized) {
            FPDF_DestroyLibrary();
            m_initialized = false;
        }
    }

    void setPendingRenders(const QList<int>& pageIndices, double scale, double devicePixelRatio, quint64 generation)
    {
        bool shouldSchedule = false;
        {
            std::scoped_lock lock(m_queueMutex);
            m_pending.clear();
            m_pending.reserve(static_cast<std::size_t>(pageIndices.size()));
            for (const int idx : pageIndices) {
                m_pending.push_back(RenderRequest{idx, scale, devicePixelRatio, generation});
            }
            if (!m_pending.empty() && !m_drainScheduled) {
                m_drainScheduled = true;
                shouldSchedule = true;
            }
        }

        if (shouldSchedule) {
            QMetaObject::invokeMethod(
                this,
                [this]() { processNextRender(); },
                Qt::QueuedConnection);
        }
    }

    void clearPendingRenders()
    {
        std::scoped_lock lock(m_queueMutex);
        m_pending.clear();
    }

    void setPendingThumbnails(const QList<int>& pageIndices, int maxWidthPx, double devicePixelRatio, quint64 generation)
    {
        bool shouldSchedule = false;
        {
            std::scoped_lock lock(m_queueMutex);
            m_pendingThumbnails.clear();
            for (const int idx : pageIndices) {
                m_pendingThumbnails.push_back(ThumbnailRequest{idx, maxWidthPx, devicePixelRatio, generation});
            }
            if (!m_pendingThumbnails.empty() && !m_drainScheduled) {
                m_drainScheduled = true;
                shouldSchedule = true;
            }
        }

        if (shouldSchedule) {
            QMetaObject::invokeMethod(
                this,
                [this]() { processNextRender(); },
                Qt::QueuedConnection);
        }
    }

    void clearPendingThumbnails()
    {
        std::scoped_lock lock(m_queueMutex);
        m_pendingThumbnails.clear();
    }

    void extractPageText(int pageIndex, quint64 generation)
    {
        PageText result;
        result.pageIndex = pageIndex;
        if (!m_document) {
            return;
        }

        UniqueFpdfPage page(FPDF_LoadPage(m_document.get(), pageIndex));
        if (!page) {
            emit m_owner->pageTextReady(pageIndex, result, generation);
            return;
        }

        UniqueFpdfTextPage textPage(FPDFText_LoadPage(page.get()));
        if (!textPage) {
            emit m_owner->pageTextReady(pageIndex, result, generation);
            return;
        }

        const double pageWidthPt = FPDF_GetPageWidthF(page.get());
        const double pageHeightPt = FPDF_GetPageHeightF(page.get());
        if (!std::isfinite(pageWidthPt) || !std::isfinite(pageHeightPt)
            || pageWidthPt <= 0.0 || pageHeightPt <= 0.0) {
            emit m_owner->pageTextReady(pageIndex, result, generation);
            return;
        }

        const int charCount = FPDFText_CountChars(textPage.get());
        if (charCount <= 0) {
            emit m_owner->pageTextReady(pageIndex, result, generation);
            return;
        }

        const double maxDimPt = std::max(pageWidthPt, pageHeightPt);
        const double coordScale = std::min(16.0, 1000000.0 / maxDimPt);
        const int scaledWidth = std::max(1, static_cast<int>(std::llround(pageWidthPt * coordScale)));
        const int scaledHeight = std::max(1, static_cast<int>(std::llround(pageHeightPt * coordScale)));

        result.text.reserve(charCount);
        result.charRectsPt.reserve(charCount);

        for (int i = 0; i < charCount; ++i) {
            const unsigned int unicode = FPDFText_GetUnicode(textPage.get(), i);
            if (unicode == 0 || unicode == '\r') {
                continue;
            }

            QRectF charRectPt;
            if (unicode != '\n') {
                double left = 0.0;
                double right = 0.0;
                double bottom = 0.0;
                double top = 0.0;
                bool hasBox = false;
                FS_RECTF loose{};
                if (FPDFText_GetLooseCharBox(textPage.get(), i, &loose)) {
                    left = loose.left;
                    right = loose.right;
                    bottom = loose.bottom;
                    top = loose.top;
                    hasBox = true;
                } else if (FPDFText_GetCharBox(textPage.get(), i, &left, &right, &bottom, &top)) {
                    hasBox = true;
                }

                if (hasBox) {
                    int devX1 = 0;
                    int devY1 = 0;
                    int devX2 = 0;
                    int devY2 = 0;
                    if (FPDF_PageToDevice(page.get(), 0, 0, scaledWidth, scaledHeight, 0, left, top, &devX1, &devY1)
                        && FPDF_PageToDevice(page.get(), 0, 0, scaledWidth, scaledHeight, 0, right, bottom, &devX2, &devY2)) {
                        const qreal x1 = static_cast<qreal>(std::min(devX1, devX2)) / coordScale;
                        const qreal y1 = static_cast<qreal>(std::min(devY1, devY2)) / coordScale;
                        const qreal x2 = static_cast<qreal>(std::max(devX1, devX2)) / coordScale;
                        const qreal y2 = static_cast<qreal>(std::max(devY1, devY2)) / coordScale;
                        if (x2 > x1 || y2 > y1) {
                            charRectPt = QRectF(QPointF(x1, y1), QPointF(x2, y2));
                        }
                    }
                }
            }

            if (unicode <= 0xFFFF) {
                result.text.append(QChar(static_cast<char16_t>(unicode)));
                result.charRectsPt.append(charRectPt);
            } else {
                const char32_t cp = static_cast<char32_t>(unicode);
                const QString utf16 = QString::fromUcs4(&cp, 1);
                result.text.append(utf16);
                for (qsizetype j = 0; j < utf16.size(); ++j) {
                    result.charRectsPt.append(charRectPt);
                }
            }
        }

        emit m_owner->pageTextReady(pageIndex, result, generation);
    }

    void extractImage(int pageIndex, const QList<int>& objectPath, quint64 generation)
    {
        if (!m_document) {
            emit m_owner->imageExtractFailed(pageIndex, QStringLiteral("No PDF document is open."), generation);
            return;
        }
        if (objectPath.isEmpty()) {
            emit m_owner->imageExtractFailed(pageIndex, QStringLiteral("Invalid image object reference."), generation);
            return;
        }

        UniqueFpdfPage page(FPDF_LoadPage(m_document.get(), pageIndex));
        if (!page) {
            emit m_owner->imageExtractFailed(
                pageIndex,
                QStringLiteral("Failed to load page %1.").arg(pageIndex + 1),
                generation);
            return;
        }

        const int topIdx = objectPath[0];
        if (topIdx < 0 || topIdx >= FPDFPage_CountObjects(page.get())) {
            emit m_owner->imageExtractFailed(pageIndex, QStringLiteral("Image object not found on page."), generation);
            return;
        }

        FPDF_PAGEOBJECT obj = FPDFPage_GetObject(page.get(), topIdx);
        for (qsizetype d = 1; d < objectPath.size(); ++d) {
            if (!obj || FPDFPageObj_GetType(obj) != FPDF_PAGEOBJ_FORM) {
                emit m_owner->imageExtractFailed(pageIndex, QStringLiteral("Image parent form object not found."), generation);
                return;
            }
            const int childIdx = objectPath[d];
            if (childIdx < 0 || childIdx >= FPDFFormObj_CountObjects(obj)) {
                emit m_owner->imageExtractFailed(pageIndex, QStringLiteral("Nested image object not found."), generation);
                return;
            }
            obj = FPDFFormObj_GetObject(obj, static_cast<unsigned long>(childIdx));
        }

        if (!obj || FPDFPageObj_GetType(obj) != FPDF_PAGEOBJ_IMAGE) {
            emit m_owner->imageExtractFailed(pageIndex, QStringLiteral("Target object is not an image."), generation);
            return;
        }

        ExtractedImage result;
        result.rawJpegData = tryExtractRawJpeg(page.get(), obj);

        if (result.rawJpegData.isEmpty()) {
            // Set the object's matrix on this ephemeral page handle to its native
            // unrotated pixel dimensions (capped to kMaxBitmapBytes) so
            // FPDFImageObj_GetRenderedBitmap outputs native pixels with /SMask alpha
            // and ICC/CMYK color conversion instead of page-point size.
            unsigned int nativeW = 0;
            unsigned int nativeH = 0;
            if (FPDFImageObj_GetImagePixelSize(obj, &nativeW, &nativeH)
                && nativeW > 0 && nativeH > 0) {
                double targetW = static_cast<double>(nativeW);
                double targetH = static_cast<double>(nativeH);
                const double maxPixels = static_cast<double>(kMaxBitmapBytes / 4);
                const double projectedPixels = targetW * targetH;
                if (projectedPixels > maxPixels) {
                    const double factor = std::sqrt(maxPixels / projectedPixels);
                    targetW = std::max(1.0, std::floor(targetW * factor));
                    targetH = std::max(1.0, std::floor(targetH * factor));
                }
                const FS_MATRIX nativeMatrix{
                    static_cast<float>(targetW), 0.0f,
                    0.0f, static_cast<float>(targetH),
                    0.0f, 0.0f};
                FPDFPageObj_SetMatrix(obj, &nativeMatrix);
            }

            UniqueFpdfBitmap bmp(FPDFImageObj_GetRenderedBitmap(m_document.get(), page.get(), obj));
            result.image = fpdfBitmapToQImage(bmp.get());
        }

        if (result.image.isNull() && result.rawJpegData.isEmpty()) {
            emit m_owner->imageExtractFailed(pageIndex, QStringLiteral("Failed to decode image from PDF."), generation);
            return;
        }

        emit m_owner->imageExtracted(pageIndex, result, generation);
    }

    void clearAllPending()
    {
        std::scoped_lock lock(m_queueMutex);
        m_pending.clear();
        m_pendingThumbnails.clear();
    }

    void closeDocument()
    {
        clearAllPending();
        m_imageLayoutSentPages.clear();
        m_document.reset();
        m_file.reset();
    }

    void openDocument(const QString& filePath, quint64 generation)
    {
        clearAllPending();
        m_imageLayoutSentPages.clear();
        m_document.reset();
        m_file.reset();

        auto file = std::make_unique<QFile>(filePath);
        if (!file->open(QIODevice::ReadOnly)) {
            emit m_owner->documentOpenFailed(
                QStringLiteral("Failed to open file: %1").arg(filePath),
                generation);
            return;
        }

        const qint64 fileSize = file->size();
        if (fileSize <= 0) {
            emit m_owner->documentOpenFailed(
                QStringLiteral("File is empty: %1").arg(filePath),
                generation);
            return;
        }
        if (fileSize > static_cast<qint64>(std::numeric_limits<unsigned long>::max())) {
            emit m_owner->documentOpenFailed(
                QStringLiteral("File exceeds 4 GB PDFium stream limit: %1").arg(filePath),
                generation);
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
                    .arg(pdfiumErrorMessage(FPDF_GetLastError())),
                generation);
            return;
        }

        const int pageCount = FPDF_GetPageCount(m_document.get());
        if (pageCount <= 0) {
            m_document.reset();
            m_file.reset();
            emit m_owner->documentOpenFailed(
                QStringLiteral("PDF document contains no pages."),
                generation);
            return;
        }

        QList<QSizeF> pageSizesPt;
        pageSizesPt.reserve(pageCount);
        for (int i = 0; i < pageCount; ++i) {
            FS_SIZEF size{};
            if (FPDF_GetPageSizeByIndexF(m_document.get(), i, &size)
                && std::isfinite(size.width) && std::isfinite(size.height)
                && size.width > 0.0f && size.height > 0.0f) {
                pageSizesPt.emplace_back(static_cast<double>(size.width), static_cast<double>(size.height));
            } else {
                pageSizesPt.emplace_back(kFallbackPageWidthPt, kFallbackPageHeightPt);
            }
        }

        QString pdfVersion = QStringLiteral("unknown");
        int rawVersion = 0;
        if (FPDF_GetFileVersion(m_document.get(), &rawVersion) && rawVersion > 0) {
            pdfVersion = QStringLiteral("%1.%2").arg(rawVersion / 10).arg(rawVersion % 10);
        }

        const QList<TocItem> toc = extractTableOfContents(m_document.get(), pageCount);

        emit m_owner->documentOpened(filePath, pageSizesPt, pdfVersion, toc, generation);
    }

private:
    void processNextRender()
    {
        std::optional<RenderRequest> pageReq;
        std::optional<ThumbnailRequest> thumbReq;
        {
            std::scoped_lock lock(m_queueMutex);
            if (!m_pending.empty()) {
                // LIFO: pop the most urgent/recent main-page request from the back.
                pageReq = m_pending.back();
                m_pending.pop_back();
            } else if (!m_pendingThumbnails.empty()) {
                // FIFO: pop thumbnails top-to-bottom only when no main-page renders are queued.
                thumbReq = m_pendingThumbnails.front();
                m_pendingThumbnails.pop_front();
            } else {
                m_drainScheduled = false;
                return;
            }
        }

        if (pageReq.has_value()) {
            renderPage(pageReq->pageIndex, pageReq->scale, pageReq->devicePixelRatio, pageReq->generation);
        } else if (thumbReq.has_value()) {
            renderThumbnail(
                thumbReq->pageIndex,
                thumbReq->maxWidthPx,
                thumbReq->devicePixelRatio,
                thumbReq->generation);
        }

        bool hasMore = false;
        {
            std::scoped_lock lock(m_queueMutex);
            hasMore = !m_pending.empty() || !m_pendingThumbnails.empty();
            if (!hasMore) {
                m_drainScheduled = false;
            }
        }

        if (hasMore) {
            QMetaObject::invokeMethod(
                this,
                [this]() { processNextRender(); },
                Qt::QueuedConnection);
        }
    }

    void renderPage(int pageIndex, double scale, double devicePixelRatio, quint64 generation)
    {
        if (!m_document) {
            emit m_owner->pageRenderFailed(pageIndex, QStringLiteral("No PDF document is open."), generation);
            return;
        }

        QElapsedTimer timer;
        timer.start();

        UniqueFpdfPage page(FPDF_LoadPage(m_document.get(), pageIndex));
        if (!page) {
            emit m_owner->pageRenderFailed(
                pageIndex,
                QStringLiteral("Failed to load page %1.").arg(pageIndex + 1),
                generation);
            return;
        }

        const double pageWidthPt = FPDF_GetPageWidthF(page.get());
        const double pageHeightPt = FPDF_GetPageHeightF(page.get());
        if (!std::isfinite(pageWidthPt) || !std::isfinite(pageHeightPt)
            || pageWidthPt <= 0.0 || pageHeightPt <= 0.0) {
            emit m_owner->pageRenderFailed(
                pageIndex,
                QStringLiteral("Page %1 has invalid dimensions.").arg(pageIndex + 1),
                generation);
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
                QStringLiteral("Page %1 exceeds maximum render bitmap size.").arg(pageIndex + 1),
                generation);
            return;
        }

        QImage image(pixelWidth, pixelHeight, QImage::Format_ARGB32_Premultiplied);
        if (image.isNull()) {
            emit m_owner->pageRenderFailed(
                pageIndex,
                QStringLiteral("Failed to allocate image buffer (%1x%2).")
                    .arg(pixelWidth)
                    .arg(pixelHeight),
                generation);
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
                QStringLiteral("PDFium failed to create render bitmap."),
                generation);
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
        emit m_owner->pageRendered(pageIndex, scale, devicePixelRatio, image, timer.elapsed(), generation);

        if (m_imageLayoutSentPages.insert(pageIndex).second) {
            const QList<PageImageRegion> images = extractPageImages(page.get());
            emit m_owner->pageImagesReady(pageIndex, images, generation);
        }
    }

    void renderThumbnail(int pageIndex, int maxWidthPx, double devicePixelRatio, quint64 generation)
    {
        if (!m_document) {
            return;
        }

        UniqueFpdfPage page(FPDF_LoadPage(m_document.get(), pageIndex));
        if (!page) {
            return;
        }

        const double pageWidthPt = FPDF_GetPageWidthF(page.get());
        const double pageHeightPt = FPDF_GetPageHeightF(page.get());
        if (!std::isfinite(pageWidthPt) || !std::isfinite(pageHeightPt)
            || pageWidthPt <= 0.0 || pageHeightPt <= 0.0) {
            return;
        }

        const double clampedDpr = std::isfinite(devicePixelRatio) ? std::max(1.0, devicePixelRatio) : 1.0;
        const double targetWidth = std::clamp(
            static_cast<double>(std::max(1, maxWidthPx)) * clampedDpr,
            1.0,
            static_cast<double>(kMaxThumbnailPixelDim));
        double scale = targetWidth / pageWidthPt;

        const double maxHeight = std::min(targetWidth * 2.0, static_cast<double>(kMaxThumbnailPixelDim));
        if (pageHeightPt * scale > maxHeight) {
            scale = maxHeight / pageHeightPt;
        }

        const int pixelWidth = static_cast<int>(
            std::clamp<std::int64_t>(
                std::llround(pageWidthPt * scale), 1, kMaxThumbnailPixelDim));
        const int pixelHeight = static_cast<int>(
            std::clamp<std::int64_t>(
                std::llround(pageHeightPt * scale), 1, kMaxThumbnailPixelDim));

        QImage image(pixelWidth, pixelHeight, QImage::Format_ARGB32_Premultiplied);
        if (image.isNull()) {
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
            FPDF_ANNOT);

        image.setDevicePixelRatio(clampedDpr);
        emit m_owner->thumbnailRendered(pageIndex, clampedDpr, image, generation);
    }

    PdfWorker* m_owner = nullptr;
    bool m_initialized = false;

    std::mutex m_queueMutex;
    std::vector<RenderRequest> m_pending;
    std::deque<ThumbnailRequest> m_pendingThumbnails;
    bool m_drainScheduled = false;

    // m_file and m_fileAccess must outlive m_document.
    std::unique_ptr<QFile> m_file;
    FPDF_FILEACCESS m_fileAccess{};
    UniqueFpdfDocument m_document;
    std::unordered_set<int> m_imageLayoutSentPages;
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
    m_impl->clearAllPending();
    m_thread.quit();
    m_thread.wait();
}

void PdfWorker::openDocument(const QString& filePath, quint64 generation)
{
    m_impl->clearAllPending();
    QMetaObject::invokeMethod(
        m_impl,
        [impl = m_impl, filePath, generation]() { impl->openDocument(filePath, generation); },
        Qt::QueuedConnection);
}

void PdfWorker::closeDocument()
{
    m_impl->clearAllPending();
    QMetaObject::invokeMethod(
        m_impl,
        [impl = m_impl]() { impl->closeDocument(); },
        Qt::QueuedConnection);
}

void PdfWorker::setPendingRenders(const QList<int>& pageIndices, double scale, double devicePixelRatio, quint64 generation)
{
    m_impl->setPendingRenders(pageIndices, scale, devicePixelRatio, generation);
}

void PdfWorker::clearPendingRenders()
{
    m_impl->clearPendingRenders();
}

void PdfWorker::setPendingThumbnails(const QList<int>& pageIndices, int maxWidthPx, double devicePixelRatio, quint64 generation)
{
    m_impl->setPendingThumbnails(pageIndices, maxWidthPx, devicePixelRatio, generation);
}

void PdfWorker::clearPendingThumbnails()
{
    m_impl->clearPendingThumbnails();
}

void PdfWorker::requestPageText(int pageIndex, quint64 generation)
{
    QMetaObject::invokeMethod(
        m_impl,
        [impl = m_impl, pageIndex, generation]() { impl->extractPageText(pageIndex, generation); },
        Qt::QueuedConnection);
}

void PdfWorker::extractImage(int pageIndex, const QList<int>& objectPath, quint64 generation)
{
    QMetaObject::invokeMethod(
        m_impl,
        [impl = m_impl, pageIndex, objectPath, generation]() {
            impl->extractImage(pageIndex, objectPath, generation);
        },
        Qt::QueuedConnection);
}
