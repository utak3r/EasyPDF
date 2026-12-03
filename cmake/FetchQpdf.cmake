# Finds QPDF via vcpkg/system package if available, otherwise downloads
# the official prebuilt MSVC x64 release into third_party/qpdf and
# defines the imported target qpdf::libqpdf.

find_package(qpdf CONFIG QUIET)
if(qpdf_FOUND)
    message(STATUS "Using installed QPDF package")
    set(EASYPDF_QPDF_IS_PREBUILT FALSE CACHE INTERNAL "Whether QPDF is using prebuilt Release binaries")
    set(EASYPDF_QPDF_RUNTIME_DLLS "" CACHE INTERNAL "Runtime DLLs for prebuilt QPDF")
    return()
endif()

if(MSVC)
    if(NOT CMAKE_CONFIGURATION_TYPES AND CMAKE_BUILD_TYPE STREQUAL "Debug")
        message(FATAL_ERROR
            "Debug build (/MDd) is ABI-incompatible with prebuilt Release QPDF (/MD) and will crash across the C++ DLL boundary.\n"
            "Use RelWithDebInfo or Release, or configure with the vcpkg toolchain for Debug builds."
        )
    endif()
    if(CMAKE_CONFIGURATION_TYPES)
        list(REMOVE_ITEM CMAKE_CONFIGURATION_TYPES Debug)
        set(CMAKE_CONFIGURATION_TYPES "${CMAKE_CONFIGURATION_TYPES}" CACHE STRING
            "Available build configurations (Debug disabled for prebuilt Release QPDF)" FORCE)
        message(STATUS "Prebuilt QPDF uses the Release MSVC CRT (/MD); removed Debug from CMAKE_CONFIGURATION_TYPES (use RelWithDebInfo/Release or vcpkg for Debug).")
    endif()
endif()

set(EASYPDF_QPDF_IS_PREBUILT TRUE CACHE INTERNAL "Whether QPDF is using prebuilt Release binaries")

include(DownloadFile)

set(QPDF_VERSION "12.4.2" CACHE STRING "QPDF release version to download")
set(QPDF_SHA256
    "db87077e683630c1217e0e8f9a20a9749d952ab676e881c3689187763a5de25d"
    CACHE STRING "Expected SHA-256 hash of qpdf-msvc64.zip (empty to skip)"
)
set(QPDF_URL
    "https://github.com/qpdf/qpdf/releases/download/v${QPDF_VERSION}/qpdf-${QPDF_VERSION}-msvc64.zip"
    CACHE STRING "URL to download prebuilt QPDF MSVC x64 archive"
)
set(QPDF_DIR "${CMAKE_SOURCE_DIR}/third_party/qpdf"
    CACHE PATH "Directory where QPDF binaries are extracted"
)

set(_qpdf_root "${QPDF_DIR}/qpdf-${QPDF_VERSION}-msvc64")

if(NOT EXISTS "${_qpdf_root}/include/qpdf/QPDF.hh")
    set(_qpdf_archive "${CMAKE_BINARY_DIR}/downloads/qpdf-${QPDF_VERSION}-msvc64.zip")
    file(MAKE_DIRECTORY "${QPDF_DIR}")

    message(STATUS "Downloading QPDF ${QPDF_VERSION} (msvc64) from ${QPDF_URL}...")
    easypdf_download_file("${QPDF_URL}" "${_qpdf_archive}" EXPECTED_SHA256 "${QPDF_SHA256}")

    message(STATUS "Extracting QPDF into ${QPDF_DIR}...")
    file(ARCHIVE_EXTRACT
        INPUT "${_qpdf_archive}"
        DESTINATION "${QPDF_DIR}"
    )

    if(NOT EXISTS "${_qpdf_root}/include/qpdf/QPDF.hh")
        # Fallback if the archive extracted without the top-level versioned folder
        if(EXISTS "${QPDF_DIR}/include/qpdf/QPDF.hh")
            set(_qpdf_root "${QPDF_DIR}")
        else()
            message(FATAL_ERROR "QPDF extraction succeeded, but include/qpdf/QPDF.hh was not found under ${QPDF_DIR}.")
        endif()
    endif()
else()
    message(STATUS "Using existing QPDF binaries in ${_qpdf_root}")
endif()

find_library(QPDF_IMPLIB
    NAMES qpdf libqpdf
    PATHS "${_qpdf_root}/lib"
    NO_DEFAULT_PATH
    REQUIRED
)

file(GLOB _qpdf_dlls "${_qpdf_root}/bin/*.dll")
if(NOT _qpdf_dlls)
    message(FATAL_ERROR "No QPDF runtime DLLs found in ${_qpdf_root}/bin")
endif()

find_file(QPDF_MAIN_DLL
    NAMES qpdf30.dll qpdf29.dll qpdf.dll
    PATHS "${_qpdf_root}/bin"
    NO_DEFAULT_PATH
)
if(NOT QPDF_MAIN_DLL)
    list(GET _qpdf_dlls 0 QPDF_MAIN_DLL)
endif()

set(EASYPDF_QPDF_RUNTIME_DLLS "${_qpdf_dlls}" CACHE INTERNAL "Runtime DLLs for prebuilt QPDF")

if(NOT TARGET qpdf::libqpdf)
    add_library(qpdf::libqpdf SHARED IMPORTED GLOBAL)
    set_target_properties(qpdf::libqpdf PROPERTIES
        IMPORTED_IMPLIB "${QPDF_IMPLIB}"
        IMPORTED_LOCATION "${QPDF_MAIN_DLL}"
        INTERFACE_INCLUDE_DIRECTORIES "${_qpdf_root}/include"
    )
endif()
