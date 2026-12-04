# EasyPDF GUI Layout Design

**Date:** 2026-12-04  
**Status:** Approved for implementation planning  
**Scope:** Main window layout shell, menu bar, two collapsible side panels (Navigation & Tools), enriched bottom status bar, and working file/view/zoom/navigation actions.

---

## 1. Goals & Design Principles

- **Reading-first canvas:** Keep vertical and horizontal chrome minimal so the open PDF document dominates the window.
- **Zero wasted space for viewing controls:** Reuse the bottom `QStatusBar` for high-frequency viewing controls (page navigation, zoom, fit modes, panel toggles) instead of adding a permanent top toolbar.
- **Fast show/hide side panels:** Provide two independent collapsible panels — **Navigation** (left) and **Tools** (right) — both hidden by default on startup, toggleable via single-click status bar buttons, menu actions, or keyboard shortcuts.
- **Preferences-ready:** Store panel visibility, panel widths, and default zoom mode in a dedicated `UiLayoutOptions` struct so a future settings subsystem (`QSettings`) can serialize/deserialize it directly without refactoring `MainWindow`.
- **Modular Qt6 Widgets architecture:** Keep `MainWindow` focused on coordination by isolating side panels and status bar controls into dedicated widgets under `src/ui/`.

---

## 2. Window Structure

```text
┌─────────────────────────────────────────────────────────────────────────┐
│ File   Edit   View   Tools   Help                                       │
├────────────────┬───────────────────────────────────────┬────────────────┤
│ Navigation   × │                                       │ Tools        × │
│ [Pages | TOC]  │                                       │                │
│                │                                       │  (Placeholder  │
│  (Placeholder) │             PageViewport              │   for future   │
│                │            (QScrollArea)              │   edit tools)  │
│                │                                       │                │
├────────────────┴───────────────────────────────────────┴────────────────┤
│ [Nav] [Tools] │ PDF 1.7        │ < [ 3 ] / 42 > │ − [100% ▾] + [↔] [⤢] │
└─────────────────────────────────────────────────────────────────────────┘
```

### Central Splitter
- `QSplitter` (horizontal) is the central widget of `MainWindow`, containing three children in order:
  1. `NavigationPanel` (left, hidden by default)
  2. `QScrollArea` wrapping `PageViewport` (center, stretch factor `1`)
  3. `ToolsPanel` (right, hidden by default)
- `setChildrenCollapsible(false)` is set on the splitter so panels are shown/hidden explicitly via toggle actions rather than accidentally collapsed to 0 px while dragging.
- `NavigationPanel` and `ToolsPanel` have sensible minimum widths (e.g., `160 px`) and initial widths loaded from `UiLayoutOptions` (`220 px` and `260 px` respectively).
- When a panel is hidden and later shown again, its last user-resized width is restored from `UiLayoutOptions`.

### `UiLayoutOptions`
Defined in `src/ui/UiLayoutOptions.h`:
```cpp
enum class ZoomMode {
    Custom,
    FitWidth,
    FitPage,
};

struct UiLayoutOptions {
    bool showNavigationPanel = false;
    bool showToolsPanel = false;
    int navigationPanelWidth = 220;
    int toolsPanelWidth = 260;
    ZoomMode defaultZoomMode = ZoomMode::Custom;
    double defaultZoomPercent = 100.0;
};
```
`MainWindow` accepts an optional `UiLayoutOptions` (default-constructed if omitted) and exposes `const UiLayoutOptions& layoutOptions() const` so future persistence can read/write it cleanly.

---

## 3. Menu Bar & Shortcuts

| Menu | Action | Shortcut | Initial State / Behavior |
|---|---|---|---|
| **File** | Open... | `Ctrl+O` | Enabled. Opens `QFileDialog::getOpenFileName` filtered to `PDF Files (*.pdf)`. |
| | Close | `Ctrl+W` | Enabled only when a document is open. Closes document, clears cache/pending renders, resets viewport & status bar. |
| | *(separator)* | | |
| | Save | `Ctrl+S` | Disabled placeholder (future QPDF save). |
| | Save As... | `Ctrl+Shift+S` | Disabled placeholder (future QPDF save). |
| | Export Pages... | — | Disabled placeholder (future QPDF extraction). |
| | *(separator)* | | |
| | Exit | `Alt+F4` | Enabled. Closes main window. |
| **Edit** | Undo | `Ctrl+Z` | Disabled placeholder. |
| | Redo | `Ctrl+Y` | Disabled placeholder. |
| | *(separator)* | | |
| | Copy | `Ctrl+C` | Disabled placeholder. |
| | Select All | `Ctrl+A` | Disabled placeholder. |
| **View** | Zoom In | `Ctrl++` / `Ctrl+=` | Enabled when document is open. Steps to next zoom preset or +25%. |
| | Zoom Out | `Ctrl+-` | Enabled when document is open. Steps to previous zoom preset or -25%. |
| | Actual Size (100%) | `Ctrl+0` | Enabled when document is open. Sets zoom to `100%` (`ZoomMode::Custom`). |
| | Fit Width | `Ctrl+1` | Checkable; enabled when document is open. |
| | Fit Page | `Ctrl+2` | Checkable; enabled when document is open. |
| | *(separator)* | | |
| | Previous Page | `Alt+Left` | Enabled when document is open and `currentPage > 0`. |
| | Next Page | `Alt+Right` | Enabled when document is open and `currentPage < pageCount - 1`. |
| | Go to Page... | `Ctrl+G` | Enabled when document is open. Focuses and selects the page number input in the status bar. |
| | *(separator)* | | |
| | Navigation Panel | `F9` | Checkable; toggles `NavigationPanel` visibility. |
| | Tools Panel | `Ctrl+B` | Checkable; toggles `ToolsPanel` visibility. |
| **Tools** | Show Tools Panel | — | Mirrors `View -> Tools Panel` action so users looking under Tools can open it immediately. |
| **Help** | About EasyPDF | — | Enabled. Displays `QMessageBox::about` with app name, version, and brief description. |

---

## 4. Collapsible Side Panels

### `SidePanel` (`src/ui/SidePanel.h/.cpp`)
A reusable `QWidget` providing:
- A slim top header bar (`~26 px`) with a bold title label on the left and a compact flat close button (`×`) on the right.
- Clicking `×` emits `closeRequested()` (connected by `MainWindow` to uncheck the panel toggle action so menu, status bar button, and panel visibility stay strictly in sync).
- `void setContentWidget(QWidget* widget)` to place panel-specific UI inside the body area.

### `NavigationPanel` (`src/ui/NavigationPanel.h/.cpp`)
- Composes a `SidePanel` titled `"Navigation"`.
- Contains a `QTabWidget` with two tabs:
  - **Pages:** Centered muted placeholder label (`"Page thumbnails will appear here."` / `"No document open."`).
  - **Contents:** Centered muted placeholder label (`"No table of contents available."` / `"No document open."`).
- Exposes `void setDocumentOpen(bool open)` to update placeholder text cleanly.

### `ToolsPanel` (`src/ui/ToolsPanel.h/.cpp`)
- Composes a `SidePanel` titled `"Tools"`.
- Contains a clean vertical placeholder layout noting upcoming editing and extraction tools (selection, text/image/SVG extraction, annotations, signatures) and `void setDocumentOpen(bool open)`.

---

## 5. Enriched Status Bar (`ViewerStatusBar`)

Implemented as a controller/widget set in `src/ui/ViewerStatusBar.h/.cpp` installed on `MainWindow::statusBar()`:

- **Left side (normal widgets):**
  - Checkable `QToolButton` for **Nav** (bound via `setDefaultAction` to the `Navigation Panel` `QAction` so text/tooltip/checked state stay synchronized).
  - Checkable `QToolButton` for **Tools** (bound via `setDefaultAction` to the `Tools Panel` `QAction`).
  - Subtle vertical separator (`QFrame::VLine`).
  - Status `QLabel` showing document metadata (`PDF 1.7 · 12 ms`) or transient messages (`Opening...`, errors, `Ready`).
- **Right side (permanent widgets):**
  - **Page Navigation group:**
    - `<` (`QToolButton`)
    - Editable `QLineEdit` (compact fixed width ~44 px, `QIntValidator`, right/center aligned) displaying 1-based current page; pressing `Return` emits `goToPageRequested(pageIndex)`.
    - `/ N` (`QLabel`)
    - `>` (`QToolButton`)
  - Subtle vertical separator (`QFrame::VLine`).
  - **Zoom group:**
    - `−` (`QToolButton`)
    - Editable `QComboBox` with presets: `25%`, `50%`, `75%`, `100%`, `125%`, `150%`, `200%`, `300%`, `400%`. Typing a custom number (with or without `%`) and pressing `Return` parses and clamps it to `[25%, 400%]`.
    - `+` (`QToolButton`)
    - **Fit Width** (`QToolButton`, checkable)
    - **Fit Page** (`QToolButton`, checkable)
- When no document is open, page navigation and zoom controls are disabled and display `— / —` and `100%`.

---

## 6. Zoom, Fit Modes & Page Navigation Behavior

### Scale & Coordinate Convention
- `100%` corresponds to `96.0 / 72.0` (`kBaseScale`, 1 CSS/logical pixel per 1/96 inch, matching current `kDefaultScale`).
- Effective `PageViewport` scale is `kBaseScale * (zoomPercent / 100.0)`.
- Allowed zoom range: `25%` to `400%`.
- Preset step list for Zoom In / Zoom Out: `{25, 33, 50, 67, 75, 90, 100, 125, 150, 200, 250, 300, 400}`.
  - Zoom In picks the next preset strictly greater than current `zoomPercent` (clamped at `400%`).
  - Zoom Out picks the next preset strictly less than current `zoomPercent` (clamped at `25%`).

### Fit Modes
- **Fit Width:** Computes `scale = (viewportWidth - 2 * kCanvasPadding) / currentPageWidthPt`, clamped to `[25%, 400%]`.
- **Fit Page:** Computes `scale = min((viewportWidth - 2 * kCanvasPadding) / currentPageWidthPt, (viewportHeight - 2 * kCanvasPadding) / currentPageHeightPt)`, clamped to `[25%, 400%]`.
- While `FitWidth` or `FitPage` is active, resizing `m_scrollArea->viewport()` (including toggling or dragging a side panel) recalculates the scale automatically.
- Any manual zoom action (Zoom In, Zoom Out, typing a `%`, `Ctrl+Wheel`, Actual Size) switches mode back to `ZoomMode::Custom`.

### Scroll Preservation on Zoom
- Before changing scale, record the normalized vertical/horizontal anchor position (the viewport center or mouse cursor position in document coordinates).
- After `m_viewport->setScale(newScale)`, restore scrollbars so the anchor point stays at the same screen position, then call `scheduleVisiblePages()`.

### `Ctrl + Mouse Wheel`
- Handled in `MainWindow::eventFilter` on `m_scrollArea->viewport()` for `QEvent::Wheel` when `Qt::ControlModifier` is held.
- Positive `angleDelta().y()` triggers Zoom In; negative triggers Zoom Out, anchored around the cursor position, and consumes the event so the page does not simultaneously scroll.

### `PageViewport` Extensions
Add minimal focused API to `src/ui/PageViewport.h/.cpp`:
- `void setScale(double scale)` — updates `m_scale`, rebuilds layout, resizes widget, and schedules repaint without clearing `m_pageSizesPt`.
- `QSizeF pageSizePt(int pageIndex) const` — returns page size in PDF points (or empty `QSizeF` if out of range).
- `qreal pageTop(int pageIndex) const` — returns the vertical Y coordinate of the page's top edge (or `0.0` if out of range).
- `static constexpr qreal canvasPadding() noexcept` — exposes `kCanvasPadding` so `MainWindow` fit-width/fit-page math stays exact.

---

## 7. File Layout & Responsibilities

| File | Responsibility |
|---|---|
| `src/ui/UiLayoutOptions.h` | `ZoomMode` enum and `UiLayoutOptions` struct. |
| `src/ui/SidePanel.h/.cpp` | Reusable collapsible side panel with slim header and close button. |
| `src/ui/NavigationPanel.h/.cpp` | Left panel with Pages / Contents placeholder tabs. |
| `src/ui/ToolsPanel.h/.cpp` | Right panel placeholder for future editing/extraction tools. |
| `src/ui/ViewerStatusBar.h/.cpp` | Enriched bottom status bar controls and signals. |
| `src/ui/PageViewport.h/.cpp` | Existing page canvas + `setScale`, `pageSizePt`, `pageTop`, `canvasPadding`. |
| `src/ui/MainWindow.h/.cpp` | Top-level orchestration: menu bar, splitter, panels, status bar, zoom/fit/navigation state, `PdfWorker` integration. |
| `CMakeLists.txt` | Register new UI `.h/.cpp` files in the `EasyPDF` target. |

---

## 8. Edge Cases & Error Handling

- **No document open:** All document-dependent actions (`Close`, zoom, fit, page nav) are disabled; viewport displays `"Open a PDF file (Ctrl+O) or pass a file path on the command line."`.
- **Closing document (`Ctrl+W`):** Clears pending worker renders, clears `PageTileCache`, resets `DocumentSession`, resets window title to `"EasyPDF"`, disables document actions, and resets status bar.
- **Document open failure:** Resets to closed UI state and displays the error message in both the viewport and status bar.
- **Invalid user input in status bar:**
  - Page box: non-numeric or out-of-range values revert to the current page number on `editingFinished` / `Return`; values above `pageCount` clamp to `pageCount`, values below `1` clamp to `1`.
  - Zoom combo: unparseable text reverts to the current zoom percentage.
- **Zero-width/tiny viewport during Fit calculation:** Guard against `viewportWidth <= 2 * kCanvasPadding` or zero page dimensions by falling back to minimum scale (`25%`).

---

## 9. Verification Criteria

1. Project compiles cleanly on Windows (MSVC, CMake, `/W4`) with no warnings.
2. Launching `EasyPDF.exe` without arguments shows the menu bar, clean empty viewport, both side panels hidden, and status bar with `[Nav]` and `[Tools]` toggles enabled and page/zoom controls disabled.
3. `File -> Open...` (`Ctrl+O`) opens a PDF; `File -> Close` (`Ctrl+W`) cleanly resets the viewer.
4. Clicking `[Nav]` / `[Tools]`, pressing `F9` / `Ctrl+B`, toggling in `View` menu, or clicking the panel `×` button all keep panel visibility, menu checkmarks, and status bar toggle states synchronized, and preserve panel widths across hide/show cycles.
5. Zoom In/Out, preset selection, custom typed `%`, `Actual Size`, `Fit Width`, `Fit Page`, and `Ctrl+Wheel` all re-render crisp pages and update the status bar; resizing the window or toggling a panel updates zoom automatically when in Fit Width or Fit Page mode.
6. Page `<`, `>`, typed page number, and `Ctrl+G` jump accurately to the requested page and update `currentPage` as the user scrolls.
