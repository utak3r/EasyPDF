// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QAbstractListModel>
#include <QImage>
#include <QList>
#include <QSizeF>
#include <QVariant>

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
