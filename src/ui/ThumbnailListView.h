// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QList>
#include <QListView>
#include <QSizeF>
#include <QTimer>

class PageTileCache;
class QEvent;
class QMouseEvent;
class QResizeEvent;
class QShowEvent;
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
    void changeEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    void syncDevicePixelRatio();
    void scheduleDemandUpdate() { m_demandTimer.start(); }

    ThumbnailModel* m_model = nullptr;
    ThumbnailDelegate* m_delegate = nullptr;
    QTimer m_demandTimer;
    double m_lastDpr = 1.0;
    bool m_syncingCurrentPage = false;
    bool m_suppressNextClick = false;
};
