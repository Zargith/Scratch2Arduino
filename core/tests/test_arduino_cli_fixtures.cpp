// Real outputs of the pinned arduino-cli (1.5.1, core arduino:avr 1.8.8), captured with the same
// flags as the app (--json --no-color, data/arduino-cli-1.5.1/README.md), replayed through
// ArduinoCli, the diagnosis and the fr / en message (audit #200). When arduino-cli is updated,
// capture them again: a change of its output then shows here instead of in a classroom.
#include "test_directories.hpp"
#include "emboite/arduino_cli.hpp"
#include "emboite/boards.hpp"
#include "emboite/diagnostics.hpp"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

namespace fs = std::filesystem;
using emboite::Language;
using emboite::process::Command;
using emboite::process::Output;
using namespace emboite::toolchain;

std::string readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file.good()) << "missing fixture " << path.u8string();
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

/// The captured run `name`: stdout, stderr and exit code.
Output captured(const std::string& name) {
    const fs::path dir = fs::path(EMBOITE_TESTS_DATA_DIR) / "arduino-cli-1.5.1";
    Output output;
    output.out = readFile(dir / (name + ".out"));
    output.err = readFile(dir / (name + ".err"));
    output.exitCode = static_cast<int>(std::strtol(readFile(dir / (name + ".code")).c_str(), nullptr, 10));
    return output;
}

/// An arduino-cli whose single run answers with the captured output `name`.
ArduinoCli replaying(const std::string& name) {
    return ArduinoCli("/opt/arduino-cli", testDirectories(),
                      [output = captured(name)](const Command&) -> emboite::Result<Output> { return output; });
}

const emboite::Board& uno() {
    return *emboite::BoardDatabase::builtin().find("uno");
}

Diagnosis compileDiagnosis(const std::string& name) {
    const auto outcome = replaying(name).compile("/home/eleve/Projets/sketch", uno(), "/build");
    if (!outcome.ok()) {
        ADD_FAILURE() << name << ": " << outcome.error().detail;
        return {};
    }
    EXPECT_FALSE(outcome.value().success);
    return diagnoseCompile(outcome.value());
}

Diagnosis uploadDiagnosis(const std::string& name) {
    const auto outcome = replaying(name).upload("/home/eleve/Projets/sketch", uno(), "/build", "/dev/ttyACM0");
    if (!outcome.ok()) {
        ADD_FAILURE() << name << ": " << outcome.error().detail;
        return {};
    }
    EXPECT_FALSE(outcome.value().success);
    return diagnoseUpload(outcome.value(), "/dev/ttyACM0");
}

/// The message in both languages, checked to be written (no key, no placeholder left).
void expectMessages(const Diagnosis& diagnosis, const std::string& mustContain = "") {
    for (const Language language : {Language::French, Language::English}) {
        const std::string message = describe(diagnosis, language);
        EXPECT_FALSE(message.empty());
        EXPECT_EQ(message.find('{'), std::string::npos) << message;
        EXPECT_EQ(message.find("text."), std::string::npos) << message;
        if (!mustContain.empty()) {
            EXPECT_NE(message.find(mustContain), std::string::npos) << message;
        }
    }
}

TEST(ArduinoCliFixtures, ATypoIsACompilerError) {
    const Diagnosis diagnosis = compileDiagnosis("compile-typo");
    EXPECT_EQ(diagnosis.problem, Problem::CompilerError);
    expectMessages(diagnosis);
    const auto outcome = replaying("compile-typo").compile("/s", uno(), "/build");
    ASSERT_TRUE(outcome.ok());
    const auto messages = parseCompilerMessages(outcome.value().err);
    ASSERT_FALSE(messages.empty());
    EXPECT_EQ(messages.front().line, 1);
    EXPECT_EQ(messages.front().column, 16);
    EXPECT_NE(messages.front().text.find("pinMod"), std::string::npos);
}

TEST(ArduinoCliFixtures, AMissingLibraryIsNamed) {
    const Diagnosis diagnosis = compileDiagnosis("compile-missing-library");
    EXPECT_EQ(diagnosis.problem, Problem::LibraryMissing);
    expectMessages(diagnosis, "NoSuchLibrary");
}

TEST(ArduinoCliFixtures, ASketchTooBigForTheBoard) {
    const Diagnosis diagnosis = compileDiagnosis("compile-sketch-too-big");
    EXPECT_EQ(diagnosis.problem, Problem::SketchTooBig);
    expectMessages(diagnosis);
}

TEST(ArduinoCliFixtures, AMissingCore) {
    const Diagnosis diagnosis = compileDiagnosis("compile-missing-core");
    EXPECT_EQ(diagnosis.problem, Problem::PlatformMissing);
    expectMessages(diagnosis);
}

TEST(ArduinoCliFixtures, AnUnpluggedBoard) {
    const Diagnosis diagnosis = uploadDiagnosis("upload-port-missing");
    EXPECT_EQ(diagnosis.problem, Problem::PortNotFound);
    expectMessages(diagnosis, "/dev/ttyACM0");
}

TEST(ArduinoCliFixtures, APortWithoutPermission) {
    const Diagnosis diagnosis = uploadDiagnosis("upload-port-denied");
    EXPECT_EQ(diagnosis.problem, Problem::PortPermissionDenied);
    expectMessages(diagnosis);
}

} // namespace
