find_package(Qt6 6.12 REQUIRED COMPONENTS Test)

get_target_property(_qt6_core_loc Qt6::Core IMPORTED_LOCATION_RELEASE)
if(NOT _qt6_core_loc)
    get_target_property(_qt6_core_loc Qt6::Core LOCATION)
endif()
get_filename_component(_qt6_bin_dir "${_qt6_core_loc}" DIRECTORY)
get_filename_component(_qt6_root_dir "${_qt6_bin_dir}" DIRECTORY)
set(_qt6_plugins_dir "${_qt6_root_dir}/plugins")

function(easypdf_add_test _name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS" ${ARGN})
    add_executable(${_name} ${ARG_SOURCES})
    target_include_directories(${_name} PRIVATE
        "${CMAKE_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(${_name} PRIVATE
        ${ARG_LIBS}
        Qt6::Test
    )
    set_target_properties(${_name} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    )
    if(MSVC)
        target_compile_definitions(${_name} PRIVATE
            NOMINMAX
            WIN32_LEAN_AND_MEAN
        )
        target_compile_options(${_name} PRIVATE
            /W4
            /utf-8
        )
    endif()
    add_dependencies(${_name} EasyPDF)
    add_test(NAME ${_name} COMMAND ${_name})
    set_tests_properties(${_name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_PLUGIN_PATH=${_qt6_plugins_dir}"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qt6_bin_dir}"
    )
endfunction()

# Unit tests
easypdf_add_test(test_page_tile_cache
    SOURCES
        test_page_tile_cache.cpp
        "${CMAKE_SOURCE_DIR}/src/render/PageTileCache.cpp"
    LIBS
        Qt6::Gui
)

easypdf_add_test(test_document_session
    SOURCES
        test_document_session.cpp
    LIBS
        EasyPDFCore
        qpdf::libqpdf
        Qt6::Core
)

easypdf_add_test(test_zoom_helpers
    SOURCES
        test_zoom_helpers.cpp
        "${CMAKE_SOURCE_DIR}/src/ui/ZoomHelpers.cpp"
    LIBS
        Qt6::Core
)

easypdf_add_test(test_app_settings
    SOURCES
        test_app_settings.cpp
        "${CMAKE_SOURCE_DIR}/src/ui/AppSettings.cpp"
    LIBS
        Qt6::Widgets
)

# Functional tests
easypdf_add_test(test_pdf_worker
    SOURCES
        test_pdf_worker.cpp
        "${CMAKE_SOURCE_DIR}/src/render/PdfWorker.h"
        "${CMAKE_SOURCE_DIR}/src/render/PdfWorker.cpp"
    LIBS
        Qt6::Gui
        pdfium::pdfium
)

easypdf_add_test(test_page_viewport
    SOURCES
        test_page_viewport.cpp
        "${CMAKE_SOURCE_DIR}/src/render/PageTileCache.cpp"
        "${CMAKE_SOURCE_DIR}/src/ui/PageViewport.h"
        "${CMAKE_SOURCE_DIR}/src/ui/PageViewport.cpp"
    LIBS
        Qt6::Widgets
)

easypdf_add_test(test_navigation_panel
    SOURCES
        test_navigation_panel.cpp
        "${CMAKE_SOURCE_DIR}/src/render/PageTileCache.cpp"
        "${CMAKE_SOURCE_DIR}/src/ui/NavigationPanel.h"
        "${CMAKE_SOURCE_DIR}/src/ui/NavigationPanel.cpp"
        "${CMAKE_SOURCE_DIR}/src/ui/SidePanel.h"
        "${CMAKE_SOURCE_DIR}/src/ui/SidePanel.cpp"
        "${CMAKE_SOURCE_DIR}/src/ui/ThumbnailDelegate.h"
        "${CMAKE_SOURCE_DIR}/src/ui/ThumbnailDelegate.cpp"
        "${CMAKE_SOURCE_DIR}/src/ui/ThumbnailListView.h"
        "${CMAKE_SOURCE_DIR}/src/ui/ThumbnailListView.cpp"
        "${CMAKE_SOURCE_DIR}/src/ui/ThumbnailModel.h"
        "${CMAKE_SOURCE_DIR}/src/ui/ThumbnailModel.cpp"
    LIBS
        Qt6::Widgets
)
