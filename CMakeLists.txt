cmake_minimum_required(VERSION 3.25)

project(Emboîte
    VERSION 1.5.0
    DESCRIPTION "Program Arduino boards with Scratch-style blocks"
    HOMEPAGE_URL "https://github.com/Zargith/Scratch2Arduino"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(EMBOITE_BUILD_WEBVIEW "Build the application (C++ host + system webview)" ON)
option(EMBOITE_BUILD_CLI "Build the emboite-cli command-line tool" ON)
option(EMBOITE_BUILD_TESTS "Build the unit tests" ${PROJECT_IS_TOP_LEVEL})
option(EMBOITE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(EMBOITE_INSTALL_UDEV_RULES "Linux: install the udev rule giving the logged-in user the boards' serial ports (packages)" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(GNUInstallDirs)
include(EmboiteCompilerWarnings)
include(EmboiteDesktopEntry)
include(EmboiteEmbedResources)
include(EmboiteArduinoCli)

# Sources are UTF-8 (French strings).
add_compile_options($<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
# Unoptimised frames are large: reading a project nested to the limit (project.cpp) overflows the 1 MB
# stack of Windows in Debug. 8 MB, as on Linux.
if(MSVC)
    add_link_options($<$<CONFIG:Debug>:/STACK:8388608>)
endif()

if(EMBOITE_BUILD_TESTS)
    enable_testing()
    # Here, not in core/tests: an installed GoogleTest gives imported targets that only this
    # directory and the ones below it see (core and bridge tests both need them).
    find_package(GTest 1.12 CONFIG QUIET)
    if(NOT GTest_FOUND)
        include(FetchContent)
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
        set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
        set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(googletest
            URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz
            URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
            SYSTEM
            EXCLUDE_FROM_ALL
        )
        FetchContent_MakeAvailable(googletest)
    endif()
endif()

add_subdirectory(core)

if(EMBOITE_BUILD_CLI)
    add_subdirectory(tools/emboite-cli)
endif()

# The bridge is tested without the webview (core-only builds with tests included).
if(EMBOITE_BUILD_WEBVIEW OR EMBOITE_BUILD_TESTS)
    add_subdirectory(apps/webview/bridge)
endif()

if(EMBOITE_BUILD_WEBVIEW)
    add_subdirectory(apps/webview)
endif()

# Linux desktop integration (application icon).
if(UNIX AND NOT APPLE AND EMBOITE_BUILD_WEBVIEW)
    foreach(size 16 32 48 64 128 256)
        install(FILES resources/icons/emboite-${size}.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
                RENAME emboite.png)
    endforeach()
    install(FILES resources/icons/emboite.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps)
    if(EMBOITE_INSTALL_UDEV_RULES)
        install(FILES resources/linux/60-emboite.rules DESTINATION lib/udev/rules.d)
    endif()
endif()

# Windows: the Visual C++ runtime DLLs are installed next to the programs, so a computer without
# Visual Studio runs the prebuilt Emboite_installer.exe without installing vc_redist.
if(MSVC AND (EMBOITE_BUILD_WEBVIEW OR EMBOITE_BUILD_CLI))
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
    set(CMAKE_INSTALL_UCRT_LIBRARIES OFF) # part of Windows 10 and 11
    include(InstallRequiredSystemLibraries)
endif()

# `cmake -P <build>/cmake_uninstall.cmake` (used by `make uninstall` and `Emboite_installer.sh --uninstall`).
# The same script, installed with a copy of the manifest: it works without the build folder. Inside
# the app on macOS (removed with it), share/emboite elsewhere. Both scripts
# remove that copy too (the build's manifest does not list it). The last install rule.
if(APPLE AND EMBOITE_BUILD_WEBVIEW)
    set(EMBOITE_UNINSTALLER_DIR "Emboite.app/Contents/Resources/uninstall")
else()
    set(EMBOITE_UNINSTALLER_DIR "${CMAKE_INSTALL_DATADIR}/emboite")
endif()
set(EMBOITE_UNINSTALL_MANIFEST "${CMAKE_BINARY_DIR}/install_manifest.txt")
set(EMBOITE_UNINSTALL_PREFIX "${CMAKE_INSTALL_PREFIX}")
configure_file(cmake/EmboiteUninstall.cmake.in "${CMAKE_BINARY_DIR}/cmake_uninstall.cmake" @ONLY)
add_custom_target(uninstall COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/cmake_uninstall.cmake")
# The template is copied now: installing must not need the source folder.
configure_file(cmake/EmboiteUninstall.cmake.in "${CMAKE_BINARY_DIR}/EmboiteUninstall.cmake.in" COPYONLY)
configure_file(cmake/EmboiteInstallUninstaller.cmake.in "${CMAKE_BINARY_DIR}/install_uninstaller.cmake" @ONLY)
install(SCRIPT "${CMAKE_BINARY_DIR}/install_uninstaller.cmake")

# .deb / .rpm (Linux) and .dmg (macOS): `cpack` in the build folder.
include(EmboitePackaging)

message(STATUS "Emboîte ${PROJECT_VERSION}: app=${EMBOITE_BUILD_WEBVIEW} cli=${EMBOITE_BUILD_CLI} tests=${EMBOITE_BUILD_TESTS}")
