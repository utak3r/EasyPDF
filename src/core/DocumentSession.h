// Copyright 2026 Piotr 'utak3r' Borys <piotr.borys@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <filesystem>
#include <memory>
#include <string>

class QPDF;

namespace easypdf::core {

// Holds document metadata and opens QPDF lazily on first write/inspection
// request.
class DocumentSession final {
public:
  DocumentSession();
  ~DocumentSession();

  DocumentSession(const DocumentSession &) = delete;
  DocumentSession &operator=(const DocumentSession &) = delete;

  void reset(std::filesystem::path filePath);
  void setMetadata(int pageCount, std::string pdfVersion);

  bool isOpen() const noexcept;
  const std::filesystem::path &filePath() const noexcept;
  int pageCount() const noexcept;
  const std::string &pdfVersion() const noexcept;

  // Lazily initializes and returns the underlying QPDF handle for
  // write/extraction ops. Throws std::runtime_error if no file is set or QPDF
  // fails to open it.
  QPDF &qpdf();

private:
  std::filesystem::path m_filePath;
  int m_pageCount = 0;
  std::string m_pdfVersion = "unknown";
  std::unique_ptr<QPDF> m_qpdf;
};

} // namespace easypdf::core
