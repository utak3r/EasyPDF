// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QVector>

inline QByteArray buildMinimalPdf(bool includeToc = true)
{
    QByteArray out = "%PDF-1.4\n";
    QVector<qsizetype> offsets;
    offsets.append(0); // object 0 (free)

    auto addObj = [&](int objNum, const QByteArray& body) {
        Q_ASSERT(offsets.size() == objNum);
        offsets.append(out.size());
        out += QByteArray::number(objNum) + " 0 obj\n" + body + "\nendobj\n";
    };

    const QByteArray stream1 = "BT /F1 18 Tf 72 720 Td (Hello EasyPDF) Tj ET";
    const QByteArray stream2 = "BT /F1 18 Tf 72 720 Td (Second Page) Tj ET";

    if (includeToc) {
        addObj(1, "<< /Type /Catalog /Pages 2 0 R /Outlines 7 0 R >>");
    } else {
        addObj(1, "<< /Type /Catalog /Pages 2 0 R >>");
    }
    addObj(2, "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>");
    addObj(3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 5 0 R >> >> /Contents 6 0 R >>");
    addObj(4, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 5 0 R >> >> /Contents 10 0 R >>");
    addObj(5, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");
    addObj(6, "<< /Length " + QByteArray::number(stream1.size()) + " >>\nstream\n" + stream1 + "\nendstream");

    if (includeToc) {
        addObj(7, "<< /Type /Outlines /First 8 0 R /Last 9 0 R /Count 2 >>");
        addObj(8, "<< /Title (Chapter 1) /Parent 7 0 R /Next 9 0 R /Dest [3 0 R /Fit] >>");
        addObj(9, "<< /Title (Chapter 2) /Parent 7 0 R /Prev 8 0 R /Dest [4 0 R /Fit] >>");
        addObj(10, "<< /Length " + QByteArray::number(stream2.size()) + " >>\nstream\n" + stream2 + "\nendstream");
    } else {
        addObj(7, "<< >>");
        addObj(8, "<< >>");
        addObj(9, "<< >>");
        addObj(10, "<< /Length " + QByteArray::number(stream2.size()) + " >>\nstream\n" + stream2 + "\nendstream");
    }

    const qsizetype xrefPos = out.size();
    out += "xref\n0 " + QByteArray::number(offsets.size()) + "\n";
    out += "0000000000 65535 f \n";
    for (int i = 1; i < offsets.size(); ++i) {
        out += QByteArray::number(offsets[i]).rightJustified(10, '0') + " 00000 n \n";
    }
    out += "trailer\n<< /Size " + QByteArray::number(offsets.size()) + " /Root 1 0 R >>\n";
    out += "startxref\n" + QByteArray::number(xrefPos) + "\n%%EOF\n";
    return out;
}

inline bool writeTestPdf(const QString& path, bool includeToc = true)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray bytes = buildMinimalPdf(includeToc);
    return file.write(bytes) == bytes.size();
}
