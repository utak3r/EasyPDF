// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QList>
#include <QRectF>
#include <QString>

struct TocItem {
    QString title;
    int pageIndex = -1;
    bool expanded = false;
    QList<TocItem> children;
};

struct PageText {
    int pageIndex = -1;
    QString text;
    // Parallel to text.size() (UTF-16 code units). Each rect is in top-down
    // PDF page coordinates (points), matching FPDF_RenderPageBitmap space.
    QList<QRectF> charRectsPt;
};
