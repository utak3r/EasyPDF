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

// Builds a 1-page (612x792) PDF with:
//   - Direct 2x2 raw RGB image /Im1 placed at PDF coords (50, 600), size 100x80
//   - Form XObject /Fm1 shifted by (200, 500) containing a JPEG (/DCTDecode)
//     image /Im2 at form-local (10, 20), size 120x90
inline QByteArray buildImageTestPdf(const QByteArray& jpegBytes, int jpegWidth, int jpegHeight)
{
    QByteArray out = "%PDF-1.4\n";
    QVector<qsizetype> offsets;
    offsets.append(0);

    auto addObj = [&](int objNum, const QByteArray& body) {
        Q_ASSERT(offsets.size() == objNum);
        offsets.append(out.size());
        out += QByteArray::number(objNum) + " 0 obj\n" + body + "\nendobj\n";
    };

    // 2x2 RGB pixels: red, green, blue, white
    const QByteArray rawRgb = QByteArray::fromHex("FF000000FF000000FFFFFFFF");
    const QByteArray pageStream =
        "q 100 0 0 80 50 600 cm /Im1 Do Q\n"
        "q 1 0 0 1 200 500 cm /Fm1 Do Q\n";
    const QByteArray formStream = "q 120 0 0 90 10 20 cm /Im2 Do Q\n";

    addObj(1, "<< /Type /Catalog /Pages 2 0 R >>");
    addObj(2, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
    addObj(3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /XObject << /Im1 4 0 R /Fm1 5 0 R >> >> /Contents 7 0 R >>");
    addObj(4, "<< /Type /XObject /Subtype /Image /Width 2 /Height 2 "
              "/ColorSpace /DeviceRGB /BitsPerComponent 8 /Length "
              + QByteArray::number(rawRgb.size()) + " >>\nstream\n" + rawRgb + "\nendstream");
    addObj(5, "<< /Type /XObject /Subtype /Form /BBox [0 0 200 200] "
              "/Resources << /XObject << /Im2 6 0 R >> >> /Length "
              + QByteArray::number(formStream.size()) + " >>\nstream\n" + formStream + "\nendstream");
    addObj(6, "<< /Type /XObject /Subtype /Image /Width " + QByteArray::number(jpegWidth)
              + " /Height " + QByteArray::number(jpegHeight)
              + " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode /Length "
              + QByteArray::number(jpegBytes.size()) + " >>\nstream\n" + jpegBytes + "\nendstream");
    addObj(7, "<< /Length " + QByteArray::number(pageStream.size()) + " >>\nstream\n"
              + pageStream + "\nendstream");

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
