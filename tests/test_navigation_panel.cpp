// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "render/PageTileCache.h"
#include "ui/NavigationPanel.h"

#include <QSignalSpy>
#include <QTabWidget>
#include <QTreeWidget>
#include <QtTest>

class TestNavigationPanel final : public QObject {
    Q_OBJECT

private slots:
    void switchesTabBasedOnTocPresence()
    {
        PageTileCache cache;
        NavigationPanel panel(&cache);
        panel.setDocumentPages({QSizeF(612, 792), QSizeF(612, 792)});

        auto* tabs = panel.findChild<QTabWidget*>();
        QVERIFY(tabs != nullptr);

        // No TOC -> Pages tab (index 0)
        panel.setDocumentToc({});
        QCOMPARE(tabs->currentIndex(), 0);

        // With TOC -> Contents tab (index 1)
        TocItem item;
        item.title = QStringLiteral("Intro");
        item.pageIndex = 1;
        panel.setDocumentToc({item});
        QCOMPARE(tabs->currentIndex(), 1);

        auto* tree = panel.findChild<QTreeWidget*>();
        QVERIFY(tree != nullptr);
        QCOMPARE(tree->topLevelItemCount(), 1);

        QSignalSpy pageSpy(&panel, &NavigationPanel::pageSelected);
        emit tree->itemClicked(tree->topLevelItem(0), 0);
        QCOMPARE(pageSpy.count(), 1);
        QCOMPARE(pageSpy.takeFirst()[0].toInt(), 1);
    }
};

QTEST_MAIN(TestNavigationPanel)
#include "test_navigation_panel.moc"
