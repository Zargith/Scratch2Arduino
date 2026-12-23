add_executable(emb_bridge_tests test_bridge.cpp)
target_link_libraries(emb_bridge_tests PRIVATE emb_bridge GTest::gtest_main)
target_compile_definitions(emb_bridge_tests PRIVATE
    EMBOITE_FRONTEND_BRIDGE_TS="${PROJECT_SOURCE_DIR}/frontend/src/bridge.ts"
    EMBOITE_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples/projects")
emb_set_warnings(emb_bridge_tests)

include(GoogleTest)
# 60 s to list the tests at build time, as in core/tests (5 s by default, too short on a busy runner).
gtest_discover_tests(emb_bridge_tests DISCOVERY_TIMEOUT 60)
