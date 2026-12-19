// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/NavigationPanel.h"

#include "ui/SidePanel.h"
#include "ui/ThumbnailListView.h"

#include <QBrush>
#include <QHeaderView>
#include <QHideEvent>
#include <QLabel>
#include <QPalette>
#include <QShowEvent>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <functional>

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

void populateTocItems(
    const QList<TocItem>& entries,
    const std::function<void(QTreeWidgetItem*)>& addItem,
    const QBrush& pageNumberBrush)
{
    for (const TocItem& entry : entries) {
        auto* item = new QTreeWidgetItem();
        const QString title = entry.title.isEmpty() ? NavigationPanel::tr("(Untitled)") : entry.title;
        item->setText(0, title);
        item->setToolTip(0, title);
        item->setData(0, Qt::UserRole, entry.pageIndex);

        if (entry.pageIndex >= 0) {
            item->setText(1, QString::number(entry.pageIndex + 1));
            item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
            item->setForeground(1, pageNumberBrush);
        }

        addItem(item);

        if (!entry.children.isEmpty()) {
            populateTocItems(
                entry.children,
                [item](QTreeWidgetItem* child) { item->addChild(child); },
                pageNumberBrush);
            item->setExpanded(entry.expanded);
        }
    }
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

    m_contentsStack = new QStackedWidget(m_tabs);
    m_contentsPlaceholder = createPlaceholderLabel(m_contentsStack);
    m_tocTree = new QTreeWidget(m_contentsStack);
    m_tocTree->setColumnCount(2);
    m_tocTree->setHeaderHidden(true);
    m_tocTree->setUniformRowHeights(true);
    m_tocTree->setTextElideMode(Qt::ElideRight);
    m_tocTree->header()->setStretchLastSection(false);
    m_tocTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tocTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_contentsStack->addWidget(m_contentsPlaceholder);
    m_contentsStack->addWidget(m_tocTree);

    m_tabs->addTab(m_pagesStack, tr("Pages"));
    m_tabs->addTab(m_contentsStack, tr("Contents"));

    auto onTocItemActivated = [this](QTreeWidgetItem* item, int) {
        if (!item) {
            return;
        }
        bool ok = false;
        const int pageIndex = item->data(0, Qt::UserRole).toInt(&ok);
        if (ok && pageIndex >= 0) {
            emit pageSelected(pageIndex);
        }
    };
    connect(m_tocTree, &QTreeWidget::itemClicked, this, onTocItemActivated);
    connect(m_tocTree, &QTreeWidget::itemActivated, this, onTocItemActivated);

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
        if (m_tocTree->topLevelItemCount() == 0) {
            m_contentsPlaceholder->setText(tr("No table of contents available."));
            m_contentsStack->setCurrentWidget(m_contentsPlaceholder);
        }
    } else {
        m_thumbnailView->clear();
        m_pagesPlaceholder->setText(tr("No document open."));
        m_pagesStack->setCurrentWidget(m_pagesPlaceholder);
        m_tocTree->clear();
        m_contentsPlaceholder->setText(tr("No document open."));
        m_contentsStack->setCurrentWidget(m_contentsPlaceholder);
    }
}

void NavigationPanel::setDocumentPages(const QList<QSizeF>& pageSizesPt)
{
    m_thumbnailView->setDocumentPages(pageSizesPt);
    m_pagesStack->setCurrentWidget(m_thumbnailView);
    m_contentsPlaceholder->setText(tr("No table of contents available."));
}

void NavigationPanel::setDocumentToc(const QList<TocItem>& toc)
{
    m_tocTree->clear();
    if (toc.isEmpty()) {
        m_contentsPlaceholder->setText(tr("No table of contents available."));
        m_contentsStack->setCurrentWidget(m_contentsPlaceholder);
        m_tabs->setCurrentWidget(m_pagesStack);
        return;
    }

    const QBrush pageNumberBrush = m_tocTree->palette().brush(QPalette::Disabled, QPalette::Text);
    populateTocItems(
        toc,
        [this](QTreeWidgetItem* topItem) { m_tocTree->addTopLevelItem(topItem); },
        pageNumberBrush);
    m_contentsStack->setCurrentWidget(m_tocTree);
    m_tabs->setCurrentWidget(m_contentsStack);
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
    if (!isVisible() || !m_tabs || m_tabs->currentIndex() != kPagesTabIndex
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
