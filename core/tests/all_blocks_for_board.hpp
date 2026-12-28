#pragma once

// examples/projects/all-blocks as CI compiles it for a board (tools/ci/all-blocks-for-board.py, same
// rules): used by test_examples.cpp (validity) and test_wiring_layout.cpp (diagrams).

#include "emboite/boards.hpp"
#include "emboite/project.hpp"

#include <algorithm>
#include <map>
#include <string>

namespace emboite::test {

using project::Block;
using project::Project;
using project::Script;

/// The Pico has no A0 to A5: the LED matrix goes on GP20 / GP21 / GP22, the other pins on its three
/// analog inputs.
inline void renamePicoPins(Block& block) {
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
/// same abilities (PWM, analog input), some shared (a warning of the wiring view, not an error). For a
/// compile check only, not a wiring to follow (strapping and boot pins are used). Kept the same as
/// ESP_PINS in tools/ci/all-blocks-for-board.py; the ESP8266 keeps its I2C pins D1 / D2 for the screens.
inline const std::map<std::string, std::map<std::string, std::string>>& espPins() {
    static const std::map<std::string, std::map<std::string, std::string>> pins = {
        {"esp32",
         {{"2", "4"}, {"3", "5"}, {"4", "13"}, {"5", "14"}, {"6", "15"}, {"7", "16"}, {"8", "17"}, {"9", "18"},
          {"10", "19"}, {"11", "2"}, {"12", "23"}, {"13", "25"}, {"A0", "32"}, {"A1", "33"}, {"A2", "26"},
          {"A3", "27"}, {"A4", "21"}, {"A5", "22"}}},
        {"esp8266",
         {{"2", "D7"}, {"3", "D5"}, {"4", "D6"}, {"5", "D3"}, {"6", "D4"}, {"7", "D0"}, {"8", "D6"}, {"9", "D7"},
          {"10", "D8"}, {"11", "D5"}, {"12", "D6"}, {"13", "D7"}, {"A0", "A0"}, {"A1", "A0"}, {"A2", "D5"},
          {"A3", "D6"}, {"A4", "D7"}, {"A5", "D8"}}}};
    return pins;
}

inline void renamePins(Block& block, const std::map<std::string, std::string>& renames) {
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
inline Project allBlocksFor(const Project& allBlocks, const emboite::Board& board, Part part) {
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

} // namespace emboite::test
