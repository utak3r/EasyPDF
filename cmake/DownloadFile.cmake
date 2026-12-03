# Helper to download a file with TLS and optional SHA-256 verification.
# Uses CMake's file(DOWNLOAD) first, and falls back to curl with SSL_CERT_FILE
# when running behind an HTTPS proxy on Windows (Schannel revocation check).

function(easypdf_download_file url destination)
    cmake_parse_arguments(ARG "" "EXPECTED_SHA256" "" ${ARGN})

    get_filename_component(_dest_dir "${destination}" DIRECTORY)
    file(MAKE_DIRECTORY "${_dest_dir}")

    set(_downloaded FALSE)

    file(DOWNLOAD
        "${url}"
        "${destination}"
        SHOW_PROGRESS
        STATUS _download_status
        TLS_VERIFY ON
    )
    list(GET _download_status 0 _code)
    list(GET _download_status 1 _msg)

    if(_code EQUAL 0)
        set(_downloaded TRUE)
    else()
        file(REMOVE "${destination}")

        if(WIN32 AND _code EQUAL 60 AND DEFINED ENV{SSL_CERT_FILE} AND EXISTS "$ENV{SSL_CERT_FILE}")
            find_program(_curl_exe NAMES curl.exe curl)
            if(_curl_exe)
                message(STATUS "CMake TLS download hit Schannel revocation error; retrying with curl and SSL_CERT_FILE...")
                execute_process(
                    COMMAND "${_curl_exe}" -fL
                        --cacert "$ENV{SSL_CERT_FILE}"
                        --ssl-no-revoke
                        -o "${destination}"
                        "${url}"
                    RESULT_VARIABLE _curl_res
                )
                if(_curl_res EQUAL 0 AND EXISTS "${destination}")
                    set(_downloaded TRUE)
                else()
                    file(REMOVE "${destination}")
                endif()
            endif()
        endif()
    endif()

    if(NOT _downloaded)
        message(FATAL_ERROR "Failed to download ${url}: ${_msg} (code ${_code})")
    endif()

    if(ARG_EXPECTED_SHA256)
        file(SHA256 "${destination}" _actual_sha256)
        string(TOLOWER "${ARG_EXPECTED_SHA256}" _expected_lower)
        string(TOLOWER "${_actual_sha256}" _actual_lower)
        if(NOT _actual_lower STREQUAL _expected_lower)
            file(REMOVE "${destination}")
            message(FATAL_ERROR
                "SHA-256 mismatch for ${url}:\n"
                "  expected: ${_expected_lower}\n"
                "  actual:   ${_actual_lower}"
            )
        endif()
        message(STATUS "Verified SHA-256 for ${destination}")
    endif()
endfunction()
