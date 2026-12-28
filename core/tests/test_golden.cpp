// Golden outputs (#199): the sketch generated for every example project (and for all-blocks on
// every board), and every call the Live interpreter makes to the board while it runs them, compared
// with files made before the block handlers moved to a shared table. A refactor must not change
// one byte of them. To write them again (only for a deliberate change of the output):
//   EMBOITE_UPDATE_GOLDEN=1 ctest --test-dir build -R Golden
#include "all_blocks_for_board.hpp"
#include "parity_inputs.hpp"
#include "emboite/blocks.hpp"
#include "emboite/boards.hpp"
#include "emboite/codegen.hpp"
#include "emboite/live.hpp"
#include "emboite/process.hpp"
#include "emboite/project.hpp"
#include "emboite/script.hpp"
#include "emboite/usercode.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using emboite::project::Project;
using emboite::test::Part;

constexpr long long kLiveMs = 6000; ///< Live run of each project, in steps of 1 ms.
constexpr std::uint32_t kSeed = 199;

/// The boards all-blocks is compiled for in CI, plus the Nano and the Mega (other pins, phone port).
const std::vector<std::string>& goldenBoards() {
    static const std::vector<std::string> boards = {"uno",  "nano",   "mega",          "leonardo",
                                                    "micro", "nano_every", "uno_r4_minima", "uno_r4_wifi",
                                                    "pico", "pico_w", "esp32",         "esp8266"};
    return boards;
}

bool updating() {
    return emboite::process::environmentPath("EMBOITE_UPDATE_GOLDEN") == "1";
}

/// CI compares, it never writes: an update there would make the tests pass without checking.
bool onCi() {
    return !emboite::process::environmentPath("CI").empty();
}

std::string readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream content;
    content << file.rdbuf();
    return content.str();
}

/// Compares `actual` with the golden file `name` (or writes it with EMBOITE_UPDATE_GOLDEN=1).
void expectGolden(const std::string& name, const std::string& actual) {
    const fs::path path = fs::path(EMBOITE_GOLDEN_DIR) / name;
    if (updating()) {
        ASSERT_FALSE(onCi()) << "EMBOITE_UPDATE_GOLDEN=1 is for a developer's machine, not for CI";
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << actual;
        return;
    }
    ASSERT_TRUE(fs::exists(path)) << path.u8string() << " is missing: run the tests with EMBOITE_UPDATE_GOLDEN=1";
    const std::string expected = readFile(path);
    if (expected == actual) {
        return;
    }
    // The first different line, rather than two whole files.
    std::istringstream a(expected);
    std::istringstream b(actual);
    std::string lineA;
    std::string lineB;
    int number = 1;
    while (true) {
        const bool moreA = static_cast<bool>(std::getline(a, lineA));
        const bool moreB = static_cast<bool>(std::getline(b, lineB));
        if (!moreA && !moreB) {
            break;
        }
        if (!moreA || !moreB || lineA != lineB) {
            ADD_FAILURE() << name << " differs at line " << number << "\n  golden: " << (moreA ? lineA : "<end>")
                          << "\n  now:    " << (moreB ? lineB : "<end>");
            return;
        }
        ++number;
    }
    ADD_FAILURE() << name << " differs (line endings?)";
}

/// What is generated: the example projects, then all-blocks on each board (and its phone part).
std::vector<std::pair<std::string, Project>> goldenProjects() {
    std::vector<std::pair<std::string, Project>> projects;
    std::vector<fs::path> folders;
    for (const auto& entry : fs::directory_iterator(EMBOITE_EXAMPLES_DIR)) {
        if (entry.path().filename() != "all-blocks" && fs::exists(entry.path() / "project.json")) {
            folders.push_back(entry.path());
        }
    }
    std::sort(folders.begin(), folders.end());
    for (const fs::path& folder : folders) {
        auto loaded = emboite::project::load(folder / "project.json");
        EXPECT_TRUE(loaded.ok()) << folder.u8string();
        if (loaded.ok()) {
            projects.emplace_back(folder.filename().u8string(), loaded.value());
        }
    }
    const auto allBlocks = emboite::project::load(fs::path(EMBOITE_EXAMPLES_DIR) / "all-blocks" / "project.json");
    EXPECT_TRUE(allBlocks.ok());
    if (!allBlocks.ok()) {
        return projects;
    }
    for (const std::string& id : goldenBoards()) {
        const emboite::Board* board = emboite::BoardDatabase::builtin().find(id);
        EXPECT_NE(board, nullptr) << id;
        if (board == nullptr) {
            continue;
        }
        projects.emplace_back("all-blocks." + id, allBlocksFor(allBlocks.value(), *board, Part::Main));
        if (board->bluetoothModule || board->bluetooth) {
            projects.emplace_back("all-blocks." + id + ".phone",
                                  allBlocksFor(allBlocks.value(), *board, Part::Phone));
        }
    }
    return projects;
}

/// The project as Build compiles it: Python or JavaScript "My code" converted to C++ (build.cpp).
Project asBuilt(const Project& project) {
    const bool convert = project.language == emboite::project::ProgramLanguage::Blocks && project.userCode &&
                         emboite::script::isScript(project.userCode->language) && emboite::usercode::usesUserCode(project);
    return convert ? emboite::codegen::withCppUserCode(project) : project;
}

/// Every call of the interpreter to the board, grouped by millisecond: "<ms>: <call>; <call>".
/// Consecutive milliseconds with the same calls are written once: "<first>-<last> x<count>: ...".
struct LoggingPins final : emboite::live::Pins {
    std::ostringstream log;
    long long now = 0;
    std::string group;      ///< Calls of the millisecond `groupMs`.
    long long groupMs = -1;
    std::string written;    ///< Calls of the group waiting to be written, and its milliseconds.
    long long first = 0;
    long long latest = 0;
    long long repeats = 0;

    void line(const std::string& text) {
        if (now != groupMs) {
            endGroup();
            groupMs = now;
        }
        group += group.empty() ? text : "; " + text;
    }
    void endGroup() {
        if (group.empty()) {
            return;
        }
        if (repeats > 0 && group == written && groupMs == latest + 1) {
            latest = groupMs;
            ++repeats;
        } else {
            write();
            written = group;
            first = latest = groupMs;
            repeats = 1;
        }
        group.clear();
    }
    void write() {
        if (repeats == 1) {
            log << first << ": " << written << '\n';
        } else if (repeats > 1) {
            log << first << '-' << latest << " x" << repeats << ": " << written << '\n';
        }
        repeats = 0;
    }
    void flush() {
        endGroup();
        write();
    }
    static std::string join(const std::array<int, 4>& values) {
        return std::to_string(values[0]) + "," + std::to_string(values[1]) + "," + std::to_string(values[2]) + "," +
               std::to_string(values[3]);
    }

    void setMode(int pin, emboite::live::PinMode mode) override {
        line("mode " + std::to_string(pin) + " " + std::to_string(static_cast<int>(mode)));
    }
    void digitalWrite(int pin, bool high) override {
        line("digital " + std::to_string(pin) + " " + (high ? "1" : "0"));
    }
    void analogWrite(int pin, int value) override {
        line("analog " + std::to_string(pin) + " " + std::to_string(value));
    }
    bool digitalRead(int pin) override { return emboite::parity::digitalInput(pin, now); }
    int analogRead(int pin) override { return emboite::parity::analogInput(pin, now); }
    void tone(int pin, int frequency, int ms) override {
        line("tone " + std::to_string(pin) + " " + std::to_string(frequency) + " " + std::to_string(ms));
    }
    void servoWrite(int pin, int angle) override {
        line("servo " + std::to_string(pin) + " " + std::to_string(angle));
    }
    void stepper(const std::array<int, 4>& pins, long steps, int rpm) override {
        line("stepper " + join(pins) + " " + std::to_string(steps) + " " + std::to_string(rpm));
    }
    void digits(int clk, int dio, std::optional<long> number) override {
        line("digits " + std::to_string(clk) + " " + std::to_string(dio) + " " +
             (number ? std::to_string(*number) : std::string("off")));
    }
    double distance(int trig, int echo) override {
        line("distance " + std::to_string(trig) + " " + std::to_string(echo));
        return emboite::parity::distanceInput(now);
    }
    std::optional<std::pair<double, double>> dht(int pin, int model) override {
        line("dht " + std::to_string(pin) + " " + std::to_string(model));
        return std::pair{21.5 + static_cast<double>((now / 1000) % 5), 40.0};
    }
    void lcdLine(int row, const std::string& text) override { line("lcd " + std::to_string(row) + " " + text); }
    void lcd16Line(const std::array<int, 6>& pins, int row, const std::string& text) override {
        line("lcd16 " + std::to_string(pins[0]) + " " + std::to_string(row) + " " + text);
    }
    void oledLine(int row, const std::string& text) override { line("oled " + std::to_string(row) + " " + text); }
    void pixels(int pin, int count, int index, int red, int green, int blue) override {
        line("pixels " + std::to_string(pin) + " " + std::to_string(count) + " " + std::to_string(index) + " " +
             std::to_string(red) + "," + std::to_string(green) + "," + std::to_string(blue));
    }
    void matrixRow(int din, int clk, int cs, int row, int bits) override {
        line("matrix " + std::to_string(din) + "," + std::to_string(clk) + "," + std::to_string(cs) + " " +
             std::to_string(row) + " " + std::to_string(bits));
    }
    void reset() override { line("reset"); }
    /// A word from the phone every 1.5 s, in turn.
    std::optional<std::string> phoneMessage() override {
        static const std::array<const char*, 4> kWords = {"on", "off", "42", "avance"};
        if (now % 1500 != 750) {
            return std::nullopt;
        }
        return std::string(kWords.at(static_cast<std::size_t>((now / 1500) % 4)));
    }
    void phoneSend(const std::string& text) override { line("phone " + text); }
    void phoneModule(int rx, int tx) override {
        line("phone-module " + std::to_string(rx) + " " + std::to_string(tx));
    }
};

std::string liveLog(const Project& project) {
    const emboite::Board& board = *emboite::BoardDatabase::builtin().find(project.boardId);
    LoggingPins pins;
    emboite::live::Interpreter interpreter(project, emboite::BlockCatalog::builtin(), board, pins);
    interpreter.seedRandom(kSeed);
    for (long long ms = 0; ms <= kLiveMs && !interpreter.finished(); ++ms) {
        pins.now = ms;
        interpreter.step(std::chrono::milliseconds(ms));
        for (const std::string& printed : interpreter.takeOutput()) {
            pins.line("print " + printed);
        }
    }
    pins.flush();
    return pins.log.str();
}

TEST(Golden, GeneratedSketchesDoNotChange) {
    const auto projects = goldenProjects();
    EXPECT_GE(projects.size(), 30U);
    for (const auto& [name, project] : projects) {
        const Project built = asBuilt(project);
        const auto sketch = emboite::codegen::generate(built, emboite::BlockCatalog::builtin(),
                                                   emboite::BoardDatabase::builtin().find(built.boardId));
        expectGolden("codegen/" + name + ".ino", sketch.source);
        std::string lines;
        for (const auto& [id, line] : sketch.blockLines) {
            lines += id + " " + std::to_string(line) + "\n";
        }
        expectGolden("codegen/" + name + ".lines", lines);
    }
}

TEST(Golden, LiveRunsDoNotChange) {
    for (const auto& [name, project] : goldenProjects()) {
        expectGolden("live/" + name + ".trace", liveLog(project));
    }
}

/// A golden file of a project that no longer exists (renamed example, board taken out) would stay
/// in the repository, checked by nothing.
TEST(Golden, EveryFileBelongsToAProject) {
    std::set<std::string> expected;
    for (const auto& [name, project] : goldenProjects()) {
        expected.insert("codegen/" + name + ".ino");
        expected.insert("codegen/" + name + ".lines");
        expected.insert("live/" + name + ".trace");
    }
    for (const char* folder : {"codegen", "live"}) {
        const fs::path directory = fs::path(EMBOITE_GOLDEN_DIR) / folder;
        if (!fs::exists(directory)) {
            continue;
        }
        for (const auto& entry : fs::directory_iterator(directory)) {
            const std::string name = std::string(folder) + "/" + entry.path().filename().u8string();
            EXPECT_EQ(expected.count(name), 1U) << name << " belongs to no project: delete it";
        }
    }
}

} // namespace
