cmake_minimum_required(VERSION 3.24)

project(EasyPDF VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Qt 6 (Core, Gui, Widgets only for fast startup)
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Widgets)

# PDFium (auto-downloaded into third_party/pdfium)
include(FetchPdfium)

# QPDF (uses vcpkg if configured, otherwise auto-downloads official MSVC x64 binaries)
include(FetchQpdf)

# Core library (pure C++20, no Qt dependency)
add_library(EasyPDFCore STATIC
    src/core/DocumentSession.h
    src/core/DocumentSession.cpp
)

target_include_directories(EasyPDFCore PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_link_libraries(EasyPDFCore PRIVATE
    qpdf::libqpdf
)

# Application target
add_executable(EasyPDF WIN32
    src/main.cpp
    src/render/PageTileCache.h
    src/render/PageTileCache.cpp
    src/render/PdfTypes.h
    src/render/PdfWorker.h
    src/render/PdfWorker.cpp
    src/ui/AppSettings.h
    src/ui/AppSettings.cpp
    src/ui/DocumentView.h
    src/ui/DocumentView.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
    src/ui/NavigationPanel.h
    src/ui/NavigationPanel.cpp
    src/ui/PageViewport.h
    src/ui/PageViewport.cpp
    src/ui/SidePanel.h
    src/ui/SidePanel.cpp
    src/ui/ThumbnailDelegate.h
    src/ui/ThumbnailDelegate.cpp
    src/ui/ThumbnailListView.h
    src/ui/ThumbnailListView.cpp
    src/ui/ThumbnailModel.h
    src/ui/ThumbnailModel.cpp
    src/ui/ToolsPanel.h
    src/ui/ToolsPanel.cpp
    src/ui/UiLayoutOptions.h
    src/ui/ViewerStatusBar.h
    src/ui/ViewerStatusBar.cpp
    src/ui/ZoomHelpers.h
    src/ui/ZoomHelpers.cpp
    resources/resources.qrc
    resources/EasyPDF.rc
)

target_link_libraries(EasyPDF PRIVATE
    EasyPDFCore
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    pdfium::pdfium
)

if(MSVC)
    foreach(_target IN ITEMS EasyPDFCore EasyPDF)
        target_compile_definitions(${_target} PRIVATE
            NOMINMAX
            WIN32_LEAN_AND_MEAN
        )
        target_compile_options(${_target} PRIVATE
            /W4
            /utf-8
            $<$<CONFIG:Release>:/O2 /GL>
        )
    endforeach()
    target_link_options(EasyPDF PRIVATE
        $<$<CONFIG:Release>:/LTCG>
    )
    if(EASYPDF_QPDF_IS_PREBUILT)
        add_custom_command(TARGET EasyPDF PRE_BUILD
            COMMAND $<$<CONFIG:Debug>:${CMAKE_COMMAND}> $<$<CONFIG:Debug>:-E> $<$<CONFIG:Debug>:echo>
                "$<$<CONFIG:Debug>:ERROR: Debug (/MDd) is incompatible with prebuilt Release QPDF (/MD). Use RelWithDebInfo/Release or vcpkg for Debug.>"
            COMMAND $<$<CONFIG:Debug>:${CMAKE_COMMAND}> $<$<CONFIG:Debug>:-E> $<$<CONFIG:Debug>:false>
        )
    endif()
endif()

# Copy pdfium.dll next to the executable
add_custom_command(TARGET EasyPDF POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:pdfium::pdfium>"
        "$<TARGET_FILE_DIR:EasyPDF>"
    COMMENT "Copying pdfium.dll to output directory..."
)

# Copy QPDF runtime DLLs when using prebuilt binaries
foreach(_dll IN LISTS EASYPDF_QPDF_RUNTIME_DLLS)
    add_custom_command(TARGET EasyPDF POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_dll}"
            "$<TARGET_FILE_DIR:EasyPDF>"
    )
endforeach()

# Deploy Qt6 runtime DLLs
include(DeployQt)
easypdf_deploy_qt(EasyPDF)

# Standalone deployment target (stages EasyPDF.exe + all runtime DLLs/plugins)
set(EASYPDF_DEPLOY_DIR "${CMAKE_SOURCE_DIR}/deploy" CACHE PATH "Output directory for the deploy target")
easypdf_add_deploy_target(EasyPDF "${EASYPDF_DEPLOY_DIR}")

# Tests (QTest + CTest)
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
