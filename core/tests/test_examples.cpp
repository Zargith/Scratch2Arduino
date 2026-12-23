// The example projects and the projects saved by older versions (audit #200): what ships keeps
// round-tripping, every block of the catalog is in all-blocks, and old files still open.
#include "emboite/blocks.hpp"
#include "emboite/codegen.hpp"
#include "emboite/project.hpp"
#include "emboite/validator.hpp"

#include "all_blocks_for_board.hpp"

#include <filesystem>
#include <algorithm>
#include <fstream>
#include <gtest/gtest.h>
#include <map>
#include <regex>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace emboite::project;
using emboite::test::allBlocksFor;
using emboite::test::Part;

namespace {

std::string readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream content;
    content << file.rdbuf();
    return content.str();
}

std::vector<fs::path> exampleProjects() {
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(EMBOITE_EXAMPLES_DIR)) {
        if (fs::exists(entry.path() / "project.json")) {
            files.push_back(entry.path() / "project.json");
        }
    }
    return files;
}

/// Types of the blocks of a project ("My code" blocks are named after the user's functions).
std::set<std::string> blockTypes(const Project& project) {
    std::set<std::string> types;
    forEachBlock(project, [&](const Block& block) { types.insert(block.type); });
    return types;
}

const fs::path kOldProjects = fs::path(EMBOITE_TESTS_DATA_DIR) / "old-projects";

} // namespace

TEST(Examples, ThereAreExamples) {
    EXPECT_GE(exampleProjects().size(), 20U);
}

// Opening and saving an example loses and changes nothing (the examples are laid out by hand,
// so the JSON documents are compared, not the bytes); the saved form is then stable byte for byte.
TEST(Examples, EveryExampleRoundTripsWithoutLosingAnything) {
    for (const fs::path& file : exampleProjects()) {
        const std::string original = readFile(file);
        const auto project = fromJson(original);
        ASSERT_TRUE(project.ok()) << file << ": " << project.error().detail;
        const std::string saved = toJson(project.value());
        // Saving may add defaults (an input holding a block gets "value": ""), never drop or change.
        const auto changes = nlohmann::json::diff(nlohmann::json::parse(original), nlohmann::json::parse(saved));
        for (const auto& change : changes) {
            EXPECT_EQ(change.at("op"), "add") << file << ": " << change.dump();
        }
        const auto reopened = fromJson(saved);
        ASSERT_TRUE(reopened.ok()) << file;
        EXPECT_EQ(toJson(reopened.value()), saved) << file;
    }
}

// A Python or JavaScript "My code" is converted to C++ to be uploaded with the blocks: a variable named
// like a C++ keyword ("short") compiles in Live mode and fails at Upload (audit #421). Every language
// variant of every example is converted and its declarations checked.
TEST(Examples, TheMyCodeOfEveryVariantConvertsToCppWithoutKeywordNames) {
    static const std::regex declaration(
        R"(\b(?:long|int|double|float|bool|auto|char|String|unsigned|short)\s+(short|long|int|char|float|double|bool|class|new|delete|this|template|default|register|signed|unsigned|union|switch|case|do|for|while|if|else|struct|enum|typename|namespace|operator|private|public|protected|virtual|const|static|volatile|goto|break|continue|return|void|true|false|nullptr|try|catch|throw|using)\s*[=;,)])");
    int converted = 0;
    for (const fs::path& file : exampleProjects()) {
        const auto loaded = fromJson(readFile(file));
        ASSERT_TRUE(loaded.ok()) << file;
        if (!loaded.value().userCode || loaded.value().userCode->language == ProgramLanguage::Cpp) {
            continue;
        }
        std::vector<std::string> codes{loaded.value().userCode->code};
        for (const auto& entry : fs::directory_iterator(file.parent_path())) {
            if (entry.path().filename() == "project.json" || entry.path().extension() != ".json") {
                continue;
            }
            const auto variant = nlohmann::json::parse(readFile(entry.path()));
            if (variant.contains("code") && variant.at("code").is_string()) {
                codes.push_back(variant.at("code").get<std::string>());
            }
        }
        for (const std::string& code : codes) {
            Project project = loaded.value();
            project.userCode->code = code;
            const Project cpp = emboite::codegen::withCppUserCode(project);
            ASSERT_TRUE(cpp.userCode.has_value()) << file;
            std::smatch found;
            EXPECT_FALSE(std::regex_search(cpp.userCode->code, found, declaration))
                << file << ": \"" << found.str() << "\" is a C++ keyword";
            ++converted;
        }
    }
    EXPECT_GT(converted, 0);
}

TEST(Examples, EveryExampleRoundTripsThroughAnArchive) {
    for (const fs::path& file : exampleProjects()) {
        const auto project = load(file);
        ASSERT_TRUE(project.ok()) << file;
        const auto first = toArchive(project.value());
        ASSERT_TRUE(first.ok()) << file << ": " << first.error().detail;
        const auto reopened = fromArchive(first.value());
        ASSERT_TRUE(reopened.ok()) << file << ": " << reopened.error().detail;
        EXPECT_EQ(toJson(reopened.value()), toJson(project.value())) << file;
        const auto second = toArchive(reopened.value());
        ASSERT_TRUE(second.ok()) << file;
        EXPECT_EQ(second.value(), first.value()) << file << ": a second save gives other bytes";
    }
}

// all-blocks is compiled for every board in CI: it must hold every block the toolbox offers.
TEST(Examples, AllBlocksHoldsEveryBlockOfTheCatalog) {
    const auto project = load(fs::path(EMBOITE_EXAMPLES_DIR) / "all-blocks" / "project.json");
    ASSERT_TRUE(project.ok());
    const std::set<std::string> used = blockTypes(project.value());
    for (const auto& definition : emboite::BlockCatalog::builtin().blocks()) {
        // "My code" blocks come from the user's code; the Wi-Fi password needs a Wi-Fi board (all-blocks
        // targets the Arduino boards): both are covered by test_codegen.cpp, test_live.cpp and test_validator.cpp.
        if (definition.type.rfind("mycode_", 0) == 0 || definition.type == "phone_wifi_password") {
            continue;
        }
        EXPECT_EQ(used.count(definition.type), 1U) << "all-blocks has no " << definition.type << " block";
    }
}

// Projects saved by older versions (copied from the git tags) open, keep their blocks, and are
// then saved in today's form, which reopens identically.
TEST(OldProjects, StillOpen) {
    const auto& catalog = emboite::BlockCatalog::builtin();
    for (const char* name : {"v0.3.0-all-blocks.json", "v1.0.0-blink-advanced.json"}) {
        const auto project = load(kOldProjects / name);
        ASSERT_TRUE(project.ok()) << name << ": " << project.error().detail;
        const std::set<std::string> types = blockTypes(project.value());
        EXPECT_FALSE(types.empty()) << name;
        for (const std::string& type : types) {
            EXPECT_TRUE(catalog.find(type) != nullptr || type.rfind("mycode_", 0) == 0)
                << name << ": block type " << type << " is no longer known";
        }
        const std::string saved = toJson(project.value());
        const auto reopened = fromJson(saved);
        ASSERT_TRUE(reopened.ok()) << name;
        EXPECT_EQ(toJson(reopened.value()), saved) << name;
    }
}

TEST(OldProjects, AnOldArchiveStillOpens) {
    // v0.3.0-all-blocks.s2a (the extension before 2.0): the v0.3.0 all-blocks project.json in a zip, as that version saved it.
    const auto fromZip = load(kOldProjects / "v0.3.0-all-blocks.s2a");
    ASSERT_TRUE(fromZip.ok()) << fromZip.error().detail;
    const auto fromText = load(kOldProjects / "v0.3.0-all-blocks.json");
    ASSERT_TRUE(fromText.ok());
    EXPECT_EQ(toJson(fromZip.value()), toJson(fromText.value()));
    EXPECT_EQ(fromZip.value().name, "Tous les blocs");
}

// The Uno compiles every example, the other Arduino boards compile all-blocks (.github/workflows/ci.yml):
// the compile there does not validate, so a block a board cannot take shows here first (audit #200).
TEST(Examples, AllBlocksIsValidOnEveryBoardCompiledInCi) {
    const auto allBlocks = load(fs::path(EMBOITE_EXAMPLES_DIR) / "all-blocks" / "project.json");
    ASSERT_TRUE(allBlocks.ok());
    for (const char* id : {"uno", "leonardo", "micro", "nano_every", "uno_r4_minima", "uno_r4_wifi", "pico", "pico_w", "esp32", "esp8266"}) {
        const emboite::Board* board = emboite::BoardDatabase::builtin().find(id);
        ASSERT_NE(board, nullptr) << id;
        // The phone part is compiled only on the boards that take the HC-05 / HC-06 module.
        for (const Part part : {Part::Main, Part::Phone}) {
            if (part == Part::Phone && !board->bluetoothModule) {
                continue;
            }
            const Project project = allBlocksFor(allBlocks.value(), *board, part);
            EXPECT_FALSE(project.scripts.empty()) << id;
            for (const auto& issue : emboite::validation::validate(project, emboite::BlockCatalog::builtin(), board,
                                                               emboite::Language::English)) {
                EXPECT_NE(issue.severity, emboite::validation::Severity::Error)
                    << id << ": " << emboite::validation::describe(issue, emboite::Language::English);
            }
        }
    }
}
