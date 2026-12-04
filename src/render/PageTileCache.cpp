// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "render/PageTileCache.h"

PageTileCache::PageTileCache(std::size_t maxBytes) noexcept
    : m_maxBytes(maxBytes)
{
}

std::optional<QImage> PageTileCache::get(const PageCacheKey& key)
{
    const auto it = m_index.find(key);
    if (it == m_index.end()) {
        return std::nullopt;
    }
    m_lru.splice(m_lru.begin(), m_lru, it->second);
    return it->second->image;
}

bool PageTileCache::contains(const PageCacheKey& key) const noexcept
{
    return m_index.contains(key);
}

void PageTileCache::insert(const PageCacheKey& key, const QImage& image)
{
    if (image.isNull()) {
        return;
    }

    const std::size_t bytes = static_cast<std::size_t>(image.sizeInBytes());
    if (bytes > m_maxBytes) {
        return;
    }

    if (const auto it = m_index.find(key); it != m_index.end()) {
        m_usedBytes -= it->second->bytes;
        it->second->image = image;
        it->second->bytes = bytes;
        m_usedBytes += bytes;
        m_lru.splice(m_lru.begin(), m_lru, it->second);
    } else {
        m_lru.push_front(Entry{key, image, bytes});
        m_index.emplace(key, m_lru.begin());
        m_usedBytes += bytes;
    }

    evictIfNeeded();
}

void PageTileCache::clear() noexcept
{
    m_index.clear();
    m_lru.clear();
    m_usedBytes = 0;
}

void PageTileCache::evictIfNeeded()
{
    while (m_usedBytes > m_maxBytes && !m_lru.empty()) {
        const Entry& oldest = m_lru.back();
        m_usedBytes -= oldest.bytes;
        m_index.erase(oldest.key);
        m_lru.pop_back();
    }
}
