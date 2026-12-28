// Unit tests of the emboite-cli command line reading (audit #326): the process tests of this folder
// only see the exit codes, these see what parse() keeps.
#include "options.hpp"

#include <gtest/gtest.h>

using emboite::cli::parse;

TEST(CliOptions, TakesTheCommandAndItsArguments) {
    const auto options = parse({"compile", "blink.emboite", "extra"});
    EXPECT_EQ(options.command, "compile");
    EXPECT_EQ(options.positional, (std::vector<std::string>{"blink.emboite", "extra"}));
    EXPECT_TRUE(options.badOption.empty());
    EXPECT_TRUE(options.unknownOption.empty());
}

TEST(CliOptions, ReadsOptionValuesWithASpaceOrAnEqualsSign) {
    const auto options = parse({"upload", "--board=mega", "-p", "/dev/ttyUSB0", "--to", "cpp", "--svg=out.svg"});
    EXPECT_EQ(options.command, "upload");
    EXPECT_EQ(options.boardId, "mega");
    EXPECT_TRUE(options.boardGiven);
    EXPECT_EQ(options.port, "/dev/ttyUSB0");
    EXPECT_EQ(options.to, "cpp");
    EXPECT_EQ(options.svg, "out.svg");
}

TEST(CliOptions, OptionsMayComeBeforeTheCommand) {
    const auto options = parse({"--verbose", "--lang", "en", "boards"});
    EXPECT_EQ(options.command, "boards");
    EXPECT_TRUE(options.verbose);
    EXPECT_EQ(options.language, emboite::Language::English);
}

TEST(CliOptions, KeepsTheFirstUnknownOptionToRefuseIt) {
    const auto options = parse({"compile", "--bord", "uno", "--verbos"});
    EXPECT_EQ(options.unknownOption, "--bord");
}

TEST(CliOptions, KeepsAMissingOrEmptyValueAsBadOption) {
    EXPECT_EQ(parse({"compile", "--board"}).badOption, "--board");
    EXPECT_EQ(parse({"compile", "--port="}).badOption, "--port");
}

TEST(CliOptions, RefusesWrongSeconds) {
    EXPECT_EQ(parse({"live", "p", "--seconds", "abc"}).badOption, "--seconds");
    EXPECT_EQ(parse({"live", "p", "--seconds", "-3"}).badOption, "--seconds");
    EXPECT_EQ(parse({"live", "p", "--seconds", "nan"}).badOption, "--seconds");
    EXPECT_DOUBLE_EQ(parse({"live", "p", "--seconds", "2.5"}).seconds, 2.5);
}

TEST(CliOptions, DoubleDashEndsTheOptions) {
    const auto options = parse({"compile", "--", "--odd-name.ino"});
    EXPECT_TRUE(options.unknownOption.empty());
    EXPECT_EQ(options.positional, (std::vector<std::string>{"--odd-name.ino"}));
}

TEST(CliOptions, HelpAndVersionStandInForTheCommand) {
    EXPECT_EQ(parse({"--help"}).command, "--help");
    EXPECT_TRUE(parse({"--help"}).unknownOption.empty());
    EXPECT_EQ(parse({"--version"}).command, "--version");
}
