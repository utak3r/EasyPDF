// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/ZoomHelpers.h"

#include <algorithm>
#include <array>

namespace {
constexpr std::array<double, 13> kZoomSteps = {
    25.0, 33.0, 50.0, 67.0, 75.0, 90.0, 100.0, 125.0, 150.0, 200.0, 250.0, 300.0, 400.0
};
} // namespace

double nextZoomStep(double currentZoomPercent) noexcept
{
    for (double step : kZoomSteps) {
        if (step > currentZoomPercent + 0.1) {
            return step;
        }
    }
    return kMaxZoomPercent;
}

double prevZoomStep(double currentZoomPercent) noexcept
{
    for (auto it = kZoomSteps.crbegin(); it != kZoomSteps.crend(); ++it) {
        if (*it < currentZoomPercent - 0.1) {
            return *it;
        }
    }
    return kMinZoomPercent;
}

std::optional<double> computeFitZoomPercent(
    ZoomMode mode,
    const QSizeF& pagePt,
    int pageCount,
    const QSize& viewportSize,
    int verticalScrollBarWidth,
    qreal canvasPadding) noexcept
{
    if (mode == ZoomMode::Custom || pageCount <= 0) {
        return std::nullopt;
    }
    if (pagePt.width() <= 0.0 || (mode == ZoomMode::FitPage && pagePt.height() <= 0.0)) {
        return std::nullopt;
    }

    const qreal padding = 2.0 * canvasPadding;
    const qreal fullAvailW = static_cast<qreal>(viewportSize.width()) - padding;
    const qreal fullAvailH = static_cast<qreal>(viewportSize.height()) - padding;

    if (fullAvailW <= 0.0 || (mode == ZoomMode::FitPage && fullAvailH <= 0.0)) {
        return kMinZoomPercent;
    }

    qreal availW = fullAvailW;
    const int vScrollW = std::max(0, verticalScrollBarWidth);

    double scale = 0.0;
    if (mode == ZoomMode::FitWidth) {
        const double tentativeScale = availW / pagePt.width();
        const bool needsVScroll = (pageCount > 1)
            || (pagePt.height() * tentativeScale + padding > static_cast<qreal>(viewportSize.height()));
        if (needsVScroll) {
            availW -= static_cast<qreal>(vScrollW);
            if (availW <= 0.0) {
                return kMinZoomPercent;
            }
        }
        scale = availW / pagePt.width();
    } else {
        if (pageCount > 1) {
            availW -= static_cast<qreal>(vScrollW);
            if (availW <= 0.0) {
                return kMinZoomPercent;
            }
        }
        scale = std::min(availW / pagePt.width(), fullAvailH / pagePt.height());
    }

    const double percent = (scale / kBaseScale) * 100.0;
    return std::clamp(percent, kMinZoomPercent, kMaxZoomPercent);
}
