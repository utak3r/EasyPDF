// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "TestPdfFixture.h"
#include "render/PdfWorker.h"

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
};

QTEST_MAIN(TestPdfWorker)
#include "test_pdf_worker.moc"
