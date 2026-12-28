# Block editor UI (frontend/, scratch-blocks + React), shipped as files next to the
# application: index.html (everything inlined) and media/ (scratch-blocks icons).
#
#   emb_bundle_frontend(<target>)   copies the frontend next to <target> and installs it
#
# Where the frontend comes from, in order:
#   1. EMBOITE_FRONTEND_DIST: a folder that already holds index.html (prebuilt);
#   2. pnpm found (Node.js installed): built from frontend/ during the build;
#   3. frontend/dist already in the source tree (the Windows installer ships it prebuilt);
#   4. otherwise the prebuilt archive published with the release of this version is downloaded,
#      so building from source does not require Node.js. It is checked against EMBOITE_FRONTEND_SHA256,
#      or else against the SHA256SUMS.txt published with the same release (audit #176). That list
#      catches a damaged or swapped download, not a release replaced as a whole: for that, check the
#      release's attestations (gh attestation verify) or take the hash from a channel you trust.
#      EMBOITE_FRONTEND_SHA256 stays in the cache: clear it when the version changes.
include_guard(GLOBAL)

set(EMBOITE_FRONTEND_DIST "" CACHE PATH "Prebuilt frontend folder (with index.html); empty = build it or download it")
set(EMBOITE_FRONTEND_URL "" CACHE STRING "Prebuilt frontend archive used when Node.js is not installed; empty = the one of this version's release")
set(EMBOITE_FRONTEND_SHA256 "" CACHE STRING "SHA-256 of the archive at EMBOITE_FRONTEND_URL; empty = read from the release's SHA256SUMS.txt")

# Stops the configuration when the prebuilt archive cannot be used, with what to do instead.
function(_emb_frontend_fail reason)
    message(FATAL_ERROR
        "Éditeur de blocs : Node.js (pnpm) introuvable et l'archive préconstruite n'a pas pu être utilisée.\n"
        "Block editor: Node.js (pnpm) not found and the prebuilt archive could not be used.\n"
        "  ${reason}\n"
        "  (une version pas encore publiée, comme sur dev, n'a pas d'archive /\n"
        "   a version not released yet, as on dev, has no archive)\n"
        "  - installe/install Node.js 20.19+ (ou/or 22.13+) and pnpm (corepack enable)\n"
        "  - ou/or -DEMBOITE_FRONTEND_DIST=<folder with index.html>\n"
        "  - ou/or -DEMBOITE_BUILD_WEBVIEW=OFF")
endfunction()

# SHA-256 the archive must have: EMBOITE_FRONTEND_SHA256, or its line in the release's SHA256SUMS.txt.
function(_emb_frontend_expected_hash out)
    if(EMBOITE_FRONTEND_SHA256)
        string(TOLOWER "${EMBOITE_FRONTEND_SHA256}" hash)
        set(reason "EMBOITE_FRONTEND_SHA256 is not a SHA-256 (64 hexadecimal digits)")
    else()
        # Cut at the last "/" as text: get_filename_component would turn "https://" into "https:/".
        string(REGEX REPLACE "/[^/]*$" "" release_url "${EMBOITE_FRONTEND_URL}")
        string(REGEX REPLACE "^.*/" "" archive_name "${EMBOITE_FRONTEND_URL}")
        set(sums "${CMAKE_BINARY_DIR}/frontend-SHA256SUMS.txt")
        file(DOWNLOAD "${release_url}/SHA256SUMS.txt" "${sums}" STATUS status TLS_VERIFY ON
             INACTIVITY_TIMEOUT 60 TIMEOUT 600)
        list(GET status 0 code)
        list(GET status 1 reason)
        set(hash "")
        if(code EQUAL 0)
            set(reason "${archive_name} is not listed in ${release_url}/SHA256SUMS.txt")
            # "<hash>  <name>" or "<hash> *<name>" (sha256sum); the name is compared as text, not as a pattern.
            file(STRINGS "${sums}" lines)
            foreach(line IN LISTS lines)
                string(REGEX REPLACE "\r$" "" line "${line}")
                if(line MATCHES "^([0-9a-fA-F]+) [ *](.+)$" AND CMAKE_MATCH_2 STREQUAL archive_name)
                    string(TOLOWER "${CMAKE_MATCH_1}" hash)
                    break()
                endif()
            endforeach()
        else()
            set(reason "${release_url}/SHA256SUMS.txt: ${reason}")
        endif()
        file(REMOVE "${sums}")
    endif()
    string(LENGTH "${hash}" length)
    if(NOT length EQUAL 64 OR NOT hash MATCHES "^[0-9a-f]+$")
        _emb_frontend_fail("no valid SHA-256 for the archive (${reason}); or give it with -DEMBOITE_FRONTEND_SHA256=<hash>")
    endif()
    set(${out} "${hash}" PARENT_SCOPE)
endfunction()

set(_emb_frontend_source "${PROJECT_SOURCE_DIR}/frontend")
set(_emb_frontend_output "${CMAKE_BINARY_DIR}/frontend-dist")

if(EMBOITE_FRONTEND_DIST)
    if(NOT EXISTS "${EMBOITE_FRONTEND_DIST}/index.html")
        message(FATAL_ERROR "EMBOITE_FRONTEND_DIST=${EMBOITE_FRONTEND_DIST} does not contain index.html")
    endif()
    set(_emb_frontend_output "${EMBOITE_FRONTEND_DIST}")
    add_custom_target(emb_frontend)
    message(STATUS "Frontend: prebuilt (${EMBOITE_FRONTEND_DIST})")
else()
    find_program(EMBOITE_PNPM NAMES pnpm pnpm.cmd)
    if(EMBOITE_PNPM)
        # pnpm is a .cmd script on Windows: Visual Studio runs custom commands from a .bat file,
        # where calling a .cmd without "call" ends the script after the first command.
        if(WIN32)
            set(_emb_pnpm cmd /c "${EMBOITE_PNPM}")
        else()
            set(_emb_pnpm "${EMBOITE_PNPM}")
        endif()
        file(GLOB_RECURSE _emb_frontend_inputs CONFIGURE_DEPENDS
            "${_emb_frontend_source}/src/*"
            "${PROJECT_SOURCE_DIR}/blocks/catalog/*.json"
            "${PROJECT_SOURCE_DIR}/resources/boards/*.json")
        add_custom_command(
            OUTPUT "${_emb_frontend_output}/index.html"
            COMMAND ${_emb_pnpm} install --frozen-lockfile
            COMMAND ${_emb_pnpm} exec vite build --outDir "${_emb_frontend_output}" --emptyOutDir --logLevel warn
            WORKING_DIRECTORY "${_emb_frontend_source}"
            DEPENDS ${_emb_frontend_inputs}
                "${_emb_frontend_source}/package.json"
                "${_emb_frontend_source}/pnpm-lock.yaml"
                "${_emb_frontend_source}/vite.config.ts"
                "${_emb_frontend_source}/index.html"
            COMMENT "Building the block editor (frontend/) with pnpm"
            VERBATIM)
        add_custom_target(emb_frontend DEPENDS "${_emb_frontend_output}/index.html")
        message(STATUS "Frontend: built with ${EMBOITE_PNPM}")
    elseif(EXISTS "${_emb_frontend_source}/dist/index.html")
        set(_emb_frontend_output "${_emb_frontend_source}/dist")
        add_custom_target(emb_frontend)
        message(STATUS "Frontend: prebuilt in the source tree (frontend/dist)")
    else()
        # Named after the version, both of them: a build folder kept across an update must not serve the
        # editor of the previous one, which the new application cannot talk to.
        set(_emb_frontend_output "${CMAKE_BINARY_DIR}/frontend-dist-${PROJECT_VERSION}")
        if(NOT EMBOITE_FRONTEND_URL)
            set(EMBOITE_FRONTEND_URL
                "https://github.com/Zargith/Scratch2Arduino/releases/download/v${PROJECT_VERSION}/emboite-frontend-${PROJECT_VERSION}.zip")
        endif()
        set(_emb_archive "${CMAKE_BINARY_DIR}/emboite-frontend-${PROJECT_VERSION}.zip")
        if(NOT EXISTS "${_emb_frontend_output}/index.html")
            _emb_frontend_expected_hash(_emb_hash)
            file(DOWNLOAD "${EMBOITE_FRONTEND_URL}" "${_emb_archive}" STATUS _emb_status TLS_VERIFY ON
                 INACTIVITY_TIMEOUT 60 TIMEOUT 600
                 EXPECTED_HASH "SHA256=${_emb_hash}")
            list(GET _emb_status 0 _emb_code)
            if(NOT _emb_code EQUAL 0)
                list(GET _emb_status 1 _emb_reason)
                file(REMOVE "${_emb_archive}")
                _emb_frontend_fail("${EMBOITE_FRONTEND_URL}: ${_emb_reason}")
            endif()
            file(ARCHIVE_EXTRACT INPUT "${_emb_archive}" DESTINATION "${_emb_frontend_output}")
        endif()
        add_custom_target(emb_frontend)
        message(STATUS "Frontend: prebuilt archive ${EMBOITE_FRONTEND_URL}")
    endif()
endif()

function(emb_bundle_frontend target)
    add_dependencies(${target} emb_frontend)
    get_target_property(is_bundle ${target} MACOSX_BUNDLE)
    if(APPLE AND is_bundle)
        set(build_destination "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/frontend")
    else()
        set(build_destination "$<TARGET_FILE_DIR:${target}>/frontend")
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${build_destination}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_emb_frontend_output}" "${build_destination}"
        VERBATIM)

    if(APPLE AND is_bundle)
        install(DIRECTORY "${_emb_frontend_output}/" DESTINATION "$<TARGET_FILE_NAME:${target}>.app/Contents/Resources/frontend")
    elseif(WIN32)
        install(DIRECTORY "${_emb_frontend_output}/" DESTINATION "${CMAKE_INSTALL_BINDIR}/frontend")
    else()
        install(DIRECTORY "${_emb_frontend_output}/" DESTINATION "${CMAKE_INSTALL_DATADIR}/emboite/frontend")
    endif()
endfunction()
