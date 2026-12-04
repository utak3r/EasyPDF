// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "core/DocumentSession.h"

#include <qpdf/QPDF.hh>

#include <cstdio>
#include <stdexcept>
#include <utility>

namespace easypdf::core {

DocumentSession::DocumentSession() = default;
DocumentSession::~DocumentSession() = default;

void DocumentSession::reset(std::filesystem::path filePath)
{
    m_qpdf.reset();
    m_filePath = std::move(filePath);
    m_pageCount = 0;
    m_pdfVersion = "unknown";
}

void DocumentSession::setMetadata(int pageCount, std::string pdfVersion)
{
    m_pageCount = pageCount;
    m_pdfVersion = std::move(pdfVersion);
}

bool DocumentSession::isOpen() const noexcept
{
    return !m_filePath.empty() && m_pageCount > 0;
}

const std::filesystem::path& DocumentSession::filePath() const noexcept
{
    return m_filePath;
}

int DocumentSession::pageCount() const noexcept
{
    return m_pageCount;
}

const std::string& DocumentSession::pdfVersion() const noexcept
{
    return m_pdfVersion;
}

QPDF& DocumentSession::qpdf()
{
    if (m_qpdf) {
        return *m_qpdf;
    }
    if (m_filePath.empty()) {
        throw std::runtime_error("Cannot open QPDF: no document path is set.");
    }

    auto instance = std::make_unique<QPDF>();
    const auto utf8Path = m_filePath.u8string();
    const std::string description(utf8Path.begin(), utf8Path.end());

#ifdef _WIN32
    std::FILE* fp = nullptr;
    if (_wfopen_s(&fp, m_filePath.c_str(), L"rb") != 0 || !fp) {
        throw std::runtime_error("Failed to open PDF file for QPDF.");
    }
#else
    std::FILE* fp = std::fopen(m_filePath.c_str(), "rb");
    if (!fp) {
        throw std::runtime_error("Failed to open PDF file for QPDF.");
    }
#endif

    // QPDF takes ownership of fp and closes it when close_file=true.
    instance->processFile(description.c_str(), fp, true);
    m_qpdf = std::move(instance);
    return *m_qpdf;
}

} // namespace easypdf::core
