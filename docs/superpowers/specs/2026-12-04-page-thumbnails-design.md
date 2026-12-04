# EasyPDF Page Thumbnails Side Panel Design

**Date:** 2026-12-04  
**Status:** Draft for review  
**Scope:** Lazy, on-demand PDF page thumbnail generation in `PdfWorker` and single-column thumbnail navigation inside `NavigationPanel`'s **Pages** tab.

---

## 1. Goals & Design Principles

- **Zero startup & open overhead:** Generate thumbnails lazily on demand only for pages currently visible in the Navigation panel's **Pages** tab (plus a small scroll buffer), and only while the panel is visible and the **Pages** tab is active.
- **Main viewport always wins:** Main-page rendering strictly preempts thumbnail generation in `PdfWorker` so scrolling and zooming the document never stall behind thumbnails.
- **Scales to large PDFs:** Use Qt's virtualized Model/View architecture (`QListView` + `QAbstractListModel` + `QStyledItemDelegate`) with zero per-page widgets.
- **Smooth resizing without re-render churn:** Render thumbnails at a single canonical logical max width (`200 px × devicePixelRatio`) and downscale smoothly in `QPainter` when the panel is narrower, so dragging the splitter never invalidates cached thumbnails.
- **Focused scope:** Page viewing and navigation only (click/keyboard jump, active-page highlight, and auto-scroll sync). Context menus, multi-select, and drag-reorder are out of scope for this iteration.

---

## 2. Rendering & Caching Architecture

### 2.1 Dual-Priority `PdfWorker` (`src/render/PdfWorker.h/.cpp`)
PDFium is not thread-safe for concurrent rendering across threads on the same process/document, so thumbnail rendering runs on the existing `PdfWorker` background thread alongside main-page rendering.

**Public API additions on `PdfWorker`:**
- `void setPendingThumbnails(const QList<int>& pageIndices, int maxWidthPx, double devicePixelRatio, quint64 generation);`
  - Replaces any queued (not yet started) thumbnail requests with `pageIndices` in top-to-bottom FIFO order.
- `void clearPendingThumbnails();`
- Signal: `void thumbnailRendered(int pageIndex, double devicePixelRatio, const QImage& image, quint64 generation);`

**Priority scheduling inside `WorkerImpl::processNextRender()`:**
1. Check `m_pending` (main viewport pages, LIFO). If non-empty, pop and render one main page.
2. Only when `m_pending` is empty, check `m_pendingThumbnails` (FIFO via `std::deque<ThumbnailRequest>`). Pop from the front and render one thumbnail.
3. If either queue still has work, re-invoke `processNextRender()` via `Qt::QueuedConnection`.

**Lifecycle & cancellation:**
- `openDocument()`, `closeDocument()`, and `shutdown()` clear both `m_pending` and `m_pendingThumbnails`.
- `renderThumbnail(int pageIndex, int maxWidthPx, double devicePixelRatio)`:
  - Loads the page via `FPDF_LoadPage`.
  - Computes target pixel dimensions preserving aspect ratio:
    - `targetWidth = maxWidthPx * max(1.0, devicePixelRatio)`
    - `scale = targetWidth / pageWidthPt`
    - `pixelWidth = clamp(llround(pageWidthPt * scale), 1, kMaxThumbnailPixelDim)`
    - `pixelHeight = clamp(llround(pageHeightPt * scale), 1, pixelWidth * 2)` (re-clamping width proportionally if an extreme tall banner hits the height cap so aspect ratio is never distorted).
  - Renders with `FPDF_RenderPageBitmap(..., FPDF_ANNOT)` onto a white-filled `QImage::Format_ARGB32_Premultiplied` (omitting `FPDF_LCD_TEXT` to avoid subpixel color fringing when downscaled).
  - Sets `image.setDevicePixelRatio(devicePixelRatio)` and emits `thumbnailRendered(pageIndex, devicePixelRatio, image, generation)`.
  - Failed thumbnail loads silently return without spamming the status bar.

### 2.2 Separate Thumbnail Cache
- `MainWindow` owns a second `PageTileCache` instance (`m_thumbnailCache`) with a **32 MB** budget (`32ULL * 1024 * 1024`), independent of the 256 MB main-page `m_cache` so thumbnails and full-resolution pages never evict each other.
- Cache keys use `PageCacheKey::make(pageIndex, static_cast<double>(kThumbnailRenderMaxWidthPx), devicePixelRatio)` (`kThumbnailRenderMaxWidthPx = 200`), requiring no changes to `PageTileCache`.
- Stale-result protection: `MainWindow` maintains a `quint64 m_documentGeneration` incremented on every `openPdf()`, `closeDocument()`, and `onDocumentOpenFailed()`, passed into `setPendingThumbnails(...)`, and echoed back by `thumbnailRendered(...)`. Any in-flight thumbnail whose `generation != m_documentGeneration` is silently discarded.

---

## 3. UI Components

### 3.1 `ThumbnailModel` (`src/ui/ThumbnailModel.h/.cpp`)
Lightweight `QAbstractListModel`:
- Holds `QList<QSizeF> m_pageSizesPt`, non-owning `PageTileCache* m_cache`, `double m_devicePixelRatio = 1.0`, and `static constexpr int kRenderMaxWidthPx = 200`.
- `rowCount()` returns `m_pageSizesPt.size()`.
- `data(index, Qt::DisplayRole)` returns 1-based page number (`QString::number(row + 1)`).
- Custom roles (or direct typed getters used by `ThumbnailDelegate`):
  - `QSizeF pageSizePt(int pageIndex) const`
  - `std::optional<QImage> thumbnailForPage(int pageIndex) const` (looks up `PageCacheKey::make(pageIndex, kRenderMaxWidthPx, m_devicePixelRatio)` in `m_cache`)
  - `bool hasThumbnail(int pageIndex) const`
- Mutators:
  - `void setDocumentPages(const QList<QSizeF>& pageSizesPt)` (resets model)
  - `void clear()` (resets model to empty)
  - `void setDevicePixelRatio(double dpr)` (emits `dataChanged` across all rows if DPR changed)
  - `void notifyThumbnailReady(int pageIndex)` (emits `dataChanged` for that single row)

### 3.2 `ThumbnailDelegate` (`src/ui/ThumbnailDelegate.h/.cpp`)
`QStyledItemDelegate` responsible for sizing and painting each thumbnail item:
- Layout constants:
  - `kHorizontalMargin = 16`, `kTopMargin = 10`, `kBottomMargin = 8`, `kLabelGap = 6`
  - `kMinThumbWidth = 80`, `kMaxThumbWidth = 200`, `kMinThumbHeight = 40`
- `sizeHint(option, index)`:
  - Computes available width from the view's viewport width (falling back to `option.rect.width()`): `thumbW = clamp(availW - 2 * kHorizontalMargin, kMinThumbWidth, kMaxThumbWidth)`.
  - Computes `thumbH` from `pageSizePt(row)` preserving aspect ratio, clamped to `[kMinThumbHeight, thumbW * 2]`. If height is clamped on an extreme tall page, shrinks `thumbW` proportionally to preserve aspect ratio.
  - Total item height = `kTopMargin + thumbH + kLabelGap + fontMetrics.height() + kBottomMargin`.
- `paint(painter, option, index)`:
  - Draws a subtle hover tint when `State_MouseOver` is set.
  - Centers the page rect horizontally at the top margin.
  - Paints a white paper background; if `thumbnailForPage(row)` is present, draws it with `QPainter::SmoothPixmapTransform` inside the page rect; otherwise paints a light neutral placeholder surface.
  - Draws a 1 px subtle border around unselected thumbnails, or a 2 px accent border (`option.palette.highlight()`) around the selected/active thumbnail.
  - Paints the centered 1-based page number below the thumbnail (bold/accented when selected).

### 3.3 `ThumbnailListView` (`src/ui/ThumbnailListView.h/.cpp`)
Focused `QListView` subclass:
- Configured for single-column vertical scrolling:
  - `setViewMode(QListView::ListMode)`
  - `setFlow(QListView::TopToBottom)`
  - `setWrapping(false)`
  - `setSelectionMode(QAbstractItemView::SingleSelection)`
  - `setEditTriggers(QAbstractItemView::NoEditTriggers)`
  - `setVerticalScrollMode(QAbstractItemView::ScrollPerPixel)`
  - `setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff)`
  - `setUniformItemSizes(false)` (supports mixed portrait/landscape PDFs)
  - `setMouseTracking(true)` (for subtle hover feedback)
- **Demand tracking:**
  - `QList<int> neededVisiblePages() const`: computes the first and last visible rows intersecting `viewport()->rect()` (using `indexAt()` with fallback scanning if margins fall between items), expands by `±3` buffer pages, clamps to `[0, pageCount - 1]`, and returns only indices not yet cached in `m_cache` in top-to-bottom order.
  - Emits `demandChanged()` on vertical scrollbar `valueChanged`, `resizeEvent` (also calls `scheduleDelayedItemsLayout()` so item heights track panel width smoothly), `showEvent`, and `devicePixelRatioF()` changes (checked in `paintEvent` / `changeEvent`).
- **Selection & sync:**
  - User click or keyboard navigation (`selectionModel()->currentChanged` when not inside programmatic sync) emits `pageSelected(int pageIndex)`.
  - `void setCurrentPage(int pageIndex)`: sets a `m_syncingCurrentPage` guard, updates `selectionModel()->setCurrentIndex(...)` with `ClearAndSelect`, and calls `scrollTo(idx, QAbstractItemView::EnsureVisible)`.

### 3.4 `NavigationPanel` (`src/ui/NavigationPanel.h/.cpp`)
- Constructor accepts `PageTileCache* thumbnailCache, QWidget* parent = nullptr`.
- Replaces the `Pages` tab's single placeholder label with a `QStackedWidget`:
  - Index 0: `"No document open."` placeholder label.
  - Index 1: `ThumbnailListView`.
- Public API:
  - `void setDocumentOpen(bool open)` (updates `Contents` placeholder; when `false`, clears thumbnails and switches `Pages` stack to index 0).
  - `void setDocumentPages(const QList<QSizeF>& pageSizesPt)` (populates `ThumbnailListView` and switches `Pages` stack to index 1).
  - `void setCurrentPage(int pageIndex)`
  - `void notifyThumbnailReady(int pageIndex)`
  - `QList<int> neededThumbnailPages() const` (returns empty if `!isVisible()` or `Pages` tab is not active).
  - `double thumbnailDevicePixelRatio() const`
- Signals:
  - `void closeRequested()`
  - `void pageSelected(int pageIndex)`
  - `void thumbnailDemandChanged()` (emitted when `ThumbnailListView::demandChanged`, `QTabWidget::currentChanged`, or `NavigationPanel::showEvent` / `hideEvent` fires).

### 3.5 `MainWindow` Integration (`src/ui/MainWindow.h/.cpp`)
- Adds `std::unique_ptr<PageTileCache> m_thumbnailCache` (32 MB), `quint64 m_documentGeneration = 0`, and `bool m_hasPendingThumbnails = false`.
- Connects:
  - `m_worker->thumbnailRendered` → `MainWindow::onThumbnailRendered`
  - `m_navigationPanel->pageSelected` → `MainWindow::goToPage`
  - `m_navigationPanel->thumbnailDemandChanged` → `MainWindow::scheduleVisibleThumbnails`
- On `openPdf()`, `closeDocument()`, and `onDocumentOpenFailed()`:
  - Increments `m_documentGeneration`, calls `m_worker->clearPendingThumbnails()`, clears `m_thumbnailCache`, resets `m_hasPendingThumbnails = false`, and resets `m_navigationPanel->setDocumentOpen(false)`.
- On `onDocumentOpened()`:
  - Calls `m_navigationPanel->setDocumentPages(pageSizesPt)`, `m_navigationPanel->setCurrentPage(m_currentPage)`, and `scheduleVisibleThumbnails()`.
- Whenever `m_currentPage` changes (in `goToPage()` and `scheduleVisiblePages()`):
  - Calls `m_navigationPanel->setCurrentPage(m_currentPage)`.
- `scheduleVisibleThumbnails()`:
  - If `!m_session->isOpen()`: clears pending thumbnails if any and returns.
  - Fetches `const QList<int> needed = m_navigationPanel->neededThumbnailPages()`.
  - If `!needed.isEmpty()`, calls `m_worker->setPendingThumbnails(needed, ThumbnailModel::kRenderMaxWidthPx, m_navigationPanel->thumbnailDevicePixelRatio(), m_documentGeneration)` and sets `m_hasPendingThumbnails = true`.
  - Else if `m_hasPendingThumbnails`, calls `m_worker->clearPendingThumbnails()` and resets `m_hasPendingThumbnails = false`.
- `onThumbnailRendered(int pageIndex, double dpr, const QImage& image, quint64 generation)`:
  - Drops the result if `!m_session->isOpen() || generation != m_documentGeneration`.
  - Inserts into `m_thumbnailCache` with `PageCacheKey::make(pageIndex, ThumbnailModel::kRenderMaxWidthPx, dpr)`.
  - Calls `m_navigationPanel->notifyThumbnailReady(pageIndex)`.

---

## 4. File Layout

| File | Change |
|---|---|
| `src/render/PdfWorker.h/.cpp` | Add lower-priority FIFO thumbnail queue, `renderThumbnail()`, `thumbnailRendered` signal with generation tag. |
| `src/ui/ThumbnailModel.h/.cpp` | New `QAbstractListModel` wrapping page sizes and `PageTileCache` lookup. |
| `src/ui/ThumbnailDelegate.h/.cpp` | New `QStyledItemDelegate` for aspect-ratio-preserving thumbnail cards, selection highlight, and page number labels. |
| `src/ui/ThumbnailListView.h/.cpp` | New `QListView` subclass with visible+buffer demand calculation, resize relayout, DPR tracking, and re-entrancy-safe `setCurrentPage()`. |
| `src/ui/NavigationPanel.h/.cpp` | Host `ThumbnailListView` in a `QStackedWidget` inside the `Pages` tab; emit `pageSelected` and `thumbnailDemandChanged`. |
| `src/ui/MainWindow.h/.cpp` | Own `m_thumbnailCache`, track `m_documentGeneration`, wire thumbnail scheduling, rendering, and page synchronization. |
| `CMakeLists.txt` | Register new `ThumbnailModel`, `ThumbnailDelegate`, and `ThumbnailListView` source files in the `EasyPDF` target. |

---

## 5. Edge Cases & Error Handling

- **Navigation panel closed or `Contents` tab active:** `neededThumbnailPages()` returns empty, so `scheduleVisibleThumbnails()` clears any queued thumbnail work and PDFium does zero thumbnail rendering.
- **Fast scrolling in main viewport while Navigation panel is open:** Main-page renders always preempt thumbnail renders in `PdfWorker`, keeping main-view responsiveness snappy.
- **Mixed portrait/landscape or unusual aspect ratios:** Per-page `sizeHint()` respects actual PDF page aspect ratios and caps extreme height at `2 × width` (scaling width proportionally) so no single page breaks list scrolling.
- **Document close / rapid re-open race:** `m_documentGeneration` guarantees any in-flight thumbnail rendered for a prior document is discarded.
- **Empty / 1-page documents:** Works cleanly with 1-page PDFs (no scrollbars, single centered thumbnail highlighted as active).
- **HiDPI / DPI change:** Detecting a `devicePixelRatioF()` change updates `ThumbnailModel`'s DPR and emits `demandChanged()` so visible thumbnails re-render sharply at the new DPR.

---

## 6. Verification Criteria

1. Project builds cleanly with CMake + MSVC (`/W4`, zero warnings).
2. Opening a multi-page PDF with the Navigation panel hidden performs zero thumbnail renders until the panel is opened (`F9` or `[Nav]`).
3. Opening the Navigation panel lazily renders visible thumbnails (plus buffer) from top to bottom, showing placeholders briefly and crisp aspect-ratio-preserving thumbnails once ready.
4. Clicking a thumbnail or moving selection with arrow keys jumps the main viewport to that page; scrolling the main viewport updates the highlighted thumbnail and scrolls it into view automatically.
5. Switching to the `Contents` tab or hiding the Navigation panel stops queued thumbnail rendering; re-showing immediately uses cached thumbnails without re-rendering.
6. Dragging the splitter to resize the Navigation panel smoothly scales thumbnails without invalidating the cache or triggering re-renders.
7. Closing the document (`Ctrl+W`) or opening another PDF cleanly resets the thumbnail panel, clears the thumbnail cache, and never displays stale thumbnails from the previous document.
