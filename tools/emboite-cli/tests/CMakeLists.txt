# emboite-cli tests: run the tool with good and bad arguments and check its exit code and outputs.
# Nothing here needs arduino-cli or a board.
set(work "${CMAKE_CURRENT_BINARY_DIR}/work")
set(data "${work}/data") # user data folder of the tests (sketches written by compile)
file(MAKE_DIRECTORY "${data}")
set(blink "${PROJECT_SOURCE_DIR}/examples/projects/blink/project.json")
# A project file with an upper-case extension.
configure_file("${blink}" "${work}/Blink.JSON" COPYONLY)
# A project without any block: the validator refuses it ("does not start anywhere").
file(WRITE "${work}/empty/project.json"
    "{\"format\": \"scratch2arduino-project\", \"formatVersion\": 1, \"name\": \"Empty\", \"board\": \"uno\", \"variables\": [], \"scripts\": []}\n")
# A project for a board that does not exist.
file(WRITE "${work}/strange-board/project.json"
    "{\"format\": \"scratch2arduino-project\", \"formatVersion\": 1, \"name\": \"Strange\", \"board\": \"nope\", \"variables\": [], \"scripts\": []}\n")
# A regular file used as the user data folder: no folder can be created inside it.
file(WRITE "${work}/not-a-folder" "")

set(data_env "HOME=${data}" "XDG_DATA_HOME=${data}" "LOCALAPPDATA=${data}" "APPDATA=${data}")
set(blocked_env "HOME=${work}/not-a-folder" "XDG_DATA_HOME=${work}/not-a-folder"
    "LOCALAPPDATA=${work}/not-a-folder" "APPDATA=${work}/not-a-folder")

# emb_cli_test(<name> CODE <exit code> ARGS <arguments>... [STDOUT_EMPTY] [STDOUT_MATCH <regex>]
#              [STDERR_MATCH <regex>] [STDERR_NOT_MATCH <regex>] [ENV <VAR=value>...])
function(emb_cli_test name)
    cmake_parse_arguments(ARG "STDOUT_EMPTY" "CODE;STDOUT_MATCH;STDERR_MATCH;STDERR_NOT_MATCH" "ARGS;ENV" ${ARGN})
    list(JOIN ARG_ARGS "|" joined)
    set(command "${CMAKE_COMMAND}" "-DCLI=$<TARGET_FILE:emboite-cli>" "-DARGS=${joined}" "-DEXPECT_CODE=${ARG_CODE}")
    if(ARG_STDOUT_EMPTY)
        list(APPEND command "-DSTDOUT_EMPTY=ON")
    endif()
    foreach(check STDOUT_MATCH STDERR_MATCH STDERR_NOT_MATCH)
        if(DEFINED ARG_${check})
            list(APPEND command "-D${check}=${ARG_${check}}")
        endif()
    endforeach()
    list(APPEND command -P "${CMAKE_CURRENT_SOURCE_DIR}/run_cli.cmake")
    add_test(NAME emb_cli.${name} COMMAND ${command})
    if(NOT ARG_ENV)
        set(ARG_ENV ${data_env})
    endif()
    set_tests_properties(emb_cli.${name} PROPERTIES ENVIRONMENT "${ARG_ENV}" LABELS emboite-cli)
endfunction()

emb_cli_test(help CODE 0 ARGS help --lang en STDOUT_MATCH "Usage")
emb_cli_test(boards CODE 0 ARGS boards STDOUT_MATCH "uno")
# Unknown options are refused, with the usage on stderr (#310).
emb_cli_test(unknown_option CODE 2 ARGS --bord uno boards --lang en STDOUT_EMPTY STDERR_MATCH "--bord.*Usage")
emb_cli_test(unknown_option_after_command CODE 2 ARGS lib search --verbos --lang en
    STDOUT_EMPTY STDERR_MATCH "--verbos")
emb_cli_test(unknown_command CODE 2 ARGS frobnicate --lang en STDOUT_EMPTY STDERR_MATCH "Usage")
emb_cli_test(missing_argument CODE 2 ARGS generate --lang en STDOUT_EMPTY STDERR_MATCH "Usage")
emb_cli_test(missing_option_value CODE 2 ARGS generate "${blink}" --lang en --board
    STDOUT_EMPTY STDERR_MATCH "\"--board\" needs a correct value.*Usage")
emb_cli_test(empty_option_value CODE 2 ARGS generate "${blink}" --lang en --board=
    STDOUT_EMPTY STDERR_MATCH "\"--board\" needs a correct value")
emb_cli_test(wrong_option_value CODE 2 ARGS live "${blink}" --port x --seconds abc --lang en
    STDOUT_EMPTY STDERR_MATCH "\"--seconds\" needs a correct value")
# The usage follows the --lang already given, even when an option is wrong.
emb_cli_test(bad_option_in_french CODE 2 ARGS --lang fr generate --bord STDOUT_EMPTY STDERR_MATCH "Utilisation")
emb_cli_test(live_missing_port CODE 2 ARGS live "${blink}" --lang en STDOUT_EMPTY STDERR_MATCH "Usage")
emb_cli_test(live_unknown_board CODE 2 ARGS live "${blink}" --port x --board nope --lang en
    STDOUT_EMPTY STDERR_MATCH "Unknown board")
# A project whose own board is unknown: the work fails (1), the command line was right.
emb_cli_test(wiring_unknown_project_board CODE 1 ARGS wiring "${work}/strange-board/project.json" --lang en
    STDOUT_EMPTY STDERR_MATCH "Unknown board \"nope\"")
emb_cli_test(generate_unknown_project_board CODE 1 ARGS generate "${work}/strange-board/project.json" --lang en
    STDOUT_EMPTY STDERR_MATCH "Unknown board \"nope\"")
# "--" ends the options: what follows is a file name, even with a dash.
emb_cli_test(double_dash CODE 1 ARGS generate --lang en -- --not-an-option.emboite STDOUT_EMPTY
    STDERR_MATCH "not-an-option")
# An unknown board is an error, not a warning (#310).
emb_cli_test(generate_unknown_board CODE 2 ARGS generate "${blink}" --board nope --lang en
    STDOUT_EMPTY STDERR_MATCH "Unknown board")
emb_cli_test(option_equals_value CODE 2 ARGS generate "${blink}" --board=nope --lang=en
    STDOUT_EMPTY STDERR_MATCH "Unknown board")
emb_cli_test(option_equals_known_board CODE 0 ARGS generate "${blink}" --board=nano STDOUT_MATCH "void setup")
# A .JSON project is read as JSON, not as an .emboite archive (#310).
emb_cli_test(json_extension_any_case CODE 0 ARGS generate "${work}/Blink.JSON" STDOUT_MATCH "void setup")
# convert: an unreadable file is not "a wrong extension" (#310).
emb_cli_test(convert_unreadable CODE 1 ARGS convert "${work}/missing.py" --to cpp --lang en
    STDOUT_EMPTY STDERR_MATCH "missing.py.*cannot be read" STDERR_NOT_MATCH "must end with")
emb_cli_test(convert_wrong_extension CODE 2 ARGS convert "${blink}" --to cpp --lang en
    STDOUT_EMPTY STDERR_MATCH "must end with")
# compile checks the blocks with the validator before generating the sketch (#310).
emb_cli_test(compile_runs_validator CODE 1 ARGS compile "${work}/empty/project.json" --lang en
    STDERR_MATCH "does not start anywhere")
# compile stops when the sketch folder cannot be created (#310).
emb_cli_test(compile_unwritable_sketch CODE 1 ARGS compile "${blink}" --lang en
    STDERR_MATCH "cannot be saved" ENV ${blocked_env})

# Unit tests of the command line reading (parse): what it keeps, not only the exit codes.
add_executable(emb_cli_options_tests test_options.cpp)
target_link_libraries(emb_cli_options_tests PRIVATE emb_cli_options GTest::gtest_main)
emb_set_warnings(emb_cli_options_tests)
include(GoogleTest)
gtest_discover_tests(emb_cli_options_tests DISCOVERY_TIMEOUT 60)
