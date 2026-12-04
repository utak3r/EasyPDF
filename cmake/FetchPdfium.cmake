# Downloads prebuilt PDFium binaries from bblanchon/pdfium-binaries
# and defines the imported target pdfium::pdfium.

include(DownloadFile)

set(PDFIUM_VERSION "8193"
    CACHE STRING "PDFium Chromium build version (bblanchon/pdfium-binaries tag chromium/<version>)"
)

set(PDFIUM_SHA256
    "7af887b8d1644395b5b2f536c67e58c8901e6cd5d3ae78b6d1aa94e6cb92017f"
    CACHE STRING "Expected SHA-256 hash of pdfium-win-x64.tgz (empty to skip)"
)

set(PDFIUM_URL
    "https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F${PDFIUM_VERSION}/pdfium-win-x64.tgz"
    CACHE STRING "URL to download PDFium binaries archive"
)

set(PDFIUM_DIR "${CMAKE_SOURCE_DIR}/third_party/pdfium"
    CACHE PATH "Base directory where PDFium binaries are extracted"
)

set(_pdfium_root "${PDFIUM_DIR}/chromium-${PDFIUM_VERSION}")
set(EASYPDF_PDFIUM_ROOT "${_pdfium_root}")

if(NOT EXISTS "${_pdfium_root}/include/fpdfview.h")
    set(_pdfium_archive "${CMAKE_BINARY_DIR}/downloads/pdfium-win-x64-chromium-${PDFIUM_VERSION}.tgz")
    file(MAKE_DIRECTORY "${_pdfium_root}")

    message(STATUS "Downloading PDFium (chromium/${PDFIUM_VERSION}) from ${PDFIUM_URL}...")
    easypdf_download_file("${PDFIUM_URL}" "${_pdfium_archive}" EXPECTED_SHA256 "${PDFIUM_SHA256}")

    message(STATUS "Extracting PDFium binaries into ${_pdfium_root}...")
    file(ARCHIVE_EXTRACT
        INPUT "${_pdfium_archive}"
        DESTINATION "${_pdfium_root}"
    )

    if(NOT EXISTS "${_pdfium_root}/include/fpdfview.h")
        message(FATAL_ERROR "PDFium extraction succeeded, but ${_pdfium_root}/include/fpdfview.h was not found.")
    endif()
else()
    message(STATUS "Using existing PDFium binaries in ${_pdfium_root}")
endif()

find_library(PDFIUM_IMPLIB
    NAMES pdfium.dll.lib pdfium
    PATHS "${_pdfium_root}/lib"
    NO_DEFAULT_PATH
    NO_CACHE
    REQUIRED
)

find_file(PDFIUM_DLL
    NAMES pdfium.dll
    PATHS "${_pdfium_root}/bin" "${_pdfium_root}/lib"
    NO_DEFAULT_PATH
    NO_CACHE
    REQUIRED
)

if(NOT TARGET pdfium::pdfium)
    add_library(pdfium::pdfium SHARED IMPORTED GLOBAL)
    set_target_properties(pdfium::pdfium PROPERTIES
        IMPORTED_IMPLIB "${PDFIUM_IMPLIB}"
        IMPORTED_LOCATION "${PDFIUM_DLL}"
        INTERFACE_INCLUDE_DIRECTORIES "${_pdfium_root}/include"
    )
endif()
