// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QSize>
#include <QSizeF>
#include <QStyledItemDelegate>

class ThumbnailModel;

class ThumbnailDelegate final : public QStyledItemDelegate {
    Q_OBJECT

public:
    static constexpr int kHorizontalMargin = 16;
    static constexpr int kTopMargin = 10;
    static constexpr int kBottomMargin = 8;
    static constexpr int kLabelGap = 6;
    static constexpr int kMinThumbWidth = 80;
    static constexpr int kMinThumbHeight = 40;

    explicit ThumbnailDelegate(const ThumbnailModel* model, QObject* parent = nullptr);

    QSize computeThumbnailSize(int availableWidth, const QSizeF& pageSizePt) const;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    const ThumbnailModel* m_model = nullptr;
};
