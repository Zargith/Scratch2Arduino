// Layout of the wiring diagrams (audit #200): on every example and on a project with a component of
// each kind, no two parts drawn on top of each other and nothing outside the picture. Not checked: a
// part over the board or the breadboard (drawn outside the parts), wires crossing parts, and the glow
// of the lights (only seen when they shine on the virtual board).
#include "all_blocks_for_board.hpp"
#include "emboite/blocks.hpp"
#include "emboite/boards.hpp"
#include "emboite/project.hpp"
#include "emboite/wiring.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

struct Box {
    double left = 0, top = 0, right = 0, bottom = 0;
    void add(double x, double y) {
        left = std::min(left, x);
        top = std::min(top, y);
        right = std::max(right, x);
        bottom = std::max(bottom, y);
    }
};

/// What the test reads of a diagram: its size, the box of each part, the points outside the picture.
struct Layout {
    double width = 0, height = 0;
    std::map<std::string, Box> parts; ///< data-part -> box of its shapes
    std::vector<std::string> outside; ///< shapes with a point out of the viewBox
};

/// Value of attribute `name` in the attributes of a tag, "" when absent (a plain search: faster than
/// std::regex on diagrams of thousands of elements).
std::string text(const std::string& attributes, const std::string& name) {
    const std::string key = " " + name + "=\"";
    const auto start = attributes.find(key);
    if (start == std::string::npos) {
        return {};
    }
    const auto from = start + key.size();
    const auto end = attributes.find('"', from);
    return end == std::string::npos ? std::string{} : attributes.substr(from, end - from);
}

std::optional<double> attribute(const std::string& attributes, const std::string& name) {
    const std::string value = text(attributes, name);
    char* end = nullptr;
    const double number = std::strtod(value.c_str(), &end);
    if (value.empty() || *end != '\0') {
        return std::nullopt; // absent, or not a plain number ("100%")
    }
    return number;
}

/// The points of a shape: corners of a rect, box of a circle, the points of a line or a polygon.
std::vector<std::pair<double, double>> points(const std::string& tag, const std::string& attributes) {
    std::vector<std::pair<double, double>> result;
    if (tag == "rect") {
        if (text(attributes, "width") == "100%") {
            return result; // the background
        }
        const double x = attribute(attributes, "x").value_or(0);
        const double y = attribute(attributes, "y").value_or(0);
        result = {{x, y}, {x + attribute(attributes, "width").value_or(0), y + attribute(attributes, "height").value_or(0)}};
    } else if (tag == "circle") {
        const double x = attribute(attributes, "cx").value_or(0);
        const double y = attribute(attributes, "cy").value_or(0);
        const double r = attribute(attributes, "r").value_or(0);
        result = {{x - r, y - r}, {x + r, y + r}};
    } else if (tag == "polyline" || tag == "polygon") {
        std::istringstream list(text(attributes, "points"));
        double x = 0;
        double y = 0;
        char comma = 0;
        while (list >> x >> comma >> y) {
            result.emplace_back(x, y);
        }
    } else if (tag == "text") {
        result = {{attribute(attributes, "x").value_or(0), attribute(attributes, "y").value_or(0)}};
    }
    return result;
}

Layout read(const std::string& svg) {
    Layout layout;
    static const std::regex element("<(/?)([a-z]+)([^>]*)>");
    std::vector<std::string> groups; ///< data-part of each open group ("" outside a part)
    for (auto it = std::sregex_iterator(svg.begin(), svg.end(), element); it != std::sregex_iterator(); ++it) {
        const std::string tag = (*it)[2].str();
        const std::string attributes = (*it)[3].str();
        if (tag == "svg") {
            if ((*it)[1].str() == "/") {
                continue;
            }
            std::istringstream box(text(attributes, "viewBox"));
            double x = 0;
            double y = 0;
            box >> x >> y >> layout.width >> layout.height;
            continue;
        }
        if (tag == "g") {
            if ((*it)[1].str() == "/") {
                groups.pop_back();
            } else {
                const std::string part = text(attributes, "data-part");
                groups.push_back(part.empty() && !groups.empty() ? groups.back() : part);
            }
            continue;
        }
        if (text(attributes, "data-sim") == "halo") {
            continue; // the glow of a light, only seen when it shines on the virtual board
        }
        const auto shape = points(tag, attributes);
        for (const auto& [x, y] : shape) {
            if (x < 0 || y < 0 || x > layout.width || y > layout.height) {
                layout.outside.push_back(std::string("<").append(tag).append(attributes).append(">"));
                break;
            }
        }
        const std::string part = groups.empty() ? std::string{} : groups.back();
        if (part.empty() || tag == "text" || shape.empty()) {
            continue; // labels may cross a neighbour a little, the shapes may not
        }
        auto [entry, added] =
            layout.parts.try_emplace(part, Box{shape[0].first, shape[0].second, shape[0].first, shape[0].second});
        for (const auto& [x, y] : shape) {
            entry->second.add(x, y);
        }
    }
    return layout;
}

bool overlap(const Box& a, const Box& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

void expectReadable(const std::string& name, const std::string& svg) {
    const Layout layout = read(svg);
    ASSERT_GT(layout.width, 0) << name;
    ASSERT_GT(layout.height, 0) << name;
    for (const std::string& shape : layout.outside) {
        ADD_FAILURE() << name << ": out of the picture (" << layout.width << " x " << layout.height << "): " << shape;
    }
    for (auto a = layout.parts.begin(); a != layout.parts.end(); ++a) {
        for (auto b = std::next(a); b != layout.parts.end(); ++b) {
            EXPECT_FALSE(overlap(a->second, b->second)) << name << ": " << a->first << " and " << b->first << " overlap";
        }
    }
}

/// The diagram of a project, checked; every component of it must be found in the drawing.
void expectReadable(const std::string& name, const emboite::project::Project& project) {
    const emboite::Board* board = emboite::BoardDatabase::builtin().find(project.boardId);
    ASSERT_NE(board, nullptr) << name << ": board " << project.boardId;
    const auto plan = emboite::wiring::plan(project, emboite::BlockCatalog::builtin(), *board, emboite::Language::English);
    const std::string svg = emboite::wiring::svg(plan, *board, project.name);
    expectReadable(name, svg);
    EXPECT_GE(read(svg).parts.size(), plan.components.size()) << name << ": parts missing from the drawing";
}

TEST(WiringLayout, NoPartOverlapsAnotherAndNothingLeavesThePictureInAnyExample) {
    std::size_t checked = 0;
    for (const auto& entry : fs::directory_iterator(EMBOITE_EXAMPLES_DIR)) {
        if (!fs::exists(entry.path() / "project.json")) {
            continue; // not a project folder
        }
        const auto project = emboite::project::load(entry.path() / "project.json");
        ASSERT_TRUE(project.ok()) << entry.path();
        expectReadable(entry.path().filename().string(), project.value());
        ++checked;
    }
    EXPECT_GE(checked, 20U);
}

// The checks themselves: a drawing with two parts on top of each other and a wire out of the picture.
TEST(WiringLayout, SeesPartsOnTopOfEachOtherAndShapesOutOfThePicture) {
    const Layout layout = read(R"(<svg xmlns="http://www.w3.org/2000/svg" width="100" height="50" viewBox="0 0 100 50">
<rect width="100%" height="100%" fill="#ECEFF1"/>
<g data-part="led|1"><rect x="10" y="10" width="20" height="20" rx="0" fill="red"/></g>
<g data-part="button|2"><g data-sim="press"><circle cx="25" cy="25" r="5" fill="black"/></g></g>
<polyline fill="none" stroke="red" stroke-width="2" points="10,10 120,10 "/>
</svg>)");
    EXPECT_EQ(layout.width, 100);
    EXPECT_EQ(layout.height, 50);
    ASSERT_EQ(layout.parts.size(), 2U);
    EXPECT_TRUE(overlap(layout.parts.at("led|1"), layout.parts.at("button|2")));
    ASSERT_EQ(layout.outside.size(), 1U);
    EXPECT_NE(layout.outside[0].find("120,10"), std::string::npos);
}

// all-blocks has a component of each kind: drawn on every board (with its pins, as CI compiles it),
// the busiest diagram there is.
TEST(WiringLayout, AComponentOfEachKindGivesAReadableDiagramOnEveryBoard) {
    const auto project = emboite::project::load(fs::path(EMBOITE_EXAMPLES_DIR) / "all-blocks" / "project.json");
    ASSERT_TRUE(project.ok());
    for (const emboite::Board& board : emboite::BoardDatabase::builtin().boards()) {
        const auto onBoard = emboite::test::allBlocksFor(project.value(), board, emboite::test::Part::Main);
        expectReadable("all-blocks on " + board.id, onBoard);
    }
}

} // namespace
