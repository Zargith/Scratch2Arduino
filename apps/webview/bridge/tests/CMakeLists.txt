add_executable(s2a_bridge_tests test_bridge.cpp)
target_link_libraries(s2a_bridge_tests PRIVATE s2a_bridge GTest::gtest_main)
target_compile_definitions(s2a_bridge_tests PRIVATE
    S2A_FRONTEND_BRIDGE_TS="${PROJECT_SOURCE_DIR}/frontend/src/bridge.ts"
    S2A_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples/projects")
s2a_set_warnings(s2a_bridge_tests)

include(GoogleTest)
# 60 s to list the tests at build time, as in core/tests (5 s by default, too short on a busy runner).
gtest_discover_tests(s2a_bridge_tests DISCOVERY_TIMEOUT 60)
