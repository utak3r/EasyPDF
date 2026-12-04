// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("EasyPDF"));
    QApplication::setApplicationVersion(QStringLiteral("0.1.0"));

    QIcon appIcon;
    for (const int size : {16, 24, 32, 48, 64, 128, 256}) {
        appIcon.addFile(QStringLiteral(":/icons/EasyPDF_%1.png").arg(size), QSize(size, size));
    }
    app.setWindowIcon(appIcon);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Fast Qt6 + PDFium + QPDF viewer"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("PDF file to open."));
    parser.process(app);

    MainWindow window;
    window.show();

    const QStringList args = parser.positionalArguments();
    if (!args.isEmpty()) {
        window.openPdf(args.first());
    }

    return app.exec();
}
