# Deploys Qt6 runtime DLLs and platform plugins next to a Windows target
# using windeployqt in a POST_BUILD step, and provides a standalone `deploy`
# target that stages the executable with all runtime dependencies.

set(EASYPDF_WINDEPLOYQT_ARGS
    --no-translations
    --no-opengl-sw
    --no-compiler-runtime
    --no-system-d3d-compiler
    --no-system-dxc-compiler
    --no-svg
    --no-network
    --skip-plugin-types generic,iconengines,networkinformation,tls
    --exclude-plugins qsvg
    CACHE INTERNAL "Common windeployqt arguments for EasyPDF"
)

function(_easypdf_find_windeployqt out_var)
    get_target_property(_qmake_exe Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qmake_exe}" DIRECTORY)
    find_program(_windeployqt_exe
        NAMES windeployqt
        HINTS "${_qt_bin_dir}"
        NO_DEFAULT_PATH
    )
    set(${out_var} "${_windeployqt_exe}" PARENT_SCOPE)
endfunction()

function(easypdf_deploy_qt target)
    if(NOT WIN32)
        return()
    endif()

    _easypdf_find_windeployqt(WINDEPLOYQT_EXECUTABLE)

    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                ${EASYPDF_WINDEPLOYQT_ARGS}
                "$<TARGET_FILE:${target}>"
            COMMENT "Deploying Qt6 runtime dependencies for ${target}..."
        )
    else()
        message(WARNING "windeployqt not found; Qt6 DLLs will not be deployed automatically.")
    endif()
endfunction()

function(easypdf_add_deploy_target target deploy_dir)
    if(NOT WIN32)
        return()
    endif()

    _easypdf_find_windeployqt(WINDEPLOYQT_EXECUTABLE)

    set(_deploy_commands
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${deploy_dir}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${deploy_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${target}>" "${deploy_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:pdfium::pdfium>" "${deploy_dir}"
    )

    foreach(_dll IN LISTS EASYPDF_QPDF_RUNTIME_DLLS)
        list(APPEND _deploy_commands
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_dll}" "${deploy_dir}"
        )
    endforeach()

    foreach(_legal_file IN ITEMS LICENSE NOTICE)
        if(EXISTS "${CMAKE_SOURCE_DIR}/${_legal_file}")
            list(APPEND _deploy_commands
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_SOURCE_DIR}/${_legal_file}"
                    "${deploy_dir}/${_legal_file}"
            )
        endif()
    endforeach()

    if(DEFINED EASYPDF_PDFIUM_ROOT)
        if(EXISTS "${EASYPDF_PDFIUM_ROOT}/LICENSE")
            list(APPEND _deploy_commands
                COMMAND ${CMAKE_COMMAND} -E make_directory "${deploy_dir}/THIRD_PARTY_LICENSES/pdfium"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${EASYPDF_PDFIUM_ROOT}/LICENSE"
                    "${deploy_dir}/THIRD_PARTY_LICENSES/pdfium/LICENSE"
            )
        endif()
        if(EXISTS "${EASYPDF_PDFIUM_ROOT}/licenses")
            list(APPEND _deploy_commands
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${EASYPDF_PDFIUM_ROOT}/licenses"
                    "${deploy_dir}/THIRD_PARTY_LICENSES/pdfium/licenses"
            )
        endif()
    endif()

    if(WINDEPLOYQT_EXECUTABLE)
        list(APPEND _deploy_commands
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                $<$<NOT:$<CONFIG:Debug>>:--release>
                ${EASYPDF_WINDEPLOYQT_ARGS}
                "${deploy_dir}/$<TARGET_FILE_NAME:${target}>"
        )
    else()
        message(WARNING "windeployqt not found; `deploy` target will not copy Qt6 DLLs.")
    endif()

    add_custom_target(deploy
        DEPENDS ${target}
        ${_deploy_commands}
        COMMENT "Deploying ${target} ($<CONFIG>) to ${deploy_dir}..."
        VERBATIM
    )
endfunction()
