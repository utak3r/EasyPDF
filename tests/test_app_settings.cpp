// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "ui/AppSettings.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QWidget>
#include <QtTest>

class TestAppSettings final : public QObject {
    Q_OBJECT

private slots:
    void roundTripsPanelStateAndGeometry()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString iniPath = tempDir.filePath(QStringLiteral("settings.ini"));

        QWidget savedWin;
        savedWin.resize(900, 700);
        UiLayoutOptions saveOpts;
        saveOpts.showNavigationPanel = false;
        saveOpts.showToolsPanel = true;
        saveOpts.navigationPanelWidth = 240;
        saveOpts.toolsPanelWidth = 300;
        saveWindowSettings(&savedWin, saveOpts, iniPath);

        QWidget loadedWin;
        loadedWin.resize(800, 600);
        UiLayoutOptions loadOpts;
        loadWindowSettings(&loadedWin, loadOpts, iniPath);

        QCOMPARE(loadOpts.showNavigationPanel, false);
        QCOMPARE(loadOpts.showToolsPanel, true);
        QCOMPARE(loadOpts.navigationPanelWidth, 240);
        QCOMPARE(loadOpts.toolsPanelWidth, 300);
    }

    void clampsAndScalesCorruptedPanelWidths()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString iniPath = tempDir.filePath(QStringLiteral("corrupt.ini"));

        {
            QSettings s(iniPath, QSettings::IniFormat);
            s.setValue(QStringLiteral("panels/navigationVisible"), true);
            s.setValue(QStringLiteral("panels/toolsVisible"), true);
            s.setValue(QStringLiteral("panels/navigationWidth"), 9999);
            s.setValue(QStringLiteral("panels/toolsWidth"), 9999);
            s.sync();
        }

        QWidget win;
        win.resize(1000, 700);
        UiLayoutOptions opts;
        loadWindowSettings(&win, opts, iniPath);

        QVERIFY(opts.navigationPanelWidth >= 1);
        QVERIFY(opts.toolsPanelWidth >= 1);
        QVERIFY(opts.navigationPanelWidth + opts.toolsPanelWidth <= 800);
    }
};

QTEST_MAIN(TestAppSettings)
#include "test_app_settings.moc"
