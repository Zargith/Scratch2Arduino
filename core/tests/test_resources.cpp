#include "emboite/resources.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

namespace {

TEST(Resources, EmbedsTheTranslationCatalogs) {
    const auto french = emboite::resources::find("resources/i18n/fr.json");
    ASSERT_TRUE(french.has_value());
    EXPECT_NE(french->find("Emboîte"), std::string_view::npos);
    EXPECT_TRUE(emboite::resources::find("resources/i18n/en.json").has_value());
}

TEST(Resources, UnknownPathIsNotFound) {
    EXPECT_FALSE(emboite::resources::find("does/not/exist.json").has_value());
    EXPECT_FALSE(emboite::resources::find("").has_value());
}

TEST(Resources, AllIsSortedByPath) {
    const auto& all = emboite::resources::all();
    EXPECT_TRUE(std::is_sorted(all.begin(), all.end(),
                               [](const auto& a, const auto& b) { return a.path < b.path; }));
}

TEST(Resources, ListFiltersByPrefix) {
    const auto catalogs = emboite::resources::list("resources/i18n/");
    ASSERT_EQ(catalogs.size(), 2U);
    EXPECT_EQ(catalogs[0].path, "resources/i18n/en.json");
    EXPECT_EQ(catalogs[1].path, "resources/i18n/fr.json");
    EXPECT_TRUE(emboite::resources::list("nothing/").empty());
}

// The Arduino helpers of the sketches (#199): each file is written into a golden sketch, and the
// golden sketches are the ones the CI compiles for every board (examples, all-blocks).
TEST(Resources, EverySketchHelperIsInAGoldenSketchCompiledByTheCi) {
    const auto helpers = emboite::resources::list("resources/sketch-helpers/");
    // A file missing from kHelperOrder (codegen.cpp) is never written: it is then in no golden sketch.
    ASSERT_FALSE(helpers.empty());
    std::string sketches;
    for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(EMBOITE_GOLDEN_DIR) / "codegen")) {
        if (entry.path().extension() == ".ino") {
            std::ifstream file(entry.path(), std::ios::binary);
            sketches.append(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        }
    }
    ASSERT_FALSE(sketches.empty());
    for (const auto& helper : helpers) {
        EXPECT_FALSE(helper.data.empty()) << helper.path;
        EXPECT_NE(sketches.find(helper.data), std::string::npos) << helper.path << " is in no golden sketch";
    }
}

} // namespace
