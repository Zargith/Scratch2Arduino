# emboite-cli: command-line access to the Emboîte toolchain (boards, ports, compile, upload).
# Used by CI and handy for teachers checking a classroom computer.
add_library(emb_cli_options STATIC options.cpp)
target_include_directories(emb_cli_options PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(emb_cli_options PUBLIC emboite::core)
emb_set_warnings(emb_cli_options)
add_executable(emboite-cli main.cpp)
target_link_libraries(emboite-cli PRIVATE emb_cli_options emboite::core)
if(WIN32)
    target_link_libraries(emboite-cli PRIVATE shell32)
endif()
emb_set_warnings(emboite-cli)
if(APPLE AND EMBOITE_BUILD_WEBVIEW)
    # macOS: inside the application bundle, beside the application's arduino-cli (the .dmg then
    # holds the application alone): Emboite.app/Contents/MacOS/emboite-cli.
    install(TARGETS emboite-cli RUNTIME DESTINATION "Emboite.app/Contents/MacOS")
    emb_bundle_arduino_cli(emboite-cli NO_INSTALL)
else()
    install(TARGETS emboite-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    emb_bundle_arduino_cli(emboite-cli)
endif()
if(EMBOITE_BUILD_TESTS)
    add_subdirectory(tests)
endif()
