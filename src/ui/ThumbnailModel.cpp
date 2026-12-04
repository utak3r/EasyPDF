// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/ThumbnailModel.h"

#include "render/PageTileCache.h"

#include <QString>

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
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_pageSizesPt.size())) {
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
    const double clamped = std::isfinite(dpr) ? std::max(1.0, dpr) : 1.0;
    if (std::abs(clamped - m_devicePixelRatio) < 1e-3) {
        return;
    }
    m_devicePixelRatio = clamped;

    if (!m_pageSizesPt.isEmpty()) {
        const QModelIndex top = index(0, 0);
        const QModelIndex bottom = index(static_cast<int>(m_pageSizesPt.size()) - 1, 0);
        emit dataChanged(top, bottom);
    }
}

QSizeF ThumbnailModel::pageSizePt(int pageIndex) const
{
    if (pageIndex < 0 || pageIndex >= static_cast<int>(m_pageSizesPt.size())) {
        return {};
    }
    return m_pageSizesPt[pageIndex];
}

std::optional<QImage> ThumbnailModel::thumbnailForPage(int pageIndex) const
{
    if (!m_cache || pageIndex < 0 || pageIndex >= static_cast<int>(m_pageSizesPt.size())) {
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
    if (!m_cache || pageIndex < 0 || pageIndex >= static_cast<int>(m_pageSizesPt.size())) {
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
    if (pageIndex < 0 || pageIndex >= static_cast<int>(m_pageSizesPt.size())) {
        return;
    }
    const QModelIndex idx = index(pageIndex, 0);
    emit dataChanged(idx, idx);
}
