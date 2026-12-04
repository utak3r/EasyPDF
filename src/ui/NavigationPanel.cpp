// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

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
