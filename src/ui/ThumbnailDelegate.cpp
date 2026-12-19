// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/ThumbnailDelegate.h"

#include "ui/ThumbnailModel.h"

#include <QAbstractItemView>
#include <QColor>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QPen>
#include <QRect>
#include <QString>
#include <QStyle>

#include <algorithm>
#include <cmath>
#include <optional>

namespace {
constexpr double kDefaultAspectRatio = 792.0 / 612.0; // US Letter
} // namespace

ThumbnailDelegate::ThumbnailDelegate(const ThumbnailModel* model, QObject* parent)
    : QStyledItemDelegate(parent)
    , m_model(model)
{
}

QSize ThumbnailDelegate::computeThumbnailSize(int availableWidth, const QSizeF& pageSizePt) const
{
    const int maxW = std::clamp(
        availableWidth - 2 * kHorizontalMargin,
        kMinThumbWidth,
        ThumbnailModel::kRenderMaxWidthPx);

    double aspect = kDefaultAspectRatio;
    if (std::isfinite(pageSizePt.width()) && std::isfinite(pageSizePt.height())
        && pageSizePt.width() > 0.0 && pageSizePt.height() > 0.0) {
        aspect = pageSizePt.height() / pageSizePt.width();
    }

    int w = maxW;
    const int maxH = maxW * 2;
    const double rawH = static_cast<double>(w) * aspect;
    int h = 0;
    if (rawH > static_cast<double>(maxH)) {
        h = maxH;
        w = std::max(
            kMinThumbWidth / 2,
            static_cast<int>(std::lround(static_cast<double>(h) / aspect)));
    } else {
        h = static_cast<int>(std::lround(rawH));
    }
    h = std::max(kMinThumbHeight, h);

    return QSize(w, h);
}

QSize ThumbnailDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    int availW = 0;
    if (const auto* view = qobject_cast<const QAbstractItemView*>(option.widget)) {
        if (view->viewport() && view->viewport()->width() > 0) {
            availW = view->viewport()->width();
        }
    }
    if (availW <= 0) {
        availW = option.rect.width();
    }
    if (availW <= 0) {
        availW = ThumbnailModel::kRenderMaxWidthPx + 2 * kHorizontalMargin;
    }

    const QSizeF pageSize = m_model ? m_model->pageSizePt(index.row()) : QSizeF{};
    const QSize thumbSize = computeThumbnailSize(availW, pageSize);
    const int height = kTopMargin + thumbSize.height() + kLabelGap
        + option.fontMetrics.height() + kBottomMargin;
    return QSize(availW, height);
}

void ThumbnailDelegate::paint(
    QPainter* painter,
    const QStyleOptionViewItem& option,
    const QModelIndex& index) const
{
    if (!painter) {
        return;
    }

    painter->save();

    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);

    if (hovered && !selected) {
        QColor hoverBg = option.palette.highlight().color();
        hoverBg.setAlpha(24);
        painter->fillRect(option.rect, hoverBg);
    }

    const QSizeF pageSize = m_model ? m_model->pageSizePt(index.row()) : QSizeF{};
    const QSize thumbSize = computeThumbnailSize(option.rect.width(), pageSize);
    const int thumbX = option.rect.left() + (option.rect.width() - thumbSize.width()) / 2;
    const int thumbY = option.rect.top() + kTopMargin;
    const QRect thumbRect(thumbX, thumbY, thumbSize.width(), thumbSize.height());

    // Subtle drop shadow
    painter->fillRect(thumbRect.translated(1, 2), QColor(0, 0, 0, 28));

    // Thumbnail image or light-gray placeholder
    const std::optional<QImage> img = m_model ? m_model->thumbnailForPage(index.row()) : std::nullopt;
    if (img.has_value() && !img->isNull()) {
        painter->fillRect(thumbRect, Qt::white);
        const QSize fittedSize = img->deviceIndependentSize().toSize().scaled(
            thumbRect.size(), Qt::KeepAspectRatio);
        const QRect drawRect(
            thumbRect.left() + (thumbRect.width() - fittedSize.width()) / 2,
            thumbRect.top() + (thumbRect.height() - fittedSize.height()) / 2,
            fittedSize.width(),
            fittedSize.height());
        painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter->drawImage(drawRect, *img);
    } else {
        painter->fillRect(thumbRect, QColor(246, 246, 246));
    }

    // Border (accent border when selected, subtle gray otherwise)
    painter->setBrush(Qt::NoBrush);
    if (selected) {
        QPen borderPen(option.palette.highlight(), 2.5);
        borderPen.setJoinStyle(Qt::MiterJoin);
        painter->setPen(borderPen);
        painter->drawRect(thumbRect.adjusted(-1, -1, 1, 1));
    } else {
        painter->setPen(QPen(QColor(180, 180, 180), 1.0));
        painter->drawRect(thumbRect);
    }

    // Centered 1-based page number below thumbnail
    const QString pageLabel = index.data(Qt::DisplayRole).toString();
    const QRect labelRect(
        option.rect.left() + kHorizontalMargin / 2,
        thumbRect.bottom() + 1 + kLabelGap,
        std::max(0, option.rect.width() - kHorizontalMargin),
        option.fontMetrics.height());

    QFont labelFont = option.font;
    labelFont.setBold(selected);
    painter->setFont(labelFont);
    painter->setPen(selected ? option.palette.highlight().color() : option.palette.text().color());
    painter->drawText(labelRect, Qt::AlignHCenter | Qt::AlignVCenter, pageLabel);

    painter->restore();
}
