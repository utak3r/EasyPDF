// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "render/PdfWorker.h"

#include <QList>
#include <QSizeF>
#include <QWidget>

class PageTileCache;
class QHideEvent;
class QLabel;
class QShowEvent;
class QStackedWidget;
class QTabWidget;
class QTreeWidget;
class ThumbnailListView;

class NavigationPanel final : public QWidget {
    Q_OBJECT

public:
    explicit NavigationPanel(PageTileCache* thumbnailCache, QWidget* parent = nullptr);

    void setDocumentOpen(bool open);
    void setDocumentPages(const QList<QSizeF>& pageSizesPt);
    void setDocumentToc(const QList<TocItem>& toc);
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
    QStackedWidget* m_contentsStack = nullptr;
    QLabel* m_contentsPlaceholder = nullptr;
    QTreeWidget* m_tocTree = nullptr;
};
