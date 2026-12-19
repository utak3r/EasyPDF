// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "TestPdfFixture.h"
#include "render/PdfWorker.h"

#include <QBuffer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class TestPdfWorker final : public QObject {
    Q_OBJECT

private slots:
    void openValidPdfExtractsPagesTocAndVersion()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString pdfPath = tempDir.filePath(QStringLiteral("valid.pdf"));
        QVERIFY(writeTestPdf(pdfPath, true));

        PdfWorker worker;
        QSignalSpy openedSpy(&worker, &PdfWorker::documentOpened);
        worker.openDocument(pdfPath, 7);

        QVERIFY(openedSpy.wait(5000));
        QCOMPARE(openedSpy.count(), 1);
        const QList<QVariant> args = openedSpy.takeFirst();
        QCOMPARE(args[0].toString(), pdfPath);
        QCOMPARE(args[1].value<QList<QSizeF>>().size(), 2);
        QCOMPARE(args[2].toString(), QStringLiteral("1.4"));
        const QList<TocItem> toc = args[3].value<QList<TocItem>>();
        QCOMPARE(toc.size(), 2);
        QCOMPARE(toc[0].title, QStringLiteral("Chapter 1"));
        QCOMPARE(toc[0].pageIndex, 0);
        QCOMPARE(toc[1].title, QStringLiteral("Chapter 2"));
        QCOMPARE(toc[1].pageIndex, 1);
        QCOMPARE(args[4].toULongLong(), quint64{7});
    }

    void openMissingPdfEmitsFailureWithGeneration()
    {
        PdfWorker worker;
        QSignalSpy failedSpy(&worker, &PdfWorker::documentOpenFailed);
        worker.openDocument(QStringLiteral("does_not_exist_easypdf.pdf"), 42);

        QVERIFY(failedSpy.wait(5000));
        QCOMPARE(failedSpy.count(), 1);
        QCOMPARE(failedSpy.takeFirst()[1].toULongLong(), quint64{42});
    }

    void renderPageAndExtractText()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString pdfPath = tempDir.filePath(QStringLiteral("text.pdf"));
        QVERIFY(writeTestPdf(pdfPath, false));

        PdfWorker worker;
        QSignalSpy openedSpy(&worker, &PdfWorker::documentOpened);
        worker.openDocument(pdfPath, 3);
        QVERIFY(openedSpy.wait(5000));

        QSignalSpy renderSpy(&worker, &PdfWorker::pageRendered);
        worker.setPendingRenders({0}, 1.0, 1.0, 3);
        QVERIFY(renderSpy.wait(5000));
        const QList<QVariant> renderArgs = renderSpy.takeFirst();
        QCOMPARE(renderArgs[0].toInt(), 0);
        QVERIFY(!renderArgs[3].value<QImage>().isNull());
        QCOMPARE(renderArgs[5].toULongLong(), quint64{3});

        QSignalSpy textSpy(&worker, &PdfWorker::pageTextReady);
        worker.requestPageText(0, 3);
        QVERIFY(textSpy.wait(5000));
        const QList<QVariant> textArgs = textSpy.takeFirst();
        const PageText pageText = textArgs[1].value<PageText>();
        QCOMPARE(pageText.text.size(), pageText.charRectsPt.size());
        QVERIFY(pageText.text.contains(QStringLiteral("Hello EasyPDF")));
        QCOMPARE(textArgs[2].toULongLong(), quint64{3});
    }

    void detectAndExtractDirectAndFormImages()
    {
        // Generate a real 4x4 RGB JPEG in memory via Qt.
        QImage srcJpg(4, 4, QImage::Format_RGB32);
        srcJpg.fill(QColor(20, 140, 220));
        QByteArray jpegBytes;
        {
            QBuffer buf(&jpegBytes);
            QVERIFY(buf.open(QIODevice::WriteOnly));
            QVERIFY(srcJpg.save(&buf, "JPEG", 95));
        }
        QVERIFY(jpegBytes.size() > 2);

        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString pdfPath = tempDir.filePath(QStringLiteral("images.pdf"));
        {
            QFile f(pdfPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            const QByteArray pdf = buildImageTestPdf(jpegBytes, 4, 4);
            QCOMPARE(f.write(pdf), pdf.size());
        }

        PdfWorker worker;
        QSignalSpy openedSpy(&worker, &PdfWorker::documentOpened);
        worker.openDocument(pdfPath, 11);
        QVERIFY(openedSpy.wait(5000));

        QSignalSpy imagesReadySpy(&worker, &PdfWorker::pageImagesReady);
        worker.setPendingRenders({0}, 1.0, 1.0, 11);
        QVERIFY(imagesReadySpy.wait(5000));
        QCOMPARE(imagesReadySpy.count(), 1);

        const QList<QVariant> readyArgs = imagesReadySpy.takeFirst();
        QCOMPARE(readyArgs[0].toInt(), 0);
        QCOMPARE(readyArgs[2].toULongLong(), quint64{11});
        const QList<PageImageRegion> regions = readyArgs[1].value<QList<PageImageRegion>>();
        QCOMPARE(regions.size(), 2);

        // Direct image /Im1: PDF (50, 600) size 100x80 -> top-down Y = [792 - 680, 792 - 600] = [112, 192]
        QCOMPARE(regions[0].objectPath.size(), 1);
        QVERIFY(qAbs(regions[0].boundsPt.left() - 50.0) < 1.0);
        QVERIFY(qAbs(regions[0].boundsPt.top() - 112.0) < 1.0);
        QVERIFY(qAbs(regions[0].boundsPt.width() - 100.0) < 1.0);
        QVERIFY(qAbs(regions[0].boundsPt.height() - 80.0) < 1.0);

        // Nested Form XObject image /Im2: PDF (210, 520) size 120x90 -> top-down Y = [792 - 610, 792 - 520] = [182, 272]
        QCOMPARE(regions[1].objectPath.size(), 2);
        QVERIFY(qAbs(regions[1].boundsPt.left() - 210.0) < 1.0);
        QVERIFY(qAbs(regions[1].boundsPt.top() - 182.0) < 1.0);
        QVERIFY(qAbs(regions[1].boundsPt.width() - 120.0) < 1.0);
        QVERIFY(qAbs(regions[1].boundsPt.height() - 90.0) < 1.0);

        // Extract direct uncompressed RGB image (no raw JPEG passthrough)
        QSignalSpy extractedSpy(&worker, &PdfWorker::imageExtracted);
        worker.extractImage(0, regions[0].objectPath, 11);
        QVERIFY(extractedSpy.wait(5000));
        const ExtractedImage rawImg = extractedSpy.takeFirst()[1].value<ExtractedImage>();
        QVERIFY(rawImg.rawJpegData.isEmpty());
        QCOMPARE(rawImg.image.size(), QSize(2, 2));
        QCOMPARE(rawImg.image.pixelColor(0, 0), QColor(255, 0, 0));

        // Extract nested JPEG image (lossless raw JPEG passthrough, skips redundant bitmap decode)
        worker.extractImage(0, regions[1].objectPath, 11);
        QVERIFY(extractedSpy.wait(5000));
        const ExtractedImage jpgImg = extractedSpy.takeFirst()[1].value<ExtractedImage>();
        QCOMPARE(jpgImg.rawJpegData, jpegBytes);
        QVERIFY(jpgImg.image.isNull());
        QCOMPARE(QImage::fromData(jpgImg.rawJpegData, "JPEG").size(), QSize(4, 4));

        // Invalid object path emits failure
        QSignalSpy failSpy(&worker, &PdfWorker::imageExtractFailed);
        worker.extractImage(0, {999}, 11);
        QVERIFY(failSpy.wait(5000));
        QCOMPARE(failSpy.takeFirst()[2].toULongLong(), quint64{11});
    }
};

QTEST_MAIN(TestPdfWorker)
#include "test_pdf_worker.moc"
