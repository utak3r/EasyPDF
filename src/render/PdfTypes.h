// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QPolygonF>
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

struct PageImageRegion {
    // Index path from page object list through any nested Form XObjects.
    QList<int> objectPath;
    // 4-corner quad in top-down PDF page coordinates (points).
    QPolygonF quadPt;
    // Axis-aligned bounding box of quadPt for fast rejection.
    QRectF boundsPt;
};

struct ExtractedImage {
    QImage image;
    // Original JPEG stream bytes when lossless passthrough is safe (single DCTDecode
    // filter, RGB/Grayscale colorspace, no transparency mask). Empty otherwise.
    QByteArray rawJpegData;
};
