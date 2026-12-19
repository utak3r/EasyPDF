// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "render/PageTileCache.h"
#include "ui/PageViewport.h"

#include <QSignalSpy>
#include <QtTest>

namespace {

PageText makeSyntheticPageText(int pageIndex, const QString& line, qreal topY)
{
    PageText pt;
    pt.pageIndex = pageIndex;
    pt.text = line;
    pt.charRectsPt.reserve(line.size());
    for (int i = 0; i < line.size(); ++i) {
        pt.charRectsPt.append(QRectF(10.0 + i * 10.0, topY, 10.0, 14.0));
    }
    return pt;
}

} // namespace

class TestPageViewport final : public QObject {
    Q_OBJECT

private slots:
    void dragSelectionSingleAndCrossPage()
    {
        PageTileCache cache;
        PageViewport vp(&cache);
        vp.setDocumentPages({QSizeF(200, 100), QSizeF(200, 100)}, 1.0);
        vp.resize(300, 300);

        const PageText p0 = makeSyntheticPageText(0, QStringLiteral("Hello"), 20.0);
        const PageText p1 = makeSyntheticPageText(1, QStringLiteral("World"), 20.0);
        vp.setPageText(0, p0);
        vp.setPageText(1, p1);

        const qreal page0Left = (vp.width() - 200.0) * 0.5;
        const qreal page0Top = vp.pageTop(0);
        const qreal page1Top = vp.pageTop(1);

        // Select "ell" on page 0
        QTest::mousePress(&vp, Qt::LeftButton, Qt::NoModifier, QPoint(int(page0Left + 21), int(page0Top + 26)));
        QTest::mouseMove(&vp, QPoint(int(page0Left + 49), int(page0Top + 26)));
        QTest::mouseRelease(&vp, Qt::LeftButton, Qt::NoModifier, QPoint(int(page0Left + 49), int(page0Top + 26)));
        QVERIFY(vp.hasSelection());
        QCOMPARE(vp.selectedText(), QStringLiteral("ell"));

        // Drag across page 0 -> page 1
        QTest::mousePress(&vp, Qt::LeftButton, Qt::NoModifier, QPoint(int(page0Left + 31), int(page0Top + 26)));
        QTest::mouseMove(&vp, QPoint(int(page0Left + 29), int(page1Top + 26)));
        QTest::mouseRelease(&vp, Qt::LeftButton, Qt::NoModifier, QPoint(int(page0Left + 29), int(page1Top + 26)));
        QVERIFY(vp.hasSelection());
        QCOMPARE(vp.selectedText(), QStringLiteral("llo\n\nWo"));
    }

    void emptyPageTextDoesNotEnableSelection()
    {
        PageTileCache cache;
        PageViewport vp(&cache);
        vp.setDocumentPages({QSizeF(200, 100)}, 1.0);
        vp.resize(300, 200);
        vp.setPageText(0, PageText{0, {}, {}});

        vp.selectAllOnPage(0);
        QVERIFY(!vp.hasSelection());
        QVERIFY(vp.selectedText().isEmpty());
    }

    void selectAllAndDoubleClickWord()
    {
        PageTileCache cache;
        PageViewport vp(&cache);
        vp.setDocumentPages({QSizeF(200, 100)}, 1.0);
        vp.resize(300, 200);
        vp.setPageText(0, makeSyntheticPageText(0, QStringLiteral("foo bar"), 20.0));

        vp.selectAllOnPage(0);
        QVERIFY(vp.hasSelection());
        QCOMPARE(vp.selectedText(), QStringLiteral("foo bar"));

        const qreal pageLeft = (vp.width() - 200.0) * 0.5;
        const qreal pageTop = vp.pageTop(0);
        QTest::mouseDClick(&vp, Qt::LeftButton, Qt::NoModifier, QPoint(int(pageLeft + 55), int(pageTop + 26)));
        QCOMPARE(vp.selectedText(), QStringLiteral("bar"));
    }

    void surrogatePairNotSplitOnSelect()
    {
        PageTileCache cache;
        PageViewport vp(&cache);
        vp.setDocumentPages({QSizeF(200, 100)}, 1.0);
        vp.resize(300, 200);

        // "A😀B" -> 4 UTF-16 code units; emoji shares the same rect across both units
        PageText pt;
        pt.pageIndex = 0;
        pt.text = QStringLiteral("A\U0001F600B");
        QCOMPARE(pt.text.size(), 4);
        pt.charRectsPt = {
            QRectF(10, 20, 10, 14),
            QRectF(20, 20, 20, 14),
            QRectF(20, 20, 20, 14),
            QRectF(40, 20, 10, 14),
        };
        vp.setPageText(0, pt);

        const qreal pageLeft = (vp.width() - 200.0) * 0.5;
        const qreal pageTop = vp.pageTop(0);
        QTest::mousePress(&vp, Qt::LeftButton, Qt::NoModifier, QPoint(int(pageLeft + 11), int(pageTop + 26)));
        QTest::mouseMove(&vp, QPoint(int(pageLeft + 25), int(pageTop + 26)));
        QTest::mouseRelease(&vp, Qt::LeftButton, Qt::NoModifier, QPoint(int(pageLeft + 25), int(pageTop + 26)));

        const QString sel = vp.selectedText();
        QVERIFY(!sel.isEmpty());
        QVERIFY(!sel.back().isHighSurrogate());
        QVERIFY(!sel.front().isLowSurrogate());
    }

    void fastDragReleaseOnUnloadedPageReplaysSelection()
    {
        PageTileCache cache;
        PageViewport vp(&cache);
        vp.setDocumentPages({QSizeF(200, 100)}, 1.0);
        vp.resize(300, 200);

        QSignalSpy textReqSpy(&vp, &PageViewport::pageTextRequested);
        const qreal pageLeft = (vp.width() - 200.0) * 0.5;
        const qreal pageTop = vp.pageTop(0);

        QTest::mousePress(&vp, Qt::LeftButton, Qt::NoModifier, QPoint(int(pageLeft + 11), int(pageTop + 26)));
        QTest::mouseMove(&vp, QPoint(int(pageLeft + 49), int(pageTop + 26)));
        QTest::mouseRelease(&vp, Qt::LeftButton, Qt::NoModifier, QPoint(int(pageLeft + 49), int(pageTop + 26)));
        QCOMPARE(textReqSpy.count(), 1);

        vp.setPageText(0, makeSyntheticPageText(0, QStringLiteral("Hello"), 20.0));
        QVERIFY(vp.hasSelection());
        QCOMPARE(vp.selectedText(), QStringLiteral("Hell"));
    }

    void imageHitTestZOrderAndRotatedQuad()
    {
        PageTileCache cache;
        PageViewport vp(&cache);
        vp.setDocumentPages({QSizeF(200, 200)}, 1.0);
        vp.resize(300, 300);

        auto makeRectRegion = [](const QList<int>& path, const QRectF& rect) {
            PageImageRegion r;
            r.objectPath = path;
            r.quadPt = QPolygonF({rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()});
            r.boundsPt = rect;
            return r;
        };

        // Overlapping bottom & top images + a rotated diamond image
        PageImageRegion diamond;
        diamond.objectPath = {2, 0};
        diamond.quadPt = QPolygonF({
            QPointF(150, 110),
            QPointF(180, 140),
            QPointF(150, 170),
            QPointF(120, 140),
        });
        diamond.boundsPt = diamond.quadPt.boundingRect();

        vp.setPageImages(0, {
            makeRectRegion({0}, QRectF(10, 10, 80, 80)),
            makeRectRegion({1}, QRectF(50, 50, 60, 60)),
            diamond,
        });

        const qreal pageLeft = (vp.width() - 200.0) * 0.5;
        const qreal pageTop = vp.pageTop(0);

        // Non-overlapping region of bottom image
        int hitPage = -1;
        auto hit = vp.imageObjectPathAtPos(QPointF(pageLeft + 20, pageTop + 20), &hitPage);
        QVERIFY(hit.has_value());
        QCOMPARE(hitPage, 0);
        QCOMPARE(*hit, QList<int>({0}));

        // Overlapping region picks topmost image ({1})
        hit = vp.imageObjectPathAtPos(QPointF(pageLeft + 65, pageTop + 65), &hitPage);
        QVERIFY(hit.has_value());
        QCOMPARE(*hit, QList<int>({1}));

        // Center of rotated diamond hits
        hit = vp.imageObjectPathAtPos(QPointF(pageLeft + 150, pageTop + 140), &hitPage);
        QVERIFY(hit.has_value());
        QCOMPARE(*hit, QList<int>({2, 0}));

        // Corner of diamond's AABB (outside actual rotated quad) misses
        hit = vp.imageObjectPathAtPos(QPointF(pageLeft + 122, pageTop + 112), &hitPage);
        QVERIFY(!hit.has_value());

        // Outside all images misses
        hit = vp.imageObjectPathAtPos(QPointF(pageLeft + 10, pageTop + 190), &hitPage);
        QVERIFY(!hit.has_value());
    }
};

QTEST_MAIN(TestPageViewport)
#include "test_page_viewport.moc"
