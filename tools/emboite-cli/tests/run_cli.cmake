# Runs emboite-cli once and checks its exit code and outputs (cmake -P, so it works on every OS).
#   -DCLI=<emboite-cli>  -DARGS=<arguments separated by |>  -DEXPECT_CODE=<n>
#   optional: -DSTDOUT_EMPTY=ON  -DSTDOUT_MATCH=<regex>  -DSTDERR_MATCH=<regex>  -DSTDERR_NOT_MATCH=<regex>
string(REPLACE "|" ";" arguments "${ARGS}")
execute_process(
    COMMAND "${CLI}" ${arguments}
    RESULT_VARIABLE code
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)

set(failures "")
if(NOT "${code}" STREQUAL "${EXPECT_CODE}")
    string(APPEND failures "exit code ${code}, expected ${EXPECT_CODE}\n")
endif()
if(STDOUT_EMPTY AND NOT "${out}" STREQUAL "")
    string(APPEND failures "stdout should be empty\n")
endif()
if(DEFINED STDOUT_MATCH AND NOT "${out}" MATCHES "${STDOUT_MATCH}")
    string(APPEND failures "stdout does not match \"${STDOUT_MATCH}\"\n")
endif()
if(DEFINED STDERR_MATCH AND NOT "${err}" MATCHES "${STDERR_MATCH}")
    string(APPEND failures "stderr does not match \"${STDERR_MATCH}\"\n")
endif()
if(DEFINED STDERR_NOT_MATCH AND "${err}" MATCHES "${STDERR_NOT_MATCH}")
    string(APPEND failures "stderr should not match \"${STDERR_NOT_MATCH}\"\n")
endif()
if(NOT failures STREQUAL "")
    message(FATAL_ERROR "emboite-cli ${ARGS}\n${failures}--- stdout ---\n${out}\n--- stderr ---\n${err}")
endif()
