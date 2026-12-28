#include "emboite/version.hpp"

#include <gtest/gtest.h>
#include <string>

namespace {

TEST(Version, MatchesComponents) {
    const std::string expected = std::to_string(emboite::version::kMajor) + "." +
                                 std::to_string(emboite::version::kMinor) + "." +
                                 std::to_string(emboite::version::kPatch);
    EXPECT_EQ(expected, emboite::version::kString);
}

TEST(Version, HasAppName) {
    EXPECT_STREQ(emboite::version::kAppName, "Emboîte");
}

} // namespace
