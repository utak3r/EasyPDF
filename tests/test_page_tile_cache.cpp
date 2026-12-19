// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "render/PageTileCache.h"

#include <QImage>
#include <QtTest>

class TestPageTileCache final : public QObject {
    Q_OBJECT

private slots:
    void insertGetContainsAndClear()
    {
        PageTileCache cache(1024 * 1024);
        const PageCacheKey key = PageCacheKey::make(0, 1.0, 1.0);

        QVERIFY(!cache.contains(key));
        QVERIFY(!cache.get(key).has_value());
        QCOMPARE(cache.usedBytes(), std::size_t{0});

        QImage img(10, 10, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::red);
        cache.insert(key, img);

        QVERIFY(cache.contains(key));
        QVERIFY(cache.get(key).has_value());
        QCOMPARE(cache.usedBytes(), static_cast<std::size_t>(img.sizeInBytes()));

        cache.clear();
        QVERIFY(!cache.contains(key));
        QCOMPARE(cache.usedBytes(), std::size_t{0});
    }

    void rejectsNullAndOversizeImages()
    {
        PageTileCache cache(100);
        const PageCacheKey key = PageCacheKey::make(0, 1.0, 1.0);

        cache.insert(key, QImage());
        QVERIFY(!cache.contains(key));
        QCOMPARE(cache.usedBytes(), std::size_t{0});

        QImage tooBig(10, 10, QImage::Format_ARGB32_Premultiplied); // 400 bytes > 100
        cache.insert(key, tooBig);
        QVERIFY(!cache.contains(key));
        QCOMPARE(cache.usedBytes(), std::size_t{0});
    }

    void evictsLeastRecentlyUsed()
    {
        QImage img(10, 10, QImage::Format_ARGB32_Premultiplied); // 400 bytes
        const std::size_t oneBytes = static_cast<std::size_t>(img.sizeInBytes());
        PageTileCache cache(oneBytes * 2);

        const PageCacheKey k0 = PageCacheKey::make(0, 1.0, 1.0);
        const PageCacheKey k1 = PageCacheKey::make(1, 1.0, 1.0);
        const PageCacheKey k2 = PageCacheKey::make(2, 1.0, 1.0);

        cache.insert(k0, img);
        cache.insert(k1, img);
        QVERIFY(cache.get(k0).has_value()); // k0 becomes MRU, k1 becomes LRU

        cache.insert(k2, img); // should evict k1
        QVERIFY(cache.contains(k0));
        QVERIFY(!cache.contains(k1));
        QVERIFY(cache.contains(k2));
        QCOMPARE(cache.usedBytes(), oneBytes * 2);
    }

    void overwriteUpdatesAccounting()
    {
        PageTileCache cache(1024 * 1024);
        const PageCacheKey key = PageCacheKey::make(0, 1.0, 1.0);

        QImage small(5, 5, QImage::Format_ARGB32_Premultiplied);
        QImage large(20, 20, QImage::Format_ARGB32_Premultiplied);

        cache.insert(key, small);
        QCOMPARE(cache.usedBytes(), static_cast<std::size_t>(small.sizeInBytes()));

        cache.insert(key, large);
        QCOMPARE(cache.usedBytes(), static_cast<std::size_t>(large.sizeInBytes()));
    }
};

QTEST_GUILESS_MAIN(TestPageTileCache)
#include "test_page_tile_cache.moc"
