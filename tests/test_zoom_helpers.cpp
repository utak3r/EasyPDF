// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/ZoomHelpers.h"

#include <QtTest>

class TestZoomHelpers final : public QObject {
    Q_OBJECT

private slots:
    void zoomStepsRespectBoundaries()
    {
        QCOMPARE(nextZoomStep(100.0), 125.0);
        QCOMPARE(nextZoomStep(400.0), kMaxZoomPercent);
        QCOMPARE(prevZoomStep(100.0), 90.0);
        QCOMPARE(prevZoomStep(25.0), kMinZoomPercent);
    }

    void fitZoomHandlesCustomAndInvalidInputs()
    {
        QVERIFY(!computeFitZoomPercent(ZoomMode::Custom, QSizeF(612, 792), 2, QSize(800, 600), 16, 16).has_value());
        QVERIFY(!computeFitZoomPercent(ZoomMode::FitWidth, QSizeF(612, 792), 0, QSize(800, 600), 16, 16).has_value());
        QVERIFY(!computeFitZoomPercent(ZoomMode::FitWidth, QSizeF(0, 792), 1, QSize(800, 600), 16, 16).has_value());
        QVERIFY(!computeFitZoomPercent(ZoomMode::FitPage, QSizeF(612, 0), 1, QSize(800, 600), 16, 16).has_value());
    }

    void fitWidthAndFitPageComputeExpectedPercent()
    {
        const auto fitW = computeFitZoomPercent(
            ZoomMode::FitWidth, QSizeF(612, 792), 2, QSize(800, 600), 16, 16);
        QVERIFY(fitW.has_value());
        const double expectedWScale = (800.0 - 32.0 - 16.0) / 612.0;
        QVERIFY(qAbs(*fitW - (expectedWScale / kBaseScale) * 100.0) < 0.01);

        const auto fitP = computeFitZoomPercent(
            ZoomMode::FitPage, QSizeF(612, 792), 1, QSize(800, 600), 16, 16);
        QVERIFY(fitP.has_value());
        const double expectedPScale = (600.0 - 32.0) / 792.0;
        QVERIFY(qAbs(*fitP - (expectedPScale / kBaseScale) * 100.0) < 0.01);
    }

    void fitZoomClampsToMinPercentOnTinyViewport()
    {
        const auto fitW = computeFitZoomPercent(
            ZoomMode::FitWidth, QSizeF(612, 792), 1, QSize(10, 10), 16, 16);
        QVERIFY(fitW.has_value());
        QCOMPARE(*fitW, kMinZoomPercent);
    }
};

QTEST_GUILESS_MAIN(TestZoomHelpers)
#include "test_zoom_helpers.moc"
