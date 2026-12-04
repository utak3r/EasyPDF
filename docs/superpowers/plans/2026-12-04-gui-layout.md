# EasyPDF GUI Layout Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build EasyPDF's reading-first GUI layout shell with a Menu Bar, two collapsible side panels (Navigation & Tools, hidden by default, preferences-ready), an enriched bottom Status Bar, and working File/View/Zoom/Page Navigation actions.

**Architecture:** `MainWindow` hosts a horizontal `QSplitter` containing `[NavigationPanel | QScrollArea(PageViewport) | ToolsPanel]`, a standard `QMenuBar`, and a `ViewerStatusBar` installed on `statusBar()`. Layout state lives in `UiLayoutOptions` for future `QSettings` persistence. `PageViewport` gains minimal scale/geometry helpers while `PdfWorker` gains `closeDocument()` to cleanly release file handles on Windows.

**Tech Stack:** C++20, Qt 6.12 (`Core`, `Gui`, `Widgets`), CMake + Ninja + MSVC (`/W4`), PDFium, QPDF.

---

## File Map

| File | Action | Responsibility |
|---|---|---|
| `src/ui/UiLayoutOptions.h` | Create | `ZoomMode` enum and `UiLayoutOptions` struct for panel visibility, widths, and default zoom. |
| `src/render/PdfWorker.h/.cpp` | Modify | Add `closeDocument()` to release `FPDF_DOCUMENT` and `QFile` handles cleanly on `File -> Close`. |
| `src/ui/PageViewport.h/.cpp` | Modify | Add `setScale(double)`, `pageSizePt(int)`, `pageTop(int)`, `canvasPadding()`. |
| `src/ui/SidePanel.h/.cpp` | Create | Reusable collapsible side panel widget with slim header (title + `×` close button) and content container. |
| `src/ui/NavigationPanel.h/.cpp` | Create | Left side panel with `Pages` / `Contents` placeholder tabs. |
| `src/ui/ToolsPanel.h/.cpp` | Create | Right side panel placeholder for upcoming editing & extraction tools. |
| `src/ui/ViewerStatusBar.h/.cpp` | Create | Enriched bottom status bar controls (panel toggles, status text, page nav, zoom controls, fit buttons). |
| `src/ui/MainWindow.h/.cpp` | Modify | Orchestrate menu bar, splitter, side panels, status bar, zoom/fit/scroll preservation, `Ctrl+Wheel`, and document lifecycle. |
| `CMakeLists.txt` | Modify | Add new `src/ui/*` files to the `EasyPDF` target. |

---

### Task 1: Add `UiLayoutOptions` and `PdfWorker::closeDocument()`

**Files:**
- Create: `src/ui/UiLayoutOptions.h`
- Modify: `src/render/PdfWorker.h:20-26`
- Modify: `src/render/PdfWorker.cpp:141-155,382-399`

- [ ] **Step 1: Create `src/ui/UiLayoutOptions.h`**

```cpp
#pragma once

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

- [ ] **Step 2: Declare `closeDocument()` in `src/render/PdfWorker.h`**

Add `void closeDocument();` directly after `void openDocument(const QString& filePath);`:

```cpp
    void openDocument(const QString& filePath);
    void closeDocument();
```

- [ ] **Step 3: Implement `closeDocument()` in `src/render/PdfWorker.cpp`**

In `PdfWorker::WorkerImpl`, right after `clearPendingRenders()`:

```cpp
    void closeDocument()
    {
        clearPendingRenders();
        m_document.reset();
        m_file.reset();
    }
```

And in `PdfWorker`, right after `PdfWorker::openDocument`:

```cpp
void PdfWorker::closeDocument()
{
    m_impl->clearPendingRenders();
    QMetaObject::invokeMethod(
        m_impl,
        [impl = m_impl]() { impl->closeDocument(); },
        Qt::QueuedConnection);
}
```

- [ ] **Step 4: Build to verify clean compilation**

Run: `c:\Users\piotr\devel\CMake\bin\cmake.exe --build build --target EasyPDF`
Expected: Exits with code 0 and zero compiler warnings.

- [ ] **Step 5: Commit**

```powershell
git add src/ui/UiLayoutOptions.h src/render/PdfWorker.h src/render/PdfWorker.cpp
git commit -m "feat: add UiLayoutOptions and PdfWorker::closeDocument"
```

---

### Task 2: Extend `PageViewport` for Zoom, Fit Calculations & Page Jumping

**Files:**
- Modify: `src/ui/PageViewport.h:18-30`
- Modify: `src/ui/PageViewport.cpp:12-52`

- [ ] **Step 1: Add method declarations to `src/ui/PageViewport.h`**

Add to the `public:` section of `PageViewport`:

```cpp
    void setDocumentPages(const QList<QSizeF>& pageSizesPt, double scale);
    void setScale(double scale);
    void setMessage(const QString& text);
    void updatePage(int pageIndex);

    double scale() const noexcept { return m_scale; }
    int pageCount() const noexcept { return static_cast<int>(m_pageSizesPt.size()); }
    QSizeF pageSizePt(int pageIndex) const noexcept;
    qreal pageTop(int pageIndex) const noexcept;

    static constexpr qreal canvasPadding() noexcept { return 16.0; }
```

- [ ] **Step 2: Implement the helpers in `src/ui/PageViewport.cpp`**

Update the anonymous namespace constant to use `PageViewport::canvasPadding()` (or keep `kCanvasPadding = PageViewport::canvasPadding()`) and add `setScale`, `pageSizePt`, and `pageTop`:

```cpp
namespace {
constexpr qreal kPageGap = 14.0;
constexpr qreal kCanvasPadding = PageViewport::canvasPadding();
} // namespace
```

Add implementations right after `setDocumentPages`:

```cpp
void PageViewport::setScale(double scale)
{
    const double clamped = std::max(0.05, scale);
    if (std::abs(clamped - m_scale) < 1e-6) {
        return;
    }
    m_scale = clamped;
    if (m_pageSizesPt.isEmpty()) {
        return;
    }
    rebuildLayout();
    updateGeometry();
    resize(m_contentSize);
    update();
}

QSizeF PageViewport::pageSizePt(int pageIndex) const noexcept
{
    if (pageIndex < 0 || pageIndex >= m_pageSizesPt.size()) {
        return {};
    }
    return m_pageSizesPt[pageIndex];
}

qreal PageViewport::pageTop(int pageIndex) const noexcept
{
    if (pageIndex < 0 || pageIndex >= m_layouts.size()) {
        return 0.0;
    }
    return m_layouts[pageIndex].top;
}
```

- [ ] **Step 3: Build to verify clean compilation**

Run: `c:\Users\piotr\devel\CMake\bin\cmake.exe --build build --target EasyPDF`
Expected: Exits with code 0 and zero compiler warnings.

- [ ] **Step 4: Commit**

```powershell
git add src/ui/PageViewport.h src/ui/PageViewport.cpp
git commit -m "feat(ui): add scale and page geometry helpers to PageViewport"
```

---

### Task 3: Create Reusable `SidePanel`, `NavigationPanel`, and `ToolsPanel`

**Files:**
- Create: `src/ui/SidePanel.h`
- Create: `src/ui/SidePanel.cpp`
- Create: `src/ui/NavigationPanel.h`
- Create: `src/ui/NavigationPanel.cpp`
- Create: `src/ui/ToolsPanel.h`
- Create: `src/ui/ToolsPanel.cpp`
- Modify: `CMakeLists.txt:37-47`

- [ ] **Step 1: Create `src/ui/SidePanel.h`**

```cpp
#pragma once

#include <QString>
#include <QWidget>

class QVBoxLayout;

class SidePanel final : public QWidget {
    Q_OBJECT

public:
    explicit SidePanel(const QString& title, QWidget* parent = nullptr);

    void setContentWidget(QWidget* widget);

signals:
    void closeRequested();

private:
    QVBoxLayout* m_rootLayout = nullptr;
    QWidget* m_contentWidget = nullptr;
};
```

- [ ] **Step 2: Create `src/ui/SidePanel.cpp`**

```cpp
#include "ui/SidePanel.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

SidePanel::SidePanel(const QString& title, QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(160);

    m_rootLayout = new QVBoxLayout(this);
    m_rootLayout->setContentsMargins(0, 0, 0, 0);
    m_rootLayout->setSpacing(0);

    auto* header = new QWidget(this);
    header->setFixedHeight(28);

    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(8, 2, 4, 2);
    headerLayout->setSpacing(4);

    auto* titleLabel = new QLabel(title, header);
    QFont titleFont = titleLabel->font();
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);

    auto* closeButton = new QToolButton(header);
    closeButton->setText(QStringLiteral("\u00D7"));
    closeButton->setToolTip(QStringLiteral("Hide %1").arg(title));
    closeButton->setAutoRaise(true);
    closeButton->setFixedSize(22, 22);
    connect(closeButton, &QToolButton::clicked, this, &SidePanel::closeRequested);

    headerLayout->addWidget(titleLabel, 1);
    headerLayout->addWidget(closeButton, 0);

    auto* divider = new QFrame(this);
    divider->setFrameShape(QFrame::HLine);
    divider->setFrameShadow(QFrame::Sunken);

    m_rootLayout->addWidget(header);
    m_rootLayout->addWidget(divider);
}

void SidePanel::setContentWidget(QWidget* widget)
{
    if (m_contentWidget) {
        m_rootLayout->removeWidget(m_contentWidget);
        m_contentWidget->deleteLater();
        m_contentWidget = nullptr;
    }
    if (widget) {
        m_contentWidget = widget;
        m_contentWidget->setParent(this);
        m_rootLayout->addWidget(m_contentWidget, 1);
    }
}
```

- [ ] **Step 3: Create `src/ui/NavigationPanel.h`**

```cpp
#pragma once

#include <QWidget>

class QLabel;
class SidePanel;

class NavigationPanel final : public QWidget {
    Q_OBJECT

public:
    explicit NavigationPanel(QWidget* parent = nullptr);

    void setDocumentOpen(bool open);

signals:
    void closeRequested();

private:
    SidePanel* m_panel = nullptr;
    QLabel* m_pagesPlaceholder = nullptr;
    QLabel* m_contentsPlaceholder = nullptr;
};
```

- [ ] **Step 4: Create `src/ui/NavigationPanel.cpp`**

```cpp
#include "ui/NavigationPanel.h"

#include "ui/SidePanel.h"

#include <QLabel>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {
QLabel* makePlaceholderLabel(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setAlignment(Qt::AlignCenter);
    label->setWordWrap(true);
    label->setMargin(12);
    label->setEnabled(false);
    return label;
}
} // namespace

NavigationPanel::NavigationPanel(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_panel = new SidePanel(QStringLiteral("Navigation"), this);
    connect(m_panel, &SidePanel::closeRequested, this, &NavigationPanel::closeRequested);

    auto* tabs = new QTabWidget(m_panel);
    tabs->setDocumentMode(true);

    m_pagesPlaceholder = makePlaceholderLabel(QStringLiteral("No document open."), tabs);
    m_contentsPlaceholder = makePlaceholderLabel(QStringLiteral("No document open."), tabs);

    tabs->addTab(m_pagesPlaceholder, QStringLiteral("Pages"));
    tabs->addTab(m_contentsPlaceholder, QStringLiteral("Contents"));

    m_panel->setContentWidget(tabs);
    layout->addWidget(m_panel);
}

void NavigationPanel::setDocumentOpen(bool open)
{
    if (open) {
        m_pagesPlaceholder->setText(QStringLiteral("Page thumbnails will appear here."));
        m_contentsPlaceholder->setText(QStringLiteral("No table of contents available."));
    } else {
        m_pagesPlaceholder->setText(QStringLiteral("No document open."));
        m_contentsPlaceholder->setText(QStringLiteral("No document open."));
    }
}
```

- [ ] **Step 5: Create `src/ui/ToolsPanel.h`**

```cpp
#pragma once

#include <QWidget>

class QLabel;
class SidePanel;

class ToolsPanel final : public QWidget {
    Q_OBJECT

public:
    explicit ToolsPanel(QWidget* parent = nullptr);

    void setDocumentOpen(bool open);

signals:
    void closeRequested();

private:
    SidePanel* m_panel = nullptr;
    QLabel* m_placeholder = nullptr;
};
```

- [ ] **Step 6: Create `src/ui/ToolsPanel.cpp`**

```cpp
#include "ui/ToolsPanel.h"

#include "ui/SidePanel.h"

#include <QLabel>
#include <QVBoxLayout>

ToolsPanel::ToolsPanel(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_panel = new SidePanel(QStringLiteral("Tools"), this);
    connect(m_panel, &SidePanel::closeRequested, this, &ToolsPanel::closeRequested);

    auto* body = new QWidget(m_panel);
    auto* bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(12, 12, 12, 12);

    m_placeholder = new QLabel(
        QStringLiteral("Open a document to use editing and extraction tools."),
        body);
    m_placeholder->setAlignment(Qt::AlignCenter);
    m_placeholder->setWordWrap(true);
    m_placeholder->setEnabled(false);

    bodyLayout->addStretch(1);
    bodyLayout->addWidget(m_placeholder);
    bodyLayout->addStretch(1);

    m_panel->setContentWidget(body);
    layout->addWidget(m_panel);
}

void ToolsPanel::setDocumentOpen(bool open)
{
    if (open) {
        m_placeholder->setText(
            QStringLiteral("Editing & extraction tools\n(Selection, Export, Annotations, Signatures)\nwill appear here."));
    } else {
        m_placeholder->setText(
            QStringLiteral("Open a document to use editing and extraction tools."));
    }
}
```

- [ ] **Step 7: Register the new panel files in `CMakeLists.txt`**

Add `src/ui/UiLayoutOptions.h`, `src/ui/SidePanel.h/.cpp`, `src/ui/NavigationPanel.h/.cpp`, and `src/ui/ToolsPanel.h/.cpp` to `add_executable(EasyPDF WIN32 ...)` in `CMakeLists.txt`.

- [ ] **Step 8: Build to verify clean compilation**

Run: `c:\Users\piotr\devel\CMake\bin\cmake.exe --build build --target EasyPDF`
Expected: Exits with code 0 and zero compiler warnings.

- [ ] **Step 9: Commit**

```powershell
git add CMakeLists.txt src/ui/SidePanel.h src/ui/SidePanel.cpp src/ui/NavigationPanel.h src/ui/NavigationPanel.cpp src/ui/ToolsPanel.h src/ui/ToolsPanel.cpp
git commit -m "feat(ui): add collapsible SidePanel, NavigationPanel, and ToolsPanel"
```

---

### Task 4: Create `ViewerStatusBar`

**Files:**
- Create: `src/ui/ViewerStatusBar.h`
- Create: `src/ui/ViewerStatusBar.cpp`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Create `src/ui/ViewerStatusBar.h`**

```cpp
#pragma once

#include "ui/UiLayoutOptions.h"

#include <QObject>
#include <QString>

class QAction;
class QComboBox;
class QLabel;
class QLineEdit;
class QStatusBar;
class QToolButton;

class ViewerStatusBar final : public QObject {
    Q_OBJECT

public:
    ViewerStatusBar(
        QStatusBar* statusBar,
        QAction* toggleNavAction,
        QAction* toggleToolsAction,
        QAction* fitWidthAction,
        QAction* fitPageAction,
        QObject* parent = nullptr);

    void setStatusText(const QString& text);
    void setDocumentOpen(bool open, int pageCount = 0);
    void setCurrentPage(int pageIndex, int pageCount);
    void setZoomState(double zoomPercent, ZoomMode mode);
    void focusPageInput();

signals:
    void previousPageRequested();
    void nextPageRequested();
    void goToPageRequested(int pageIndex);
    void zoomInRequested();
    void zoomOutRequested();
    void zoomPercentRequested(double zoomPercent);

private:
    void commitPageInput();
    void commitZoomInput();

    QLabel* m_statusLabel = nullptr;

    QToolButton* m_prevPageButton = nullptr;
    QLineEdit* m_pageEdit = nullptr;
    QLabel* m_pageCountLabel = nullptr;
    QToolButton* m_nextPageButton = nullptr;

    QToolButton* m_zoomOutButton = nullptr;
    QComboBox* m_zoomCombo = nullptr;
    QToolButton* m_zoomInButton = nullptr;
    QToolButton* m_fitWidthButton = nullptr;
    QToolButton* m_fitPageButton = nullptr;

    int m_currentPage = 0;
    int m_pageCount = 0;
    double m_zoomPercent = 100.0;
    bool m_updatingWidgets = false;
};
```

- [ ] **Step 2: Create `src/ui/ViewerStatusBar.cpp`**

```cpp
#include "ui/ViewerStatusBar.h"

#include <QAction>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QStatusBar>
#include <QToolButton>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kMinZoomPercent = 25.0;
constexpr double kMaxZoomPercent = 400.0;

QFrame* makeVerticalSeparator(QWidget* parent)
{
    auto* sep = new QFrame(parent);
    sep->setFrameShape(QFrame::VLine);
    sep->setFrameShadow(QFrame::Sunken);
    sep->setFixedHeight(16);
    return sep;
}

QToolButton* makeCompactButton(const QString& text, const QString& toolTip, QWidget* parent)
{
    auto* btn = new QToolButton(parent);
    btn->setText(text);
    btn->setToolTip(toolTip);
    btn->setAutoRaise(true);
    btn->setFixedHeight(22);
    return btn;
}

QToolButton* makeActionButton(QAction* action, const QString& shortText, QWidget* parent)
{
    auto* btn = new QToolButton(parent);
    btn->setDefaultAction(action);
    btn->setText(shortText);
    btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    btn->setAutoRaise(true);
    btn->setFixedHeight(22);
    return btn;
}

} // namespace

ViewerStatusBar::ViewerStatusBar(
    QStatusBar* statusBar,
    QAction* toggleNavAction,
    QAction* toggleToolsAction,
    QAction* fitWidthAction,
    QAction* fitPageAction,
    QObject* parent)
    : QObject(parent)
{
    statusBar->setSizeGripEnabled(false);

    // Left section: panel toggles + status text
    auto* leftContainer = new QWidget(statusBar);
    auto* leftLayout = new QHBoxLayout(leftContainer);
    leftLayout->setContentsMargins(4, 0, 4, 0);
    leftLayout->setSpacing(4);

    leftLayout->addWidget(makeActionButton(toggleNavAction, QStringLiteral("Nav"), leftContainer));
    leftLayout->addWidget(makeActionButton(toggleToolsAction, QStringLiteral("Tools"), leftContainer));
    leftLayout->addWidget(makeVerticalSeparator(leftContainer));

    m_statusLabel = new QLabel(QStringLiteral("Ready"), leftContainer);
    leftLayout->addWidget(m_statusLabel);

    statusBar->addWidget(leftContainer, 1);

    // Right section: page navigation + zoom controls
    auto* rightContainer = new QWidget(statusBar);
    auto* rightLayout = new QHBoxLayout(rightContainer);
    rightLayout->setContentsMargins(4, 0, 6, 0);
    rightLayout->setSpacing(4);

    m_prevPageButton = makeCompactButton(QStringLiteral("<"), QStringLiteral("Previous Page (Alt+Left)"), rightContainer);
    m_pageEdit = new QLineEdit(rightContainer);
    m_pageEdit->setFixedWidth(44);
    m_pageEdit->setFixedHeight(20);
    m_pageEdit->setAlignment(Qt::AlignCenter);
    m_pageEdit->setValidator(new QIntValidator(1, 999999, m_pageEdit));
    m_pageCountLabel = new QLabel(QStringLiteral("/ —"), rightContainer);
    m_nextPageButton = makeCompactButton(QStringLiteral(">"), QStringLiteral("Next Page (Alt+Right)"), rightContainer);

    rightLayout->addWidget(m_prevPageButton);
    rightLayout->addWidget(m_pageEdit);
    rightLayout->addWidget(m_pageCountLabel);
    rightLayout->addWidget(m_nextPageButton);
    rightLayout->addWidget(makeVerticalSeparator(rightContainer));

    m_zoomOutButton = makeCompactButton(QStringLiteral("\u2212"), QStringLiteral("Zoom Out (Ctrl+-)"), rightContainer);
    m_zoomCombo = new QComboBox(rightContainer);
    m_zoomCombo->setEditable(true);
    m_zoomCombo->setInsertPolicy(QComboBox::NoInsert);
    m_zoomCombo->setFixedWidth(78);
    m_zoomCombo->setFixedHeight(20);
    m_zoomCombo->addItems({
        QStringLiteral("25%"),
        QStringLiteral("50%"),
        QStringLiteral("75%"),
        QStringLiteral("100%"),
        QStringLiteral("125%"),
        QStringLiteral("150%"),
        QStringLiteral("200%"),
        QStringLiteral("300%"),
        QStringLiteral("400%"),
    });
    m_zoomInButton = makeCompactButton(QStringLiteral("+"), QStringLiteral("Zoom In (Ctrl++)"), rightContainer);

    m_fitWidthButton = makeActionButton(fitWidthAction, QStringLiteral("Fit W"), rightContainer);
    m_fitPageButton = makeActionButton(fitPageAction, QStringLiteral("Fit P"), rightContainer);

    rightLayout->addWidget(m_zoomOutButton);
    rightLayout->addWidget(m_zoomCombo);
    rightLayout->addWidget(m_zoomInButton);
    rightLayout->addWidget(m_fitWidthButton);
    rightLayout->addWidget(m_fitPageButton);

    statusBar->addPermanentWidget(rightContainer);

    connect(m_prevPageButton, &QToolButton::clicked, this, &ViewerStatusBar::previousPageRequested);
    connect(m_nextPageButton, &QToolButton::clicked, this, &ViewerStatusBar::nextPageRequested);
    connect(m_pageEdit, &QLineEdit::returnPressed, this, &ViewerStatusBar::commitPageInput);
    connect(m_pageEdit, &QLineEdit::editingFinished, this, [this]() {
        if (!m_pageEdit->hasFocus()) {
            commitPageInput();
        }
    });

    connect(m_zoomOutButton, &QToolButton::clicked, this, &ViewerStatusBar::zoomOutRequested);
    connect(m_zoomInButton, &QToolButton::clicked, this, &ViewerStatusBar::zoomInRequested);
    connect(m_zoomCombo, &QComboBox::textActivated, this, [this](const QString&) {
        commitZoomInput();
    });
    if (m_zoomCombo->lineEdit()) {
        connect(m_zoomCombo->lineEdit(), &QLineEdit::returnPressed, this, &ViewerStatusBar::commitZoomInput);
    }

    setDocumentOpen(false, 0);
}

void ViewerStatusBar::setStatusText(const QString& text)
{
    m_statusLabel->setText(text);
}

void ViewerStatusBar::setDocumentOpen(bool open, int pageCount)
{
    m_pageCount = open ? std::max(0, pageCount) : 0;
    m_currentPage = 0;

    m_pageEdit->setEnabled(open && m_pageCount > 0);
    m_zoomOutButton->setEnabled(open);
    m_zoomCombo->setEnabled(open);
    m_zoomInButton->setEnabled(open);

    if (!open || m_pageCount <= 0) {
        m_updatingWidgets = true;
        m_pageEdit->setText(QStringLiteral("—"));
        m_pageCountLabel->setText(QStringLiteral("/ —"));
        m_prevPageButton->setEnabled(false);
        m_nextPageButton->setEnabled(false);
        m_zoomCombo->setCurrentText(QStringLiteral("100%"));
        m_updatingWidgets = false;
        return;
    }

    setCurrentPage(0, m_pageCount);
}

void ViewerStatusBar::setCurrentPage(int pageIndex, int pageCount)
{
    m_pageCount = std::max(0, pageCount);
    m_currentPage = std::clamp(pageIndex, 0, std::max(0, m_pageCount - 1));

    m_updatingWidgets = true;
    if (!m_pageEdit->hasFocus()) {
        m_pageEdit->setText(QString::number(m_currentPage + 1));
    }
    m_pageCountLabel->setText(QStringLiteral("/ %1").arg(m_pageCount));
    m_prevPageButton->setEnabled(m_currentPage > 0);
    m_nextPageButton->setEnabled(m_currentPage + 1 < m_pageCount);
    m_updatingWidgets = false;
}

void ViewerStatusBar::setZoomState(double zoomPercent, ZoomMode /*mode*/)
{
    m_zoomPercent = std::clamp(zoomPercent, kMinZoomPercent, kMaxZoomPercent);

    m_updatingWidgets = true;
    const QString formatted = QStringLiteral("%1%").arg(static_cast<int>(std::round(m_zoomPercent)));
    if (!m_zoomCombo->hasFocus()) {
        m_zoomCombo->setCurrentText(formatted);
    }
    m_zoomOutButton->setEnabled(m_pageCount > 0 && m_zoomPercent > kMinZoomPercent + 0.5);
    m_zoomInButton->setEnabled(m_pageCount > 0 && m_zoomPercent < kMaxZoomPercent - 0.5);
    m_updatingWidgets = false;
}

void ViewerStatusBar::focusPageInput()
{
    if (!m_pageEdit->isEnabled()) {
        return;
    }
    m_pageEdit->setFocus(Qt::ShortcutFocusReason);
    m_pageEdit->selectAll();
}

void ViewerStatusBar::commitPageInput()
{
    if (m_updatingWidgets || m_pageCount <= 0) {
        return;
    }
    bool ok = false;
    const int entered = m_pageEdit->text().trimmed().toInt(&ok);
    if (!ok) {
        m_updatingWidgets = true;
        m_pageEdit->setText(QString::number(m_currentPage + 1));
        m_updatingWidgets = false;
        return;
    }
    const int clamped = std::clamp(entered, 1, m_pageCount);
    m_updatingWidgets = true;
    m_pageEdit->setText(QString::number(clamped));
    m_updatingWidgets = false;

    if (clamped - 1 != m_currentPage) {
        emit goToPageRequested(clamped - 1);
    }
}

void ViewerStatusBar::commitZoomInput()
{
    if (m_updatingWidgets || m_pageCount <= 0) {
        return;
    }
    QString text = m_zoomCombo->currentText().trimmed();
    if (text.endsWith(QLatin1Char('%'))) {
        text.chop(1);
        text = text.trimmed();
    }
    bool ok = false;
    const double parsed = text.toDouble(&ok);
    if (!ok || !std::isfinite(parsed)) {
        m_updatingWidgets = true;
        m_zoomCombo->setCurrentText(
            QStringLiteral("%1%").arg(static_cast<int>(std::round(m_zoomPercent))));
        m_updatingWidgets = false;
        return;
    }
    const double clamped = std::clamp(parsed, kMinZoomPercent, kMaxZoomPercent);
    emit zoomPercentRequested(clamped);
}
```

- [ ] **Step 3: Register `src/ui/ViewerStatusBar.h/.cpp` in `CMakeLists.txt`**

Add `src/ui/ViewerStatusBar.h` and `src/ui/ViewerStatusBar.cpp` to `add_executable(EasyPDF WIN32 ...)`.

- [ ] **Step 4: Build to verify clean compilation**

Run: `c:\Users\piotr\devel\CMake\bin\cmake.exe --build build --target EasyPDF`
Expected: Exits with code 0 and zero compiler warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt src/ui/ViewerStatusBar.h src/ui/ViewerStatusBar.cpp
git commit -m "feat(ui): add ViewerStatusBar with page navigation and zoom controls"
```

---

### Task 5: Wire Up `MainWindow` (Menus, Splitter, Side Panels, Status Bar, Zoom & Navigation)

**Files:**
- Modify: `src/ui/MainWindow.h`
- Modify: `src/ui/MainWindow.cpp`

- [ ] **Step 1: Update `src/ui/MainWindow.h`**

Replace `src/ui/MainWindow.h` with:

```cpp
#pragma once

#include "ui/UiLayoutOptions.h"

#include <QList>
#include <QMainWindow>
#include <QPointF>
#include <QSizeF>
#include <QString>

#include <memory>
#include <optional>

namespace easypdf::core {
class DocumentSession;
}

class NavigationPanel;
class PageTileCache;
class PageViewport;
class PdfWorker;
class QAction;
class QEvent;
class QImage;
class QObject;
class QScrollArea;
class QSplitter;
class ToolsPanel;
class ViewerStatusBar;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(
        const UiLayoutOptions& layoutOptions = UiLayoutOptions{},
        QWidget* parent = nullptr);
    ~MainWindow() override;

    void openPdf(const QString& filePath);
    void closeDocument();

    const UiLayoutOptions& layoutOptions() const noexcept { return m_layoutOptions; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void onOpenFileTriggered();
    void onAboutTriggered();
    void onDocumentOpened(const QString& filePath, const QList<QSizeF>& pageSizesPt, const QString& pdfVersion);
    void onDocumentOpenFailed(const QString& errorMessage);
    void onPageRendered(int pageIndex, double scale, double devicePixelRatio, const QImage& image, qint64 elapsedMs);
    void onPageRenderFailed(int pageIndex, const QString& errorMessage);

private:
    void createActionsAndMenus();
    void createLayout();
    void applyLayoutOptions();
    void setNavigationPanelVisible(bool visible);
    void setToolsPanelVisible(bool visible);
    void savePanelWidths();

    void updateDocumentActionsState();
    void scheduleVisiblePages();
    void updateStatusBar(int pageIndex, qint64 lastRenderMs = -1);

    void goToPage(int pageIndex);
    void zoomIn(std::optional<QPointF> viewportAnchor = std::nullopt);
    void zoomOut(std::optional<QPointF> viewportAnchor = std::nullopt);
    void setCustomZoomPercent(double zoomPercent, std::optional<QPointF> viewportAnchor = std::nullopt);
    void setZoomMode(ZoomMode mode);
    void applyFitZoomIfActive();
    void applyScale(double newZoomPercent, std::optional<QPointF> viewportAnchor);

    UiLayoutOptions m_layoutOptions;
    ZoomMode m_zoomMode = ZoomMode::Custom;
    double m_zoomPercent = 100.0;

    std::unique_ptr<easypdf::core::DocumentSession> m_session;
    std::unique_ptr<PageTileCache> m_cache;
    PdfWorker* m_worker = nullptr;

    QSplitter* m_splitter = nullptr;
    NavigationPanel* m_navigationPanel = nullptr;
    QScrollArea* m_scrollArea = nullptr;
    PageViewport* m_viewport = nullptr;
    ToolsPanel* m_toolsPanel = nullptr;
    ViewerStatusBar* m_statusBar = nullptr;

    QAction* m_openAction = nullptr;
    QAction* m_closeAction = nullptr;
    QAction* m_zoomInAction = nullptr;
    QAction* m_zoomOutAction = nullptr;
    QAction* m_actualSizeAction = nullptr;
    QAction* m_fitWidthAction = nullptr;
    QAction* m_fitPageAction = nullptr;
    QAction* m_prevPageAction = nullptr;
    QAction* m_nextPageAction = nullptr;
    QAction* m_goToPageAction = nullptr;
    QAction* m_toggleNavAction = nullptr;
    QAction* m_toggleToolsAction = nullptr;

    int m_currentPage = 0;
    QString m_lastOpenDir;
};
```

- [ ] **Step 2: Update `src/ui/MainWindow.cpp`**

Implement `MainWindow` with:
- `createActionsAndMenus()` matching every menu item and shortcut in the spec (`File`, `Edit`, `View`, `Tools`, `Help`).
- `createLayout()` creating the `QSplitter` with `[NavigationPanel | QScrollArea(PageViewport) | ToolsPanel]` and `ViewerStatusBar`.
- `applyLayoutOptions()`, `setNavigationPanelVisible(bool)`, `setToolsPanelVisible(bool)`, `savePanelWidths()` keeping `UiLayoutOptions` in sync and restoring panel widths on re-show.
- `openPdf()`, `closeDocument()`, `onOpenFileTriggered()`, `onAboutTriggered()`.
- `goToPage()`, `zoomIn()`, `zoomOut()`, `setCustomZoomPercent()`, `setZoomMode()`, `applyFitZoomIfActive()`, `applyScale()` with anchor scroll preservation.
- `eventFilter()` handling `QEvent::Resize` (recalculates fit zoom + schedules visible pages) and `QEvent::Wheel` with `Qt::ControlModifier` (cursor-anchored zoom).
- Stale-render guard in `onPageRendered()` (`if (!m_session->isOpen()) return;`).

- [ ] **Step 3: Build to verify clean compilation**

Run: `c:\Users\piotr\devel\CMake\bin\cmake.exe --build build --target EasyPDF`
Expected: Exits with code 0 and zero compiler warnings.

- [ ] **Step 4: Manual verification**

Launch `build\EasyPDF.exe` (both without arguments and with `test01.pdf`) to verify:
1. Starts with both panels hidden, clean menu bar, enriched status bar.
2. `Ctrl+O` opens a PDF, `Ctrl+W` closes it cleanly.
3. `[Nav]` / `F9` / `View -> Navigation Panel` and `[Tools]` / `Ctrl+B` / `View -> Tools Panel` / panel `×` all toggle cleanly and stay in sync.
4. Zoom In/Out, preset combo, custom `%`, `Ctrl+0`, `Fit W`, `Fit P`, `Ctrl+Wheel`, and page `< [N] / M >` + `Ctrl+G` work smoothly.

- [ ] **Step 5: Commit**

```powershell
git add src/ui/MainWindow.h src/ui/MainWindow.cpp
git commit -m "feat(ui): wire MainWindow menu bar, collapsible side panels, status bar, and zoom/nav"
```
