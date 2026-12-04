// The example projects and the projects saved by older versions (audit #200): what ships keeps
// round-tripping, every block of the catalog is in all-blocks, and old files still open.
#include "s2a/blocks.hpp"
#include "s2a/project.hpp"
#include "s2a/validator.hpp"

#include <filesystem>
#include <algorithm>
#include <fstream>
#include <gtest/gtest.h>
#include <map>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace s2a::project;

namespace {

std::string readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream content;
    content << file.rdbuf();
    return content.str();
}

std::vector<fs::path> exampleProjects() {
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(S2A_EXAMPLES_DIR)) {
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

const fs::path kOldProjects = fs::path(S2A_TESTS_DATA_DIR) / "old-projects";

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
    const auto project = load(fs::path(S2A_EXAMPLES_DIR) / "all-blocks" / "project.json");
    ASSERT_TRUE(project.ok());
    const std::set<std::string> used = blockTypes(project.value());
    for (const auto& definition : s2a::BlockCatalog::builtin().blocks()) {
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
    const auto& catalog = s2a::BlockCatalog::builtin();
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
    // v0.3.0-all-blocks.s2a: the v0.3.0 all-blocks project.json in a .s2a zip, as that version saved it.
    const auto fromZip = load(kOldProjects / "v0.3.0-all-blocks.s2a");
    ASSERT_TRUE(fromZip.ok()) << fromZip.error().detail;
    const auto fromText = load(kOldProjects / "v0.3.0-all-blocks.json");
    ASSERT_TRUE(fromText.ok());
    EXPECT_EQ(toJson(fromZip.value()), toJson(fromText.value()));
    EXPECT_EQ(fromZip.value().name, "Tous les blocs");
}

/// The Pico has no A0 to A5: the LED matrix goes on GP20 / GP21 / GP22, the other pins on its three
/// analog inputs.
void renamePicoPins(Block& block) {
    static const std::map<std::string, std::map<std::string, std::string>> matrix = {
        {"DIN_PIN", {{"A4", "GP20"}}}, {"CLK_PIN", {{"A5", "GP21"}}}, {"CS_PIN", {{"A3", "GP22"}}}};
    static const std::map<std::string, std::string> analog = {
        {"A0", "GP26"}, {"A1", "GP27"}, {"A2", "GP28"}, {"A3", "GP28"}};
    for (auto& [field, value] : block.fields) {
        const auto special = matrix.find(field);
        const bool isPin = field.size() >= 3 && field.compare(field.size() - 3, 3, "PIN") == 0;
        const auto& renames = special != matrix.end() ? special->second : analog;
        const auto renamed = renames.find(value);
        if ((special != matrix.end() || isPin) && renamed != renames.end()) {
            value = renamed->second;
        }
    }
    for (auto& [name, input] : block.inputs) {
        if (input.block) {
            renamePicoPins(*input.block);
        }
    }
    for (auto& [name, stack] : block.statements) {
        for (Block& child : stack) {
            renamePicoPins(child);
        }
    }
}

/// The ESP boards name their pins otherwise and have fewer: every pin of all-blocks gets one with the
/// same abilities (PWM, analog input), some shared (a warning of the wiring view, not an error).
const std::map<std::string, std::map<std::string, std::string>>& espPins() {
    static const std::map<std::string, std::map<std::string, std::string>> pins = {
        {"esp32",
         {{"2", "4"}, {"3", "5"}, {"4", "13"}, {"5", "14"}, {"6", "15"}, {"7", "16"}, {"8", "17"}, {"9", "18"},
          {"10", "19"}, {"11", "2"}, {"12", "23"}, {"13", "25"}, {"A0", "32"}, {"A1", "33"}, {"A2", "26"},
          {"A3", "27"}, {"A4", "21"}, {"A5", "22"}}},
        {"esp8266",
         {{"2", "D0"}, {"3", "D1"}, {"4", "D2"}, {"5", "D3"}, {"6", "D4"}, {"7", "D5"}, {"8", "D6"}, {"9", "D7"},
          {"10", "D8"}, {"11", "D5"}, {"12", "D6"}, {"13", "D7"}, {"A0", "A0"}, {"A1", "A0"}, {"A2", "D5"},
          {"A3", "D6"}, {"A4", "D7"}, {"A5", "D8"}}}};
    return pins;
}

void renamePins(Block& block, const std::map<std::string, std::string>& renames) {
    for (auto& [field, value] : block.fields) {
        const bool isPin = field.size() >= 3 && field.compare(field.size() - 3, 3, "PIN") == 0;
        if (const auto renamed = renames.find(value); isPin && renamed != renames.end()) {
            value = renamed->second;
        }
    }
    for (auto& [name, input] : block.inputs) {
        if (input.block) {
            renamePins(*input.block, renames);
        }
    }
    for (auto& [name, stack] : block.statements) {
        for (Block& child : stack) {
            renamePins(child, renames);
        }
    }
}

enum class Part { Main, Phone };

/// One part of all-blocks as CI compiles it for a board (tools/ci/all-blocks-for-board.py, same rules):
/// Main is every script but the one with the phone blocks, Phone that script alone (too big for the
/// Leonardo in one sketch); the Pico and the ESP boards get their own pin names.
Project allBlocksFor(const Project& allBlocks, const s2a::Board& board, Part part) {
    Project adapted = allBlocks;
    adapted.boardId = board.id;
    const auto usesPhone = [](const Script& script) {
        bool found = false;
        for (const Block& top : script.blocks) {
            forEachBlock(top, [&](const Block& block) { found = found || block.type.rfind("phone_", 0) == 0; });
        }
        return found;
    };
    const bool keepPhone = part == Part::Phone;
    adapted.scripts.erase(std::remove_if(adapted.scripts.begin(), adapted.scripts.end(),
                                         [&](const Script& script) { return usesPhone(script) != keepPhone; }),
                          adapted.scripts.end());
    if (keepPhone) {
        adapted.variables.clear();
        adapted.functions.clear();
    }
    if (board.id.rfind("pico", 0) == 0) {
        for (Script& script : adapted.scripts) {
            for (Block& top : script.blocks) {
                renamePicoPins(top);
            }
        }
    }
    if (const auto esp = espPins().find(board.id); esp != espPins().end()) {
        for (Script& script : adapted.scripts) {
            for (Block& top : script.blocks) {
                renamePins(top, esp->second);
            }
        }
    }
    return adapted;
}

// The Uno compiles every example, the other Arduino boards compile all-blocks (.github/workflows/ci.yml):
// the compile there does not validate, so a block a board cannot take shows here first (audit #200).
TEST(Examples, AllBlocksIsValidOnEveryBoardCompiledInCi) {
    const auto allBlocks = load(fs::path(S2A_EXAMPLES_DIR) / "all-blocks" / "project.json");
    ASSERT_TRUE(allBlocks.ok());
    for (const char* id : {"uno", "leonardo", "micro", "nano_every", "uno_r4_minima", "uno_r4_wifi", "pico", "pico_w", "esp32", "esp8266"}) {
        const s2a::Board* board = s2a::BoardDatabase::builtin().find(id);
        ASSERT_NE(board, nullptr) << id;
        // The phone part is compiled only on the boards that take the HC-05 / HC-06 module.
        for (const Part part : {Part::Main, Part::Phone}) {
            if (part == Part::Phone && !board->bluetoothModule) {
                continue;
            }
            const Project project = allBlocksFor(allBlocks.value(), *board, part);
            EXPECT_FALSE(project.scripts.empty()) << id;
            for (const auto& issue : s2a::validation::validate(project, s2a::BlockCatalog::builtin(), board,
                                                               s2a::Language::English)) {
                EXPECT_NE(issue.severity, s2a::validation::Severity::Error)
                    << id << ": " << s2a::validation::describe(issue, s2a::Language::English);
            }
        }
    }
}
