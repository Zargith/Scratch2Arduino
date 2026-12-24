# emb_core - shared C++ library used by both variants.
include(EmboiteDependencies)

configure_file(include/emboite/version.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/emboite/version.hpp" @ONLY)

add_library(emb_core STATIC
    src/arduino_cli.cpp
    src/board_packages.cpp
    src/blocks.cpp
    src/build.cpp
    src/validator.cpp
    src/codegen.cpp
    src/live.cpp
    src/simulator.cpp
    src/boards.cpp
    src/diagnostics.cpp
    src/archive.cpp
    src/atomic_file.cpp
    src/i18n.cpp
    src/integrity.cpp
    src/process.cpp
    src/project.cpp
    src/script.cpp
    src/usercode.cpp
    src/convert.cpp
    src/script_javascript.cpp
    src/script_python.cpp
    src/resources.cpp
    src/result.cpp
    src/rosetta.cpp
    src/network.cpp
    src/code_wiring.cpp
    src/wiring.cpp
    src/wiring_svg.cpp
    src/serial.cpp
    src/userdata.cpp
)
add_library(emboite::core ALIAS emb_core)

target_include_directories(emb_core PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>"
)
target_compile_features(emb_core PUBLIC cxx_std_17)
target_link_libraries(emb_core PRIVATE nlohmann_json::nlohmann_json emb_miniz reproc++ emb_pocketpy qjs)
if(WIN32)
    target_link_libraries(emb_core PRIVATE ws2_32 Bthprops) # Wi-Fi and Bluetooth connections to the boards (network.cpp)
endif()
emb_set_warnings(emb_core)

# Data compiled into the library: translations, board descriptions, block catalog, Arduino helpers of the sketches.
file(GLOB EMBOITE_CORE_RESOURCES CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/resources/i18n/*.json"
    "${PROJECT_SOURCE_DIR}/resources/boards/*.json"
    "${PROJECT_SOURCE_DIR}/resources/components.json"
    "${PROJECT_SOURCE_DIR}/resources/board-packages.json"
    "${PROJECT_SOURCE_DIR}/blocks/catalog/*.json"
    "${PROJECT_SOURCE_DIR}/resources/sketch-helpers/*.inc"
    "${PROJECT_SOURCE_DIR}/firmware/emboite_live/emboite_live.ino"
)
emb_embed_resources(emb_core BASE_DIR "${PROJECT_SOURCE_DIR}" FILES ${EMBOITE_CORE_RESOURCES})

if(EMBOITE_BUILD_TESTS)
    add_subdirectory(tests)
endif()
