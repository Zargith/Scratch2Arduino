# GoogleTest is found (or downloaded) by the top-level CMakeLists.txt, for every test target.
add_executable(s2a_core_tests
    test_arduino_cli.cpp
    test_arduino_cli_fixtures.cpp
    test_board_packages.cpp
    test_blocks.cpp
    test_boards.cpp
    test_build.cpp
    test_codegen.cpp
    test_integrity.cpp
    test_diagnostics.cpp
    test_i18n.cpp
    test_live.cpp
    test_simulator.cpp
    test_network.cpp
    test_wiring.cpp
    test_wiring_layout.cpp
    test_process.cpp
    test_project.cpp
    test_resources.cpp
    test_result.cpp
    test_rosetta.cpp
    test_script.cpp
    test_serial.cpp
    test_serial_pty.cpp
    test_usercode.cpp
    test_convert.cpp
    test_examples.cpp
    test_golden.cpp
    test_block_handlers.cpp
    test_userdata.cpp
    test_validator.cpp
    test_version.cpp
)
target_link_libraries(s2a_core_tests PRIVATE s2a::core s2a_miniz nlohmann_json::nlohmann_json GTest::gtest_main)
s2a_set_warnings(s2a_core_tests)
# test_golden.cpp reads the inputs of the parity test.
target_include_directories(s2a_core_tests PRIVATE parity)

# Program driven by test_process.cpp.
add_executable(s2a_process_helper process_helper.cpp)
if(WIN32)
    target_link_libraries(s2a_process_helper PRIVATE shell32)
endif()
add_dependencies(s2a_core_tests s2a_process_helper)
target_compile_definitions(s2a_core_tests PRIVATE S2A_PROCESS_HELPER="$<TARGET_FILE:s2a_process_helper>"
    S2A_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples/projects"
    S2A_TESTS_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    S2A_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
    S2A_UDEV_RULES="${PROJECT_SOURCE_DIR}/resources/linux/60-scratch2arduino.rules")
if(S2A_ARDUINO_CLI_EXECUTABLE)
    target_compile_definitions(s2a_core_tests PRIVATE
        S2A_BUNDLED_ARDUINO_CLI="${S2A_ARDUINO_CLI_EXECUTABLE}"
        S2A_BUNDLED_ARDUINO_CLI_VERSION="${S2A_ARDUINO_CLI_VERSION}")
endif()

include(GoogleTest)
# Listing the tests runs the test program at build time: 5 s by default, too short on a busy
# Windows runner (the build failed on it on 2026-12-11), so give it a minute.
gtest_discover_tests(s2a_core_tests DISCOVERY_TIMEOUT 60)

# Parity of the Live interpreter and the generated sketch (parity/test_parity.cpp): the code of
# some examples is generated at build time and built with a fake Arduino core.
set(S2A_PARITY_EXAMPLES blink traffic-light button-led joystick-leds motion-alarm obstacle-alarm parking-barrier
    distance-alarm servo-potentiometer)
add_executable(s2a_parity_codegen parity/parity_codegen.cpp)
target_link_libraries(s2a_parity_codegen PRIVATE s2a::core)
s2a_set_warnings(s2a_parity_codegen)
add_executable(s2a_parity_tests parity/test_parity.cpp)
target_link_libraries(s2a_parity_tests PRIVATE s2a::core GTest::gtest_main)
s2a_set_warnings(s2a_parity_tests)
foreach(example IN LISTS S2A_PARITY_EXAMPLES)
    set(_s2a_source "${CMAKE_CURRENT_BINARY_DIR}/parity/${example}.cpp")
    add_custom_command(OUTPUT "${_s2a_source}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/parity"
        COMMAND s2a_parity_codegen "${PROJECT_SOURCE_DIR}/examples/projects/${example}/project.json" "${_s2a_source}"
        DEPENDS s2a_parity_codegen "${PROJECT_SOURCE_DIR}/examples/projects/${example}/project.json"
        COMMENT "Generating the Arduino code of ${example} for the parity test")
    # Generated code, built as the Arduino IDE would: no project warnings.
    add_executable(s2a_parity_${example} "${_s2a_source}" parity/fake_arduino/fake_arduino.cpp)
    target_include_directories(s2a_parity_${example} PRIVATE parity/fake_arduino)
    add_dependencies(s2a_parity_tests s2a_parity_${example})
endforeach()
target_compile_definitions(s2a_parity_tests PRIVATE
    S2A_PARITY_DIR="$<TARGET_FILE_DIR:s2a_parity_blink>"
    S2A_EXE_SUFFIX="${CMAKE_EXECUTABLE_SUFFIX}"
    S2A_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples/projects")
gtest_discover_tests(s2a_parity_tests DISCOVERY_TIMEOUT 60)
