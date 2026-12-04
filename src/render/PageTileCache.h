// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QImage>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <list>
#include <optional>
#include <unordered_map>

struct PageCacheKey {
    int pageIndex = 0;
    int scaleMilli = 0; // scale * 1000
    int dprCenti = 0;   // devicePixelRatio * 100

    static PageCacheKey make(int pageIndex, double scale, double dpr) noexcept
    {
        return PageCacheKey{
            pageIndex,
            static_cast<int>(std::lround(scale * 1000.0)),
            static_cast<int>(std::lround(dpr * 100.0)),
        };
    }

    bool operator==(const PageCacheKey& other) const noexcept = default;
};

struct PageCacheKeyHash {
    std::size_t operator()(const PageCacheKey& k) const noexcept
    {
        std::size_t h = std::hash<int>{}(k.pageIndex);
        h ^= std::hash<int>{}(k.scaleMilli) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
        h ^= std::hash<int>{}(k.dprCenti) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
        return h;
    }
};

class PageTileCache final {
public:
    static constexpr std::size_t kDefaultMaxBytes = 256ULL * 1024 * 1024; // 256 MB

    explicit PageTileCache(std::size_t maxBytes = kDefaultMaxBytes) noexcept;

    std::optional<QImage> get(const PageCacheKey& key);
    bool contains(const PageCacheKey& key) const noexcept;
    void insert(const PageCacheKey& key, const QImage& image);
    void clear() noexcept;

    std::size_t usedBytes() const noexcept { return m_usedBytes; }
    std::size_t maxBytes() const noexcept { return m_maxBytes; }

private:
    struct Entry {
        PageCacheKey key;
        QImage image;
        std::size_t bytes = 0;
    };

    void evictIfNeeded();

    std::size_t m_maxBytes = kDefaultMaxBytes;
    std::size_t m_usedBytes = 0;
    std::list<Entry> m_lru; // front = most recently used, back = least recently used
    std::unordered_map<PageCacheKey, std::list<Entry>::iterator, PageCacheKeyHash> m_index;
};
