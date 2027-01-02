# Bundled arduino-cli: downloaded at configure time (pinned version and SHA-256), copied next to
# every application in the build tree and installed with them, so Emboîte never depends
# on an arduino-cli installed by the user.
#
#   emb_bundle_arduino_cli(<target>)   copies arduino-cli next to <target> and installs it
#
# Lookup order at runtime: see emboite::toolchain::locateArduinoCli() (core/src/arduino_cli.cpp).
option(EMBOITE_BUNDLE_ARDUINO_CLI "Download arduino-cli and ship it with the applications" ON)

# Changing it: capture core/tests/data/arduino-cli-<version>/ again (see the README there).
set(EMBOITE_ARDUINO_CLI_VERSION "1.5.1")
set(EMBOITE_ARDUINO_CLI_EXECUTABLE "")

if(EMBOITE_BUNDLE_ARDUINO_CLI)
    # The tool ships with the application: pick the archive for the target, not the build host.
    set(_emb_cpu "${CMAKE_SYSTEM_PROCESSOR}")
    if(APPLE AND CMAKE_OSX_ARCHITECTURES)
        list(LENGTH CMAKE_OSX_ARCHITECTURES _emb_arch_count)
        if(_emb_arch_count GREATER 1)
            message(WARNING "Universal macOS build: arduino-cli has no universal binary, bundling the ${CMAKE_SYSTEM_PROCESSOR} one.")
        else()
            set(_emb_cpu "${CMAKE_OSX_ARCHITECTURES}")
        endif()
    endif()
    string(TOLOWER "${_emb_cpu}" _emb_cpu)
    if(WIN32)
        set(_emb_asset "Windows_64bit.zip")
        set(_emb_hash "fabe42e0eb04d00e776a66178299ff95a46c623dbc260f997e58fd514853dd40")
    elseif(APPLE AND _emb_cpu MATCHES "arm64|aarch64")
        set(_emb_asset "macOS_ARM64.tar.gz")
        set(_emb_hash "cb952e8c1621c95ef5f1d17831c945e3d0ec5973f89c557a7ec8feb9c4f7d4c9")
    elseif(APPLE)
        set(_emb_asset "macOS_64bit.tar.gz")
        set(_emb_hash "c982e940027996bea9901050e95fae99c59c1dcfee54beedecaf28141e7bf2e7")
    elseif(_emb_cpu MATCHES "aarch64|arm64")
        set(_emb_asset "Linux_ARM64.tar.gz")
        set(_emb_hash "1e69e077479f300614d4551334e0a33f08ee40b04315d83b8e7e0e94f0d0ee62")
    elseif(_emb_cpu MATCHES "x86_64|amd64")
        set(_emb_asset "Linux_64bit.tar.gz")
        set(_emb_hash "28a8e119c498a25607821c36cb2dc49e8463941b261a0d99091baa7bc692dd2b")
    else()
        message(WARNING "No bundled arduino-cli for ${_emb_cpu}: the arduino-cli found in the PATH will be used.")
    endif()

    if(_emb_asset)
        include(FetchContent)
        FetchContent_Declare(arduino_cli
            URL "https://github.com/arduino/arduino-cli/releases/download/v${EMBOITE_ARDUINO_CLI_VERSION}/arduino-cli_${EMBOITE_ARDUINO_CLI_VERSION}_${_emb_asset}"
            URL_HASH SHA256=${_emb_hash}
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        )
        FetchContent_MakeAvailable(arduino_cli)
        set(EMBOITE_ARDUINO_CLI_EXECUTABLE "${arduino_cli_SOURCE_DIR}/arduino-cli${CMAKE_EXECUTABLE_SUFFIX}")
        if(NOT EXISTS "${EMBOITE_ARDUINO_CLI_EXECUTABLE}")
            message(FATAL_ERROR "arduino-cli not found in the downloaded archive: ${EMBOITE_ARDUINO_CLI_EXECUTABLE}")
        endif()
        message(STATUS "Bundled arduino-cli ${EMBOITE_ARDUINO_CLI_VERSION}: ${EMBOITE_ARDUINO_CLI_EXECUTABLE}")
    endif()
endif()

# emb_bundle_arduino_cli(<target> [NO_INSTALL]): arduino-cli next to <target> in the build tree, and
# in the install tree unless NO_INSTALL (emboite-cli inside the macOS bundle uses the application's copy).
function(emb_bundle_arduino_cli target)
    if(NOT EMBOITE_ARDUINO_CLI_EXECUTABLE)
        return()
    endif()
    cmake_parse_arguments(ARG "NO_INSTALL" "" "" ${ARGN})
    get_filename_component(name "${EMBOITE_ARDUINO_CLI_EXECUTABLE}" NAME)
    # Build tree: next to the executable (inside Contents/MacOS for a macOS bundle). A target that
    # runs on every build (copy_if_different is a no-op when up to date) rather than a POST_BUILD
    # step, which would not run again after a reconfigure that does not relink the application.
    add_custom_target(${target}_arduino_cli ALL
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${EMBOITE_ARDUINO_CLI_EXECUTABLE}" "$<TARGET_FILE_DIR:${target}>/${name}"
        VERBATIM)
    add_dependencies(${target}_arduino_cli ${target})
    # Install tree.
    if(ARG_NO_INSTALL)
        return()
    endif()
    get_target_property(is_bundle ${target} MACOSX_BUNDLE)
    if(APPLE AND is_bundle)
        install(PROGRAMS "${EMBOITE_ARDUINO_CLI_EXECUTABLE}" DESTINATION "$<TARGET_FILE_NAME:${target}>.app/Contents/MacOS")
    elseif(WIN32)
        install(PROGRAMS "${EMBOITE_ARDUINO_CLI_EXECUTABLE}" DESTINATION ${CMAKE_INSTALL_BINDIR})
    else()
        # Not in bin/: it must not shadow an arduino-cli installed by the user.
        install(PROGRAMS "${EMBOITE_ARDUINO_CLI_EXECUTABLE}" DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/emboite)
    endif()
endfunction()

# Board cores shipped with the installation ("seed"), so that a classroom does not download them
# on every computer: e.g. -DEMBOITE_BUNDLE_ARDUINO_CORES=arduino:avr (Uno, Nano, Mega). The bundled
# arduino-cli installs them at build time into a scratch folder; its downloaded archives and board
# indexes are installed in <arduino-cli folder>/arduino-seed, where ArduinoCli::installPlatform()
# (core/src/arduino_cli.cpp) takes them instead of downloading. Needs the internet at build time.
set(EMBOITE_BUNDLE_ARDUINO_CORES "" CACHE STRING "Board platforms shipped with the installation (e.g. arduino:avr), empty = downloaded when first needed")
if(EMBOITE_BUNDLE_ARDUINO_CORES)
    if(NOT EMBOITE_ARDUINO_CLI_EXECUTABLE)
        message(FATAL_ERROR "EMBOITE_BUNDLE_ARDUINO_CORES needs the bundled arduino-cli (EMBOITE_BUNDLE_ARDUINO_CLI=ON)")
    endif()
    if(APPLE)
        message(WARNING "EMBOITE_BUNDLE_ARDUINO_CORES is not supported in the macOS bundle: cores are downloaded when first needed.")
    else()
        include(GNUInstallDirs)
        set(_emb_seed "${CMAKE_BINARY_DIR}/arduino-seed")
        string(REPLACE ";" "," _emb_platforms "${EMBOITE_BUNDLE_ARDUINO_CORES}")
        add_custom_command(
            OUTPUT "${_emb_seed}/platforms.txt"
            COMMAND "${CMAKE_COMMAND}"
                    "-DCLI=${EMBOITE_ARDUINO_CLI_EXECUTABLE}"
                    "-DPLATFORMS=${_emb_platforms}"
                    "-DWORK=${CMAKE_BINARY_DIR}/arduino-seed-work"
                    "-DSEED=${_emb_seed}"
                    "-DPACKAGES=${PROJECT_SOURCE_DIR}/resources/board-packages.json"
                    -P "${PROJECT_SOURCE_DIR}/cmake/EmboiteArduinoSeed.cmake"
            DEPENDS "${PROJECT_SOURCE_DIR}/cmake/EmboiteArduinoSeed.cmake" "${EMBOITE_ARDUINO_CLI_EXECUTABLE}"
                    "${PROJECT_SOURCE_DIR}/resources/board-packages.json"
            COMMENT "Downloading the board cores shipped with Emboîte: ${EMBOITE_BUNDLE_ARDUINO_CORES}"
            VERBATIM)
        add_custom_target(emb_arduino_seed ALL DEPENDS "${_emb_seed}/platforms.txt")
        if(WIN32)
            set(_emb_seed_destination "${CMAKE_INSTALL_BINDIR}")
        else()
            set(_emb_seed_destination "${CMAKE_INSTALL_LIBEXECDIR}/emboite")
        endif()
        install(DIRECTORY "${_emb_seed}" DESTINATION "${_emb_seed_destination}")
    endif()
endif()
