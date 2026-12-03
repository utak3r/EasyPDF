# Deploys Qt6 runtime DLLs and platform plugins next to a Windows target
# using windeployqt in a POST_BUILD step.

function(easypdf_deploy_qt target)
    if(NOT WIN32)
        return()
    endif()

    get_target_property(_qmake_exe Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qmake_exe}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt
        HINTS "${_qt_bin_dir}"
        NO_DEFAULT_PATH
    )

    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                --no-translations
                --no-opengl-sw
                --no-compiler-runtime
                --no-system-d3d-compiler
                --no-system-dxc-compiler
                --no-svg
                --no-network
                --skip-plugin-types generic,iconengines,networkinformation,tls
                --exclude-plugins qsvg
                "$<TARGET_FILE:${target}>"
            COMMENT "Deploying Qt6 runtime dependencies for ${target}..."
        )
    else()
        message(WARNING "windeployqt not found in ${_qt_bin_dir}; Qt6 DLLs will not be deployed automatically.")
    endif()
endfunction()
