// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "ui/UiLayoutOptions.h"

#include <QSize>
#include <QSizeF>
#include <QtTypes>

#include <optional>

inline constexpr double kBaseScale = 96.0 / 72.0;

double nextZoomStep(double currentZoomPercent) noexcept;
double prevZoomStep(double currentZoomPercent) noexcept;

std::optional<double> computeFitZoomPercent(
    ZoomMode mode,
    const QSizeF& pagePt,
    int pageCount,
    const QSize& viewportSize,
    int verticalScrollBarWidth,
    qreal canvasPadding) noexcept;
