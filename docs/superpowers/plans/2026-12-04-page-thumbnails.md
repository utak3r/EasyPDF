# EasyPDF Page Thumbnails Side Panel Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add lazy, on-demand PDF page thumbnail generation in `PdfWorker` and a single-column virtualized thumbnail list inside `NavigationPanel`'s **Pages** tab synchronized with `MainWindow`.

**Architecture:** `PdfWorker` gains a lower-priority FIFO thumbnail queue so main-viewport renders always preempt thumbnails while keeping all PDFium calls on the single worker thread. `MainWindow` owns a dedicated 32 MB `PageTileCache` for thumbnails (`kRenderMaxWidthPx = 200`) and a `documentGeneration` counter to reject stale renders. `NavigationPanel` hosts a `ThumbnailListView` (`QListView` + `ThumbnailModel` + `ThumbnailDelegate`) inside a `QStackedWidget` on the **Pages** tab, requesting only visible + buffered uncached thumbnails when visible.

**Tech Stack:** C++20, Qt 6.12 (`Core`, `Gui`, `Widgets`), CMake + Ninja + MSVC (`/W4`), PDFium.

---

## File Map

| File | Action | Responsibility |
|---|---|---|
| `src/render/PdfWorker.h/.cpp` | Modify | Add lower-priority FIFO thumbnail queue, `renderThumbnail()`, and `thumbnailRendered` signal with generation tag. |
| `src/ui/ThumbnailModel.h/.cpp` | Create | `QAbstractListModel` storing page sizes and querying `PageTileCache` for cached thumbnail images. |
| `src/ui/ThumbnailDelegate.h/.cpp` | Create | `QStyledItemDelegate` computing aspect-ratio-preserving item sizes and painting paper cards, selection highlight, and page numbers. |
| `src/ui/ThumbnailListView.h/.cpp` | Create | `QListView` subclass handling visible+buffer demand calculation, resize relayout, DPR change detection, and re-entrancy-safe `setCurrentPage()`. |
| `src/ui/NavigationPanel.h/.cpp` | Modify | Swap `Pages` tab to `QStackedWidget` (placeholder vs. `ThumbnailListView`) and emit `pageSelected` / `thumbnailDemandChanged`. |
| `src/ui/MainWindow.h/.cpp` | Modify | Own 32 MB `m_thumbnailCache`, track `m_documentGeneration`, wire thumbnail scheduling, rendering, and active-page sync. |
| `CMakeLists.txt` | Modify | Register `ThumbnailModel`, `ThumbnailDelegate`, and `ThumbnailListView` in the `EasyPDF` target. |

---

### Task 1: Add Dual-Priority Thumbnail Queue to `PdfWorker`

**Files:**
- Modify: `src/render/PdfWorker.h:20-38`
- Modify: `src/render/PdfWorker.cpp:1-415`

- [ ] **Step 1: Update `src/render/PdfWorker.h` with thumbnail methods and signal**

Add `setPendingThumbnails`, `clearPendingThumbnails`, and `thumbnailRendered` to `src/render/PdfWorker.h`:

```cpp
#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QSizeF>
#include <QString>
#include <QThread>
#include <QtGlobal>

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

    // Replaces any queued (not yet started) thumbnail requests with the given
    // page list in top-to-bottom FIFO order. Main page renders always run first.
    void setPendingThumbnails(
        const QList<int>& pageIndices,
        int maxWidthPx,
        double devicePixelRatio,
        quint64 generation);
    void clearPendingThumbnails();

signals:
    void documentOpened(const QString& filePath, const QList<QSizeF>& pageSizesPt, const QString& pdfVersion);
    void documentOpenFailed(const QString& errorMessage);
    void pageRendered(int pageIndex, double scale, double devicePixelRatio, const QImage& image, qint64 elapsedMs);
    void pageRenderFailed(int pageIndex, const QString& errorMessage);
    void thumbnailRendered(int pageIndex, double devicePixelRatio, const QImage& image, quint64 generation);

private:
    class WorkerImpl;

    QThread m_thread;
    WorkerImpl* m_impl = nullptr;
};
```

- [ ] **Step 2: Implement thumbnail queue and `renderThumbnail()` in `src/render/PdfWorker.cpp`**

1. Add `#include <deque>` to the includes.
2. Add `constexpr int kMaxThumbnailPixelDim = 1024;` and `struct ThumbnailRequest` in the anonymous namespace:

```cpp
constexpr int kMaxThumbnailPixelDim = 1024;

struct ThumbnailRequest {
    int pageIndex = 0;
    int maxWidthPx = 200;
    double devicePixelRatio = 1.0;
    quint64 generation = 0;
};
```

3. In `WorkerImpl`:
   - Add `std::deque<ThumbnailRequest> m_pendingThumbnails;` next to `m_pending`.
   - Update `shutdown()`, `closeDocument()`, and `openDocument()` to clear both `m_pending` and `m_pendingThumbnails` (via `clearAllPending()`).
   - Add `setPendingThumbnails(...)` and `clearPendingThumbnails()`:

```cpp
    void setPendingThumbnails(
        const QList<int>& pageIndices,
        int maxWidthPx,
        double devicePixelRatio,
        quint64 generation)
    {
        bool shouldSchedule = false;
        {
            std::scoped_lock lock(m_queueMutex);
            m_pendingThumbnails.clear();
            for (const int idx : pageIndices) {
                m_pendingThumbnails.push_back(
                    ThumbnailRequest{idx, maxWidthPx, devicePixelRatio, generation});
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

    void clearAllPending()
    {
        std::scoped_lock lock(m_queueMutex);
        m_pending.clear();
        m_pendingThumbnails.clear();
    }
```

   - Update `processNextRender()` so `m_pending` (main pages, LIFO) always preempts `m_pendingThumbnails` (FIFO):

```cpp
    void processNextRender()
    {
        std::optional<RenderRequest> pageReq;
        std::optional<ThumbnailRequest> thumbReq;
        {
            std::scoped_lock lock(m_queueMutex);
            if (!m_pending.empty()) {
                pageReq = m_pending.back();
                m_pending.pop_back();
            } else if (!m_pendingThumbnails.empty()) {
                thumbReq = m_pendingThumbnails.front();
                m_pendingThumbnails.pop_front();
            } else {
                m_drainScheduled = false;
                return;
            }
        }

        if (pageReq.has_value()) {
            renderPage(pageReq->pageIndex, pageReq->scale, pageReq->devicePixelRatio);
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
```

   - Add `renderThumbnail(...)`:

```cpp
    void renderThumbnail(
        int pageIndex,
        int maxWidthPx,
        double devicePixelRatio,
        quint64 generation)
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

        const double clampedDpr = std::max(1.0, devicePixelRatio);
        const double targetWidth = std::clamp(
            static_cast<double>(std::max(1, maxWidthPx)) * clampedDpr,
            1.0,
            static_cast<double>(kMaxThumbnailPixelDim));
        double scale = targetWidth / pageWidthPt;
        const double maxHeight = std::min(
            targetWidth * 2.0,
            static_cast<double>(kMaxThumbnailPixelDim));
        if (pageHeightPt * scale > maxHeight) {
            scale = maxHeight / pageHeightPt;
        }

        const int pixelWidth = static_cast<int>(
            std::clamp<std::int64_t>(std::llround(pageWidthPt * scale), 1, kMaxThumbnailPixelDim));
        const int pixelHeight = static_cast<int>(
            std::clamp<std::int64_t>(std::llround(pageHeightPt * scale), 1, kMaxThumbnailPixelDim));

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
```

4. In `PdfWorker` forwarding methods:
   - Call `m_impl->clearAllPending()` in `~PdfWorker()`, `openDocument()`, and `closeDocument()`.
   - Add `PdfWorker::setPendingThumbnails(...)` and `PdfWorker::clearPendingThumbnails()` forwarding to `m_impl`.

- [ ] **Step 3: Build to verify Task 1 compiles cleanly**

Run: `c:\Users\piotr\devel\CMake\bin\cmake.exe --build build --target EasyPDF`
Expected: Exits with code 0 and zero compiler warnings.

- [ ] **Step 4: Commit Task 1**

```powershell
git add src/render/PdfWorker.h src/render/PdfWorker.cpp
git commit -m "feat(render): add lower-priority FIFO thumbnail queue to PdfWorker"
```

---

### Task 2: Create `ThumbnailModel` and `ThumbnailDelegate`

**Files:**
- Create: `src/ui/ThumbnailModel.h`
- Create: `src/ui/ThumbnailModel.cpp`
- Create: `src/ui/ThumbnailDelegate.h`
- Create: `src/ui/ThumbnailDelegate.cpp`

- [ ] **Step 1: Create `src/ui/ThumbnailModel.h`**

```cpp
#pragma once

#include <QAbstractListModel>
#include <QImage>
#include <QList>
#include <QSizeF>

#include <optional>

class PageTileCache;

class ThumbnailModel final : public QAbstractListModel {
    Q_OBJECT

public:
    static constexpr int kRenderMaxWidthPx = 200;

    explicit ThumbnailModel(PageTileCache* cache, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

    void setDocumentPages(const QList<QSizeF>& pageSizesPt);
    void clear();

    void setDevicePixelRatio(double dpr);
    double devicePixelRatio() const noexcept { return m_devicePixelRatio; }

    int pageCount() const noexcept { return static_cast<int>(m_pageSizesPt.size()); }
    QSizeF pageSizePt(int pageIndex) const;
    std::optional<QImage> thumbnailForPage(int pageIndex) const;
    bool hasThumbnail(int pageIndex) const noexcept;
    void notifyThumbnailReady(int pageIndex);

private:
    PageTileCache* m_cache = nullptr;
    QList<QSizeF> m_pageSizesPt;
    double m_devicePixelRatio = 1.0;
};
```

- [ ] **Step 2: Create `src/ui/ThumbnailModel.cpp`**

```cpp
#include "ui/ThumbnailModel.h"

#include "render/PageTileCache.h"

#include <algorithm>
#include <cmath>

ThumbnailModel::ThumbnailModel(PageTileCache* cache, QObject* parent)
    : QAbstractListModel(parent)
    , m_cache(cache)
{
}

int ThumbnailModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(m_pageSizesPt.size());
}

QVariant ThumbnailModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_pageSizesPt.size()) {
        return {};
    }

    if (role == Qt::DisplayRole) {
        return QString::number(index.row() + 1);
    }

    return {};
}

void ThumbnailModel::setDocumentPages(const QList<QSizeF>& pageSizesPt)
{
    beginResetModel();
    m_pageSizesPt = pageSizesPt;
    endResetModel();
}

void ThumbnailModel::clear()
{
    if (m_pageSizesPt.isEmpty()) {
        return;
    }
    beginResetModel();
    m_pageSizesPt.clear();
    endResetModel();
}

void ThumbnailModel::setDevicePixelRatio(double dpr)
{
    const double clamped = std::max(1.0, dpr);
    if (std::abs(clamped - m_devicePixelRatio) < 1e-3) {
        return;
    }
    m_devicePixelRatio = clamped;
    if (!m_pageSizesPt.isEmpty()) {
        emit dataChanged(index(0, 0), index(static_cast<int>(m_pageSizesPt.size()) - 1, 0));
    }
}

QSizeF ThumbnailModel::pageSizePt(int pageIndex) const
{
    if (pageIndex < 0 || pageIndex >= m_pageSizesPt.size()) {
        return {};
    }
    return m_pageSizesPt[pageIndex];
}

std::optional<QImage> ThumbnailModel::thumbnailForPage(int pageIndex) const
{
    if (!m_cache || pageIndex < 0 || pageIndex >= m_pageSizesPt.size()) {
        return std::nullopt;
    }
    const PageCacheKey key = PageCacheKey::make(
        pageIndex,
        static_cast<double>(kRenderMaxWidthPx),
        m_devicePixelRatio);
    return m_cache->get(key);
}

bool ThumbnailModel::hasThumbnail(int pageIndex) const noexcept
{
    if (!m_cache || pageIndex < 0 || pageIndex >= m_pageSizesPt.size()) {
        return false;
    }
    const PageCacheKey key = PageCacheKey::make(
        pageIndex,
        static_cast<double>(kRenderMaxWidthPx),
        m_devicePixelRatio);
    return m_cache->contains(key);
}

void ThumbnailModel::notifyThumbnailReady(int pageIndex)
{
    if (pageIndex < 0 || pageIndex >= m_pageSizesPt.size()) {
        return;
    }
    const QModelIndex idx = index(pageIndex, 0);
    emit dataChanged(idx, idx);
}
```

- [ ] **Step 3: Create `src/ui/ThumbnailDelegate.h`**

```cpp
#pragma once

#include <QStyledItemDelegate>

class ThumbnailModel;

class ThumbnailDelegate final : public QStyledItemDelegate {
    Q_OBJECT

public:
    explicit ThumbnailDelegate(const ThumbnailModel* model, QObject* parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void paint(
        QPainter* painter,
        const QStyleOptionViewItem& option,
        const QModelIndex& index) const override;

private:
    QSize computeThumbnailSize(int availableWidth, const QSizeF& pageSizePt) const;

    const ThumbnailModel* m_model = nullptr;
};
```

- [ ] **Step 4: Create `src/ui/ThumbnailDelegate.cpp`**

```cpp
#include "ui/ThumbnailDelegate.h"

#include "ui/ThumbnailModel.h"

#include <QAbstractItemView>
#include <QPainter>
#include <QPen>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kHorizontalMargin = 16;
constexpr int kTopMargin = 10;
constexpr int kBottomMargin = 8;
constexpr int kLabelGap = 6;
constexpr int kMinThumbWidth = 80;
constexpr int kMinThumbHeight = 40;

} // namespace

ThumbnailDelegate::ThumbnailDelegate(const ThumbnailModel* model, QObject* parent)
    : QStyledItemDelegate(parent)
    , m_model(model)
{
}

QSize ThumbnailDelegate::computeThumbnailSize(int availableWidth, const QSizeF& pageSizePt) const
{
    const int maxW = std::clamp(
        availableWidth - 2 * kHorizontalMargin,
        kMinThumbWidth,
        ThumbnailModel::kRenderMaxWidthPx);

    if (pageSizePt.width() <= 0.0 || pageSizePt.height() <= 0.0) {
        return QSize(maxW, static_cast<int>(std::lround(maxW * (792.0 / 612.0))));
    }

    const double aspect = pageSizePt.height() / pageSizePt.width();
    int w = maxW;
    int h = static_cast<int>(std::lround(static_cast<double>(w) * aspect));

    const int maxH = maxW * 2;
    if (h > maxH) {
        h = maxH;
        w = std::max(kMinThumbWidth / 2, static_cast<int>(std::lround(static_cast<double>(h) / aspect)));
    }
    h = std::max(kMinThumbHeight, h);

    return QSize(w, h);
}

QSize ThumbnailDelegate::sizeHint(
    const QStyleOptionViewItem& option,
    const QModelIndex& index) const
{
    int availW = option.rect.width();
    if (const auto* view = qobject_cast<const QAbstractItemView*>(option.widget)) {
        if (view->viewport() && view->viewport()->width() > 0) {
            availW = view->viewport()->width();
        }
    }
    if (availW <= 0) {
        availW = ThumbnailModel::kRenderMaxWidthPx + 2 * kHorizontalMargin;
    }

    const QSizeF pagePt = m_model ? m_model->pageSizePt(index.row()) : QSizeF{};
    const QSize thumbSize = computeThumbnailSize(availW, pagePt);
    const int labelHeight = option.fontMetrics.height();
    const int totalHeight = kTopMargin + thumbSize.height() + kLabelGap + labelHeight + kBottomMargin;
    return QSize(availW, totalHeight);
}

void ThumbnailDelegate::paint(
    QPainter* painter,
    const QStyleOptionViewItem& option,
    const QModelIndex& index) const
{
    painter->save();

    const bool isSelected = (option.state & QStyle::State_Selected) != 0;
    const bool isHovered = (option.state & QStyle::State_MouseOver) != 0;

    if (isHovered && !isSelected) {
        QColor hoverBg = option.palette.color(QPalette::Highlight);
        hoverBg.setAlpha(24);
        painter->fillRect(option.rect, hoverBg);
    }

    const QSizeF pagePt = m_model ? m_model->pageSizePt(index.row()) : QSizeF{};
    const QSize thumbSize = computeThumbnailSize(option.rect.width(), pagePt);

    const int thumbX = option.rect.left() + (option.rect.width() - thumbSize.width()) / 2;
    const int thumbY = option.rect.top() + kTopMargin;
    const QRect thumbRect(thumbX, thumbY, thumbSize.width(), thumbSize.height());

    // Subtle drop shadow
    painter->fillRect(thumbRect.translated(1, 2), QColor(0, 0, 0, 28));

    // Paper background + cached thumbnail image
    if (m_model) {
        if (const auto img = m_model->thumbnailForPage(index.row()); img.has_value() && !img->isNull()) {
            painter->fillRect(thumbRect, Qt::white);
            painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
            painter->drawImage(thumbRect, *img);
        } else {
            painter->fillRect(thumbRect, QColor(246, 246, 246));
        }
    } else {
        painter->fillRect(thumbRect, QColor(246, 246, 246));
    }

    // Border or active highlight ring
    if (isSelected) {
        QPen accentPen(option.palette.color(QPalette::Highlight), 2.5);
        accentPen.setJoinStyle(Qt::MiterJoin);
        painter->setPen(accentPen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(thumbRect.adjusted(-1, -1, 1, 1));
    } else {
        painter->setPen(QPen(QColor(180, 180, 180), 1.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(thumbRect);
    }

    // Centered 1-based page number below the thumbnail
    const QRect labelRect(
        option.rect.left() + 4,
        thumbRect.bottom() + kLabelGap,
        option.rect.width() - 8,
        option.fontMetrics.height());

    QFont labelFont = option.font;
    if (isSelected) {
        labelFont.setBold(true);
    }
    painter->setFont(labelFont);
    painter->setPen(isSelected
        ? option.palette.color(QPalette::Highlight)
        : option.palette.color(QPalette::Text));
    painter->drawText(labelRect, Qt::AlignHCenter | Qt::AlignVCenter, index.data(Qt::DisplayRole).toString());

    painter->restore();
}
```

- [ ] **Step 5: Commit Task 2 (added to CMake in Task 4)**

We will register all three new UI classes in `CMakeLists.txt` in Task 4 right after creating `ThumbnailListView`, then build and verify.

---

### Task 3: Create `ThumbnailListView`

**Files:**
- Create: `src/ui/ThumbnailListView.h`
- Create: `src/ui/ThumbnailListView.cpp`

- [ ] **Step 1: Create `src/ui/ThumbnailListView.h`**

```cpp
#pragma once

#include <QList>
#include <QListView>
#include <QSizeF>

class PageTileCache;
class ThumbnailDelegate;
class ThumbnailModel;

class ThumbnailListView final : public QListView {
    Q_OBJECT

public:
    explicit ThumbnailListView(PageTileCache* cache, QWidget* parent = nullptr);

    void setDocumentPages(const QList<QSizeF>& pageSizesPt);
    void clear();
    void setCurrentPage(int pageIndex);
    void notifyThumbnailReady(int pageIndex);

    QList<int> neededVisiblePages() const;
    double currentDevicePixelRatio() const noexcept;

signals:
    void pageSelected(int pageIndex);
    void demandChanged();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void syncDevicePixelRatio();

    ThumbnailModel* m_model = nullptr;
    ThumbnailDelegate* m_delegate = nullptr;
    double m_lastDpr = 1.0;
    bool m_syncingCurrentPage = false;
};
```

- [ ] **Step 2: Create `src/ui/ThumbnailListView.cpp`**

```cpp
#include "ui/ThumbnailListView.h"

#include "ui/ThumbnailDelegate.h"
#include "ui/ThumbnailModel.h"

#include <QItemSelectionModel>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QScrollBar>
#include <QShowEvent>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kThumbnailBufferPages = 3;

} // namespace

ThumbnailListView::ThumbnailListView(PageTileCache* cache, QWidget* parent)
    : QListView(parent)
    , m_model(new ThumbnailModel(cache, this))
    , m_delegate(new ThumbnailDelegate(m_model, this))
{
    setModel(m_model);
    setItemDelegate(m_delegate);

    setViewMode(QListView::ListMode);
    setFlow(QListView::TopToBottom);
    setWrapping(false);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setUniformItemSizes(false);
    setMouseTracking(true);
    setFrameShape(QFrame::NoFrame);
    setSpacing(0);

    m_lastDpr = std::max(1.0, devicePixelRatioF());
    m_model->setDevicePixelRatio(m_lastDpr);

    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int) {
        emit demandChanged();
    });

    connect(selectionModel(), &QItemSelectionModel::currentChanged, this,
        [this](const QModelIndex& current, const QModelIndex&) {
            if (!m_syncingCurrentPage && current.isValid()) {
                emit pageSelected(current.row());
            }
        });

    connect(this, &QAbstractItemView::clicked, this, [this](const QModelIndex& index) {
        if (!m_syncingCurrentPage && index.isValid()) {
            emit pageSelected(index.row());
        }
    });
}

void ThumbnailListView::setDocumentPages(const QList<QSizeF>& pageSizesPt)
{
    m_syncingCurrentPage = true;
    m_model->setDocumentPages(pageSizesPt);
    clearSelection();
    verticalScrollBar()->setValue(0);
    m_syncingCurrentPage = false;

    syncDevicePixelRatio();
    emit demandChanged();
}

void ThumbnailListView::clear()
{
    m_syncingCurrentPage = true;
    clearSelection();
    m_model->clear();
    m_syncingCurrentPage = false;
}

void ThumbnailListView::setCurrentPage(int pageIndex)
{
    const int count = m_model->pageCount();
    if (count <= 0) {
        return;
    }

    const int clamped = std::clamp(pageIndex, 0, count - 1);
    const QModelIndex idx = m_model->index(clamped, 0);
    if (!idx.isValid()) {
        return;
    }

    m_syncingCurrentPage = true;
    selectionModel()->setCurrentIndex(
        idx,
        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    scrollTo(idx, QAbstractItemView::EnsureVisible);
    m_syncingCurrentPage = false;
}

void ThumbnailListView::notifyThumbnailReady(int pageIndex)
{
    m_model->notifyThumbnailReady(pageIndex);
}

QList<int> ThumbnailListView::neededVisiblePages() const
{
    const int count = m_model->pageCount();
    if (count <= 0 || !viewport() || viewport()->height() <= 0) {
        return {};
    }

    const QRect vpRect = viewport()->rect();

    // Binary search for the first row whose bottom >= vpRect.top().
    int lo = 0;
    int hi = count - 1;
    int firstVisible = count;
    while (lo <= hi) {
        const int mid = lo + (hi - lo) / 2;
        const QRect r = visualRect(m_model->index(mid, 0));
        if (r.isEmpty()) {
            // Layout not ready yet; fall back to first few pages.
            firstVisible = 0;
            break;
        }
        if (r.bottom() >= vpRect.top()) {
            firstVisible = mid;
            hi = mid - 1;
        } else {
            lo = mid + 1;
        }
    }

    if (firstVisible >= count) {
        firstVisible = count - 1;
    }

    int lastVisible = firstVisible;
    for (int row = firstVisible; row < count; ++row) {
        const QRect r = visualRect(m_model->index(row, 0));
        if (r.isEmpty()) {
            lastVisible = std::min(count - 1, firstVisible + 8);
            break;
        }
        lastVisible = row;
        if (r.top() > vpRect.bottom()) {
            break;
        }
    }

    const int rangeStart = std::max(0, firstVisible - kThumbnailBufferPages);
    const int rangeEnd = std::min(count - 1, lastVisible + kThumbnailBufferPages);

    QList<int> needed;
    needed.reserve(rangeEnd - rangeStart + 1);
    for (int row = rangeStart; row <= rangeEnd; ++row) {
        if (!m_model->hasThumbnail(row)) {
            needed.push_back(row);
        }
    }
    return needed;
}

double ThumbnailListView::currentDevicePixelRatio() const noexcept
{
    return m_lastDpr;
}

void ThumbnailListView::resizeEvent(QResizeEvent* event)
{
    QListView::resizeEvent(event);
    scheduleDelayedItemsLayout();
    emit demandChanged();
}

void ThumbnailListView::showEvent(QShowEvent* event)
{
    QListView::showEvent(event);
    syncDevicePixelRatio();
    emit demandChanged();
}

void ThumbnailListView::paintEvent(QPaintEvent* event)
{
    syncDevicePixelRatio();
    QListView::paintEvent(event);
}

void ThumbnailListView::syncDevicePixelRatio()
{
    const double dpr = std::max(1.0, devicePixelRatioF());
    if (std::abs(dpr - m_lastDpr) >= 1e-3) {
        m_lastDpr = dpr;
        m_model->setDevicePixelRatio(dpr);
        emit demandChanged();
    }
}
```

---

### Task 4: Wire `ThumbnailListView` into `NavigationPanel` & Register in `CMakeLists.txt`

**Files:**
- Modify: `src/ui/NavigationPanel.h`
- Modify: `src/ui/NavigationPanel.cpp`
- Modify: `CMakeLists.txt:37-56`

- [ ] **Step 1: Update `src/ui/NavigationPanel.h`**

```cpp
#pragma once

#include <QList>
#include <QSizeF>
#include <QWidget>

class PageTileCache;
class QHideEvent;
class QLabel;
class QShowEvent;
class QStackedWidget;
class QTabWidget;
class ThumbnailListView;

class NavigationPanel final : public QWidget {
    Q_OBJECT

public:
    explicit NavigationPanel(PageTileCache* thumbnailCache, QWidget* parent = nullptr);

    void setDocumentOpen(bool open);
    void setDocumentPages(const QList<QSizeF>& pageSizesPt);
    void setCurrentPage(int pageIndex);
    void notifyThumbnailReady(int pageIndex);

    QList<int> neededThumbnailPages() const;
    double thumbnailDevicePixelRatio() const noexcept;

signals:
    void closeRequested();
    void pageSelected(int pageIndex);
    void thumbnailDemandChanged();

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    QTabWidget* m_tabs = nullptr;
    QStackedWidget* m_pagesStack = nullptr;
    QLabel* m_pagesPlaceholder = nullptr;
    ThumbnailListView* m_thumbnailView = nullptr;
    QLabel* m_contentsPlaceholder = nullptr;
};
```

- [ ] **Step 2: Update `src/ui/NavigationPanel.cpp`**

```cpp
#include "ui/NavigationPanel.h"

#include "ui/SidePanel.h"
#include "ui/ThumbnailListView.h"

#include <QHideEvent>
#include <QLabel>
#include <QShowEvent>
#include <QStackedWidget>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {

constexpr int kPagesTabIndex = 0;

QLabel* createPlaceholderLabel(QWidget* parent)
{
    auto* label = new QLabel(parent);
    label->setAlignment(Qt::AlignCenter);
    label->setWordWrap(true);
    label->setEnabled(false);
    label->setMargin(12);
    return label;
}

} // namespace

NavigationPanel::NavigationPanel(PageTileCache* thumbnailCache, QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* panel = new SidePanel(tr("Navigation"), this);
    connect(panel, &SidePanel::closeRequested, this, &NavigationPanel::closeRequested);

    m_tabs = new QTabWidget(panel);
    m_tabs->setDocumentMode(true);

    m_pagesStack = new QStackedWidget(m_tabs);
    m_pagesPlaceholder = createPlaceholderLabel(m_pagesStack);
    m_thumbnailView = new ThumbnailListView(thumbnailCache, m_pagesStack);
    m_pagesStack->addWidget(m_pagesPlaceholder);
    m_pagesStack->addWidget(m_thumbnailView);

    m_contentsPlaceholder = createPlaceholderLabel(m_tabs);

    m_tabs->addTab(m_pagesStack, tr("Pages"));
    m_tabs->addTab(m_contentsPlaceholder, tr("Contents"));

    connect(m_thumbnailView, &ThumbnailListView::pageSelected, this, &NavigationPanel::pageSelected);
    connect(m_thumbnailView, &ThumbnailListView::demandChanged, this, &NavigationPanel::thumbnailDemandChanged);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int) {
        emit thumbnailDemandChanged();
    });

    panel->setContentWidget(m_tabs);
    layout->addWidget(panel);

    setDocumentOpen(false);
}

void NavigationPanel::setDocumentOpen(bool open)
{
    if (open) {
        m_contentsPlaceholder->setText(tr("No table of contents available."));
    } else {
        m_thumbnailView->clear();
        m_pagesPlaceholder->setText(tr("No document open."));
        m_pagesStack->setCurrentWidget(m_pagesPlaceholder);
        m_contentsPlaceholder->setText(tr("No document open."));
    }
}

void NavigationPanel::setDocumentPages(const QList<QSizeF>& pageSizesPt)
{
    m_thumbnailView->setDocumentPages(pageSizesPt);
    m_pagesStack->setCurrentWidget(m_thumbnailView);
    m_contentsPlaceholder->setText(tr("No table of contents available."));
    emit thumbnailDemandChanged();
}

void NavigationPanel::setCurrentPage(int pageIndex)
{
    m_thumbnailView->setCurrentPage(pageIndex);
}

void NavigationPanel::notifyThumbnailReady(int pageIndex)
{
    m_thumbnailView->notifyThumbnailReady(pageIndex);
}

QList<int> NavigationPanel::neededThumbnailPages() const
{
    if (!isVisible()
        || !m_tabs
        || m_tabs->currentIndex() != kPagesTabIndex
        || m_pagesStack->currentWidget() != m_thumbnailView) {
        return {};
    }
    return m_thumbnailView->neededVisiblePages();
}

double NavigationPanel::thumbnailDevicePixelRatio() const noexcept
{
    return m_thumbnailView ? m_thumbnailView->currentDevicePixelRatio() : 1.0;
}

void NavigationPanel::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    emit thumbnailDemandChanged();
}

void NavigationPanel::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    emit thumbnailDemandChanged();
}
```

- [ ] **Step 3: Register new thumbnail files in `CMakeLists.txt`**

Add to `add_executable(EasyPDF WIN32 ...)` in `CMakeLists.txt`:
```cmake
    src/ui/ThumbnailDelegate.h
    src/ui/ThumbnailDelegate.cpp
    src/ui/ThumbnailListView.h
    src/ui/ThumbnailListView.cpp
    src/ui/ThumbnailModel.h
    src/ui/ThumbnailModel.cpp
```

- [ ] **Step 4: Commit Tasks 2–4 (after Task 5 makes `MainWindow` compile cleanly, or keep Task 5 right after)**

---

### Task 5: Wire Thumbnails in `MainWindow`, Build, and Verify

**Files:**
- Modify: `src/ui/MainWindow.h`
- Modify: `src/ui/MainWindow.cpp`

- [ ] **Step 1: Update `src/ui/MainWindow.h`**

Add:
- Private slot: `void onThumbnailRendered(int pageIndex, double devicePixelRatio, const QImage& image, quint64 generation);`
- Private method: `void scheduleVisibleThumbnails();`
- Private members:
  - `std::unique_ptr<PageTileCache> m_thumbnailCache;` (declared alongside `m_cache`, before `m_worker`)
  - `quint64 m_documentGeneration = 0;`
  - `bool m_hasPendingThumbnails = false;`

- [ ] **Step 2: Update `src/ui/MainWindow.cpp`**

1. Include `"ui/ThumbnailModel.h"`.
2. Add `constexpr std::size_t kThumbnailCacheMaxBytes = 32ULL * 1024 * 1024;` in the anonymous namespace.
3. Construct `m_thumbnailCache(std::make_unique<PageTileCache>(kThumbnailCacheMaxBytes))` in `MainWindow::MainWindow`.
4. Connect `m_worker->thumbnailRendered` to `MainWindow::onThumbnailRendered`.
5. Pass `m_thumbnailCache.get()` to `new NavigationPanel(m_thumbnailCache.get(), m_splitter)` in `setupCentralWidgets()`, and connect:
   - `m_navigationPanel->pageSelected` → `MainWindow::goToPage`
   - `m_navigationPanel->thumbnailDemandChanged` → `MainWindow::scheduleVisibleThumbnails`
6. In `openPdf()`, `closeDocument()`, and `onDocumentOpenFailed()`:
   - Increment `++m_documentGeneration;`
   - Call `m_worker->clearPendingThumbnails();`
   - Set `m_hasPendingThumbnails = false;`
   - Call `m_thumbnailCache->clear();`
7. In `onDocumentOpened()`:
   - Replace `m_navigationPanel->setDocumentOpen(true);` with:
     ```cpp
     m_navigationPanel->setDocumentPages(pageSizesPt);
     m_navigationPanel->setCurrentPage(m_currentPage);
     ```
   - Call `scheduleVisibleThumbnails();` after `scheduleVisiblePages();`.
8. In `goToPage()` and `scheduleVisiblePages()` (whenever `m_currentPage` changes):
   - Call `m_navigationPanel->setCurrentPage(m_currentPage);`.
9. Implement `onThumbnailRendered(...)` and `scheduleVisibleThumbnails()`:

```cpp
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
```

- [ ] **Step 3: Build to verify zero warnings and clean link**

Run: `c:\Users\piotr\devel\CMake\bin\cmake.exe --build build --target EasyPDF`
Expected: Exits with code 0 and zero compiler warnings.

- [ ] **Step 4: Commit UI components & MainWindow integration**

```powershell
git add CMakeLists.txt src/ui/ThumbnailModel.h src/ui/ThumbnailModel.cpp src/ui/ThumbnailDelegate.h src/ui/ThumbnailDelegate.cpp src/ui/ThumbnailListView.h src/ui/ThumbnailListView.cpp src/ui/NavigationPanel.h src/ui/NavigationPanel.cpp src/ui/MainWindow.h src/ui/MainWindow.cpp
git commit -m "feat(ui): add lazy page thumbnails list in NavigationPanel"
```

- [ ] **Step 5: Manual Verification**

Launch `build\EasyPDF.exe test01.pdf` (and multi-page PDFs `test02.pdf`..`test06.pdf`) to verify:
1. Opening with Navigation panel hidden renders zero thumbnails until `F9` / `[Nav]` is clicked.
2. Opening Navigation panel lazily populates visible thumbnails from top to bottom with crisp aspect-ratio-preserving frames and page numbers.
3. Clicking or using Up/Down arrow keys in the thumbnail list jumps the main viewport; scrolling the main viewport updates the active thumbnail highlight and keeps it scrolled into view.
4. Dragging the splitter resizes thumbnails smoothly without re-render flicker.
5. Switching to `Contents` tab or closing the Navigation panel stops background thumbnail rendering; re-opening displays cached thumbnails immediately.
6. `Ctrl+W` (Close) and `Ctrl+O` (Open another PDF) cleanly reset thumbnails with no stale images.
