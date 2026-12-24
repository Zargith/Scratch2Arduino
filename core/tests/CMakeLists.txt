# GoogleTest is found (or downloaded) by the top-level CMakeLists.txt, for every test target.
add_executable(emb_core_tests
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
target_link_libraries(emb_core_tests PRIVATE emboite::core emb_miniz nlohmann_json::nlohmann_json GTest::gtest_main)
emb_set_warnings(emb_core_tests)
# test_golden.cpp reads the inputs of the parity test.
target_include_directories(emb_core_tests PRIVATE parity)

# Program driven by test_process.cpp.
add_executable(emb_process_helper process_helper.cpp)
if(WIN32)
    target_link_libraries(emb_process_helper PRIVATE shell32)
endif()
add_dependencies(emb_core_tests emb_process_helper)
target_compile_definitions(emb_core_tests PRIVATE EMBOITE_PROCESS_HELPER="$<TARGET_FILE:emb_process_helper>"
    EMBOITE_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples/projects"
    EMBOITE_TESTS_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    EMBOITE_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
    EMBOITE_UDEV_RULES="${PROJECT_SOURCE_DIR}/resources/linux/60-emboite.rules")
if(EMBOITE_ARDUINO_CLI_EXECUTABLE)
    target_compile_definitions(emb_core_tests PRIVATE
        EMBOITE_BUNDLED_ARDUINO_CLI="${EMBOITE_ARDUINO_CLI_EXECUTABLE}"
        EMBOITE_BUNDLED_ARDUINO_CLI_VERSION="${EMBOITE_ARDUINO_CLI_VERSION}")
endif()

include(GoogleTest)
# Listing the tests runs the test program at build time: 5 s by default, too short on a busy
# Windows runner, so give it a minute.
gtest_discover_tests(emb_core_tests DISCOVERY_TIMEOUT 60)

# Parity of the Live interpreter and the generated sketch (parity/test_parity.cpp): the code of
# some examples is generated at build time and built with a fake Arduino core.
set(EMBOITE_PARITY_EXAMPLES blink traffic-light button-led joystick-leds motion-alarm obstacle-alarm parking-barrier
    distance-alarm servo-potentiometer)
add_executable(emb_parity_codegen parity/parity_codegen.cpp)
target_link_libraries(emb_parity_codegen PRIVATE emboite::core)
emb_set_warnings(emb_parity_codegen)
add_executable(emb_parity_tests parity/test_parity.cpp)
target_link_libraries(emb_parity_tests PRIVATE emboite::core GTest::gtest_main)
emb_set_warnings(emb_parity_tests)
foreach(example IN LISTS EMBOITE_PARITY_EXAMPLES)
    set(_emb_source "${CMAKE_CURRENT_BINARY_DIR}/parity/${example}.cpp")
    add_custom_command(OUTPUT "${_emb_source}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/parity"
        COMMAND emb_parity_codegen "${PROJECT_SOURCE_DIR}/examples/projects/${example}/project.json" "${_emb_source}"
        DEPENDS emb_parity_codegen "${PROJECT_SOURCE_DIR}/examples/projects/${example}/project.json"
        COMMENT "Generating the Arduino code of ${example} for the parity test")
    # Generated code, built as the Arduino IDE would: no project warnings.
    add_executable(emb_parity_${example} "${_emb_source}" parity/fake_arduino/fake_arduino.cpp)
    target_include_directories(emb_parity_${example} PRIVATE parity/fake_arduino)
    add_dependencies(emb_parity_tests emb_parity_${example})
endforeach()
target_compile_definitions(emb_parity_tests PRIVATE
    EMBOITE_PARITY_DIR="$<TARGET_FILE_DIR:emb_parity_blink>"
    EMBOITE_EXE_SUFFIX="${CMAKE_EXECUTABLE_SUFFIX}"
    EMBOITE_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples/projects")
gtest_discover_tests(emb_parity_tests DISCOVERY_TIMEOUT 60)
