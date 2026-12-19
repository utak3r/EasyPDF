// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "TestPdfFixture.h"
#include "core/DocumentSession.h"

#include <qpdf/QPDF.hh>

#include <QTemporaryDir>
#include <QtTest>

#include <filesystem>
#include <stdexcept>

class TestDocumentSession final : public QObject {
    Q_OBJECT

private slots:
    void initialStateAndMetadata()
    {
        easypdf::core::DocumentSession session;
        QVERIFY(!session.isOpen());
        QCOMPARE(session.pageCount(), 0);
        QCOMPARE(session.pdfVersion(), std::string("unknown"));

        session.reset(std::filesystem::path(L"dummy.pdf"));
        QVERIFY(!session.isOpen());

        session.setMetadata(5, "1.7");
        QVERIFY(session.isOpen());
        QCOMPARE(session.pageCount(), 5);
        QCOMPARE(session.pdfVersion(), std::string("1.7"));

        session.reset({});
        QVERIFY(!session.isOpen());
        QCOMPARE(session.pageCount(), 0);
    }

    void qpdfThrowsWhenUnsetOrMissing()
    {
        easypdf::core::DocumentSession session;
        QVERIFY_THROWS_EXCEPTION(std::runtime_error, session.qpdf());

        session.reset(std::filesystem::path(L"nonexistent_easypdf_test_file.pdf"));
        QVERIFY_THROWS_EXCEPTION(std::runtime_error, session.qpdf());
    }

    void qpdfOpensValidPdfLazily()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString pdfPath = tempDir.filePath(QStringLiteral("sample.pdf"));
        QVERIFY(writeTestPdf(pdfPath, true));

        easypdf::core::DocumentSession session;
        session.reset(std::filesystem::path(pdfPath.toStdWString()));
        session.setMetadata(2, "1.4");

        QPDF& qpdf = session.qpdf();
        QCOMPARE(qpdf.getAllPages().size(), std::size_t{2});
    }
};

QTEST_GUILESS_MAIN(TestDocumentSession)
#include "test_document_session.moc"
