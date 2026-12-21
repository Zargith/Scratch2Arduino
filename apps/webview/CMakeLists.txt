# Scratch2Arduino application - native C++ host embedding the system webview
# (WebKitGTK on Linux, WKWebView on macOS, WebView2 on Windows).
include(FetchContent)

# Linux: check WebKitGTK up front for a readable error (webview's own error is cryptic).
if(UNIX AND NOT APPLE)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_search_module(S2A_WEBKITGTK QUIET webkit2gtk-4.1 webkitgtk-6.0 webkit2gtk-4.0)
    endif()
    if(NOT S2A_WEBKITGTK_FOUND)
        message(FATAL_ERROR
            "WebKitGTK (et/and pkg-config) introuvable / not found.\n"
            "  - ./Scratch2Arduino_installer.sh installe les dépendances / installs the dependencies\n"
            "  - Debian/Ubuntu : sudo apt install pkg-config libwebkit2gtk-4.1-dev\n"
            "Sinon / otherwise: -DS2A_BUILD_WEBVIEW=OFF")
    endif()
endif()

set(WEBVIEW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(WEBVIEW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WEBVIEW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(WEBVIEW_INSTALL_TARGETS OFF CACHE BOOL "" FORCE)
set(WEBVIEW_ENABLE_CHECKS OFF CACHE BOOL "" FORCE)
set(WEBVIEW_ENABLE_CLANG_FORMAT OFF CACHE BOOL "" FORCE)
set(WEBVIEW_ENABLE_CLANG_TIDY OFF CACHE BOOL "" FORCE)
set(WEBVIEW_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(WEBVIEW_BUILD_STATIC_LIBRARY OFF CACHE BOOL "" FORCE)

FetchContent_Declare(webview
    URL https://github.com/webview/webview/archive/refs/tags/0.12.0.tar.gz
    URL_HASH SHA256=e2c8d0bed3fcd13e624074448b7d3b1d0b0d03546a15839f17ee0013f2cba1db
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SYSTEM
)
FetchContent_MakeAvailable(webview)


include(S2AFrontend)
find_package(Threads REQUIRED)

# Application icon: resource of the .exe on Windows, Resources/ of the bundle on macOS.
set(S2A_ICON_DIR "${PROJECT_SOURCE_DIR}/resources/icons")
set(_s2a_icon_sources)
if(WIN32)
    configure_file(src/scratch2arduino.rc.in "${CMAKE_CURRENT_BINARY_DIR}/scratch2arduino.rc" @ONLY)
    list(APPEND _s2a_icon_sources "${CMAKE_CURRENT_BINARY_DIR}/scratch2arduino.rc")
elseif(APPLE)
    set(_s2a_icns "${S2A_ICON_DIR}/scratch2arduino.icns")
    set_source_files_properties("${_s2a_icns}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    list(APPEND _s2a_icon_sources "${_s2a_icns}")
endif()

set(_s2a_platform_sources)
if(APPLE)
    # Finder gives a double-clicked .s2a as an Apple Event: a few lines of Objective-C++, built by
    # the C++ compiler (the project does not enable the OBJCXX language).
    set(_s2a_open_files "${CMAKE_CURRENT_SOURCE_DIR}/src/macos_open_files.mm")
    set_source_files_properties("${_s2a_open_files}" PROPERTIES LANGUAGE CXX COMPILE_FLAGS "-x objective-c++ -fobjc-arc")
    list(APPEND _s2a_platform_sources "${_s2a_open_files}")
endif()

add_executable(scratch2arduino WIN32 MACOSX_BUNDLE
    src/main.cpp
    src/welcome_page.cpp
    ${_s2a_platform_sources}
    ${_s2a_icon_sources}
)
target_include_directories(scratch2arduino PRIVATE src)
target_link_libraries(scratch2arduino PRIVATE s2a_bridge webview::core)
if(WIN32)
    target_compile_definitions(scratch2arduino PRIVATE NOMINMAX)
    # CommandLineToArgvW: the project dropped on the icon.
    target_link_libraries(scratch2arduino PRIVATE shell32)
endif()
s2a_set_warnings(scratch2arduino)

if(APPLE)
    # Scratch2Arduino.app in the Applications folder (the file systems of macOS ignore the case: an
    # older scratch2arduino.app is the same folder and is updated in place).
    set_target_properties(scratch2arduino PROPERTIES OUTPUT_NAME "Scratch2Arduino")
endif()
if(APPLE)
    # Cocoa for the Apple Event; the Info.plist adds the .s2a document type to the default one.
    target_link_libraries(scratch2arduino PRIVATE "-framework Cocoa")
    set_target_properties(scratch2arduino PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in")
endif()
set_target_properties(scratch2arduino PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Scratch2Arduino"
    MACOSX_BUNDLE_ICON_FILE scratch2arduino.icns
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.zargith.scratch2arduino"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)

install(TARGETS scratch2arduino
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    BUNDLE DESTINATION .  # macOS: the prefix is the Applications folder
)
s2a_bundle_arduino_cli(scratch2arduino)
s2a_bundle_frontend(scratch2arduino)
s2a_install_desktop_entry(scratch2arduino NAME "Scratch2Arduino")
