// s2a-cli - Scratch2Arduino toolchain from the command line.
//
//   s2a-cli boards                                 supported boards
//   s2a-cli ports                                  plugged-in boards
//   s2a-cli bluetooth                              Bluetooth boards around (ESP32), as bt:<address> ports
//   s2a-cli setup [--board <id>]                   install the tools for a board (by default: the shipped boards)
//   s2a-cli board list|install <package>...|remove <package>  optional board packages (ESP32, ESP8266...)
//   s2a-cli generate <project>                     print the Arduino code of a project
//   s2a-cli wiring <project> [--svg <file>]        components to wire, their pins and the warnings (and the diagram)
//   s2a-cli compile <sketch|project> [--board <id>] compile a sketch folder or a project
//   s2a-cli upload <sketch|project> --port <port> [--board <id>]
//   s2a-cli live <project> --port <port> [--seconds <n>]  run the blocks live (Ctrl+C stops)
//   s2a-cli convert <file> --to cpp|python|javascript  rewrite a .ino/.cpp, .py or .js program in another language
//   s2a-cli lib list|search <words>|install <name>[@<version>]|remove <name>  Arduino libraries
//   s2a-cli version                                this tool's and arduino-cli's versions
// A project is a .s2a file or a project.json; its board is used unless --board is given.
//   options: --lang fr|en, --verbose; "--board=uno" works too, "--" ends the options.
// Exit codes: 0 done, 1 failed, 2 wrong command line (the usage then goes to stderr).
#include "s2a/arduino_cli.hpp"
#include "s2a/board_packages.hpp"
#include "s2a/boards.hpp"
#include "s2a/codegen.hpp"
#include "s2a/convert.hpp"
#include "s2a/diagnostics.hpp"
#include "s2a/i18n.hpp"
#include "s2a/live.hpp"
#include "s2a/network.hpp"
#include "s2a/project.hpp"
#include "s2a/rosetta.hpp"
#include "s2a/script.hpp"
#include "s2a/serial.hpp"
#include "s2a/validator.hpp"
#include "s2a/wiring.hpp"
#include "s2a/version.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <set>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

namespace fs = std::filesystem;
using s2a::Language;
using s2a::toolchain::ArduinoCli;

constexpr int kSuccess = 0;
constexpr int kFailure = 1;
constexpr int kUsage = 2;

struct Options {
    std::string command;
    std::vector<std::string> positional;
    std::string boardId{s2a::BoardDatabase::kDefaultBoardId};
    std::string port;
    Language language = s2a::detectSystemLanguage();
    bool verbose = false;
    bool boardGiven = false;
    double seconds = 0; ///< live: stop after this many seconds (0 = until Ctrl+C).
    std::string svg;    ///< wiring: also write the diagram to this SVG file.
    std::string to;     ///< convert: target language (cpp, python, javascript).
    std::string unknownOption; ///< first argument starting with "-" that is not an option (refused).
    std::string badOption;     ///< first option whose value is missing, empty or wrong (refused).
};

std::atomic<bool> stopRequested{false};
/// Live mode turned the board's outputs off (a closed Windows console waits for it).
std::atomic<bool> outputsReset{false};

static_assert(std::atomic<bool>::is_always_lock_free, "the signal handlers need lock-free flags");

/// The first signal asks Live mode to stop (outputs turned off); a second one, while the reset
/// does not answer, quits at once.
extern "C" void onStopSignal(int signal) {
    if (stopRequested.exchange(true)) {
        std::signal(signal, SIG_DFL);
        std::raise(signal);
    }
}

#ifdef _WIN32
/// Windows ends the process as soon as this returns for a closed console, a logoff or a shutdown:
/// wait (less than the 5 seconds Windows grants) until Live mode has turned the outputs off.
BOOL WINAPI onConsoleEvent(DWORD event) {
    const bool again = stopRequested.exchange(true);
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT) {
        return again ? FALSE : TRUE; // FALSE: the default handler ends the process
    }
    constexpr int kWaitSteps = 80; // 80 x 50 ms = 4 s
    for (int step = 0; step < kWaitSteps && !outputsReset; ++step) {
        Sleep(50);
    }
    return TRUE;
}
#endif

/// Ctrl+C, SIGTERM, a closed terminal (SIGHUP) or console (Windows): stop Live mode cleanly.
void catchStopSignals() {
    std::signal(SIGINT, onStopSignal);
    std::signal(SIGTERM, onStopSignal);
#ifdef _WIN32
    std::signal(SIGBREAK, onStopSignal);
    SetConsoleCtrlHandler(onConsoleEvent, TRUE);
#else
    std::signal(SIGHUP, onStopSignal);
    std::signal(SIGPIPE, SIG_IGN); // output piped to a program that quit: keep going to the reset
#endif
}

/// Turns the board's outputs off on every way out of Live mode: return, link error, exception.
/// Without it a motor driven from the command line kept running after an error (#310).
class OutputsOff {
public:
    explicit OutputsOff(s2a::live::LiveLink& link) : link_(link) {}
    ~OutputsOff() {
        try {
            link_.reset();
        } catch (...) { // NOLINT(bugprone-empty-catch): nothing more can be done in a destructor
        }
        outputsReset = true;
    }
    OutputsOff(const OutputsOff&) = delete;
    OutputsOff& operator=(const OutputsOff&) = delete;
    OutputsOff(OutputsOff&&) = delete;
    OutputsOff& operator=(OutputsOff&&) = delete;

private:
    s2a::live::LiveLink& link_;
};

/// ".json" in any case ("Project.JSON" too).
bool hasJsonExtension(const fs::path& path) {
    std::string extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension == ".json";
}

/// The whole file, or nothing when it cannot be opened (missing, a folder, no permission) or read.
std::optional<std::string> readFile(const fs::path& path) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) {
        return std::nullopt;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    std::ostringstream content;
    content << file.rdbuf();
    if (file.bad()) {
        return std::nullopt;
    }
    return content.str();
}

/// Writes the whole file; false when it cannot be written (full disk, no permission).
bool writeFile(const fs::path& path, const std::string& content) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << content;
    file.close(); // flushes: a full disk shows here
    return !file.fail();
}

/// Absolute sketch folder: "." and "blink/" become the folder itself.
fs::path sketchPath(const std::string& argument) {
    fs::path path = fs::absolute(fs::u8path(argument)).lexically_normal();
    if (!path.has_filename() && path.has_parent_path()) {
        path = path.parent_path();
    }
    return path;
}

/// Build folder for one sketch and board. Two sketches with the same name in different
/// folders must not share it (one compilation would upload the other's binary).
fs::path buildDirectory(const fs::path& sketch, const s2a::Board& board) {
    const std::size_t hash = std::hash<std::string>{}(sketch.generic_u8string());
    return s2a::toolchain::userDataDirectory() / "build" /
           (sketch.filename().u8string() + "-" + board.id + "-" + std::to_string(hash % 1000000007U));
}

class Cli {
public:
    explicit Cli(Options options) : options_(std::move(options)) {}

    int run();

private:
    [[nodiscard]] std::string tr(std::string_view key, const s2a::TranslationParams& params = {}) const {
        return s2a::tr(key, options_.language, params);
    }
    void print(std::string_view key, const s2a::TranslationParams& params = {}) const {
        std::cout << tr(key, params) << '\n';
    }
    void fail(std::string_view key, const s2a::TranslationParams& params = {}) const {
        std::cerr << tr(key, params) << '\n';
    }
    /// A wrong command line: the usage on stderr, exit code 2.
    int usageError() const {
        fail("cli.usage");
        return kUsage;
    }
    void fileFailed(const fs::path& path, s2a::ErrorCode code) const {
        std::cerr << path.u8string() << ": " << tr(s2a::errorMessageKey(code)) << '\n';
    }
    int report(const s2a::toolchain::Diagnosis& diagnosis) const {
        // No "Install Rosetta" button here: the Terminal command instead.
        if (diagnosis.problem == s2a::toolchain::Problem::ToolWrongProcessor && s2a::rosetta::missing()) {
            fail("rosetta.needed_cli", {{"command", std::string(s2a::rosetta::kInstallCommand)}});
        } else {
            std::cerr << s2a::toolchain::describe(diagnosis, options_.language) << '\n';
        }
        for (const auto& message : diagnosis.messages) {
            std::cerr << "  " << fs::u8path(message.file).filename().u8string() << ':' << message.line << ": "
                      << message.text << '\n';
        }
        if (options_.verbose) {
            std::cerr << "\n" << diagnosis.technical << '\n';
        }
        return kFailure;
    }

    [[nodiscard]] const s2a::Board* board() const { return findBoard(options_.boardId); }
    /// The board with this id, or nullptr after printing the known ids.
    [[nodiscard]] const s2a::Board* findBoard(const std::string& id) const;
    /// --board when given, else the project's board; nullptr after printing why, with the exit code
    /// in `status`: 2 for a wrong --board, 1 for a project whose board is unknown.
    [[nodiscard]] const s2a::Board* boardFor(const s2a::project::Project& project, int& status) const;
    /// Turns the outputs off and prints `key`; 1 with the message when the board did not answer.
    int stopLive(s2a::live::LiveLink& link, std::string_view key) const;
    [[nodiscard]] std::optional<ArduinoCli> arduinoCli() const;
    int ensurePlatform(const ArduinoCli& cli, const s2a::Board& board) const;
    int ensureLibraries(const ArduinoCli& cli, const fs::path& ino) const;
    int compile(const ArduinoCli& cli, const s2a::Board& board, const fs::path& sketch, const fs::path& build) const;

    [[nodiscard]] std::optional<s2a::project::Project> loadProject(const fs::path& path) const;
    /// Runs the validator, as Check / Upload / Live in the application: prints the issues, false on an error.
    [[nodiscard]] bool blocksAreValid(const s2a::project::Project& project, const s2a::Board* board) const;
    /// Sketch folder to compile: the folder itself, or the code generated from a project.
    [[nodiscard]] std::optional<fs::path> sketchFor(const fs::path& path, const s2a::Board*& board) const;

    int boards() const;
    int ports() const;
    int bluetooth() const;
    int setup() const;
    int generateCommand() const;
    int convertCommand() const;
    int wiringCommand() const;
    int compileCommand() const;
    int uploadCommand() const;
    int liveCommand() const;
    /// lib list | search <words> | install <name>[@<version>] | remove <name>
    int libCommand() const;
    /// board list | install <package>... | remove <package>
    int boardCommand() const;
    /// Python and JavaScript projects in Live mode.
    int runScript(const s2a::project::Project& project, const s2a::Board& selected, s2a::live::LiveLink& link) const;
    int version() const;

    Options options_;
};

const s2a::Board* Cli::findBoard(const std::string& id) const {
    const auto& database = s2a::BoardDatabase::builtin();
    if (const auto* found = database.find(id)) {
        return found;
    }
    std::string ids;
    for (const auto& known : database.boards()) {
        ids += (ids.empty() ? "" : ", ") + known.id;
    }
    fail("cli.unknown_board", {{"board", id}, {"boards", ids}});
    return nullptr;
}

const s2a::Board* Cli::boardFor(const s2a::project::Project& project, int& status) const {
    status = options_.boardGiven ? kUsage : kFailure;
    return findBoard(options_.boardGiven ? options_.boardId : project.boardId);
}

int Cli::stopLive(s2a::live::LiveLink& link, std::string_view key) const {
    link.reset();
    if (const auto error = link.takeError()) {
        std::cerr << tr(s2a::errorMessageKey(error->code)) << '\n'; // the outputs may still be on
        return kFailure;
    }
    print(key);
    return kSuccess;
}

std::optional<ArduinoCli> Cli::arduinoCli() const {
    const fs::path executable = s2a::toolchain::locateArduinoCli();
    if (executable.empty()) {
        fail("cli.arduino_cli_missing");
        return std::nullopt;
    }
    return ArduinoCli(executable, s2a::toolchain::Directories::defaults());
}

int Cli::ensurePlatform(const ArduinoCli& cli, const s2a::Board& board) const {
    const auto installed = cli.isPlatformInstalled(board.platform);
    if (!installed.ok()) {
        std::cerr << tr(s2a::errorMessageKey(installed.error().code)) << '\n';
        if (options_.verbose) {
            std::cerr << installed.error().detail << '\n';
        }
        return kFailure;
    }
    if (installed.value()) {
        return kSuccess;
    }
    print("cli.installing_platform", {{"board", board.name}});
    const auto outcome = s2a::toolchain::installPackageOf(cli, board);
    if (!outcome.ok()) {
        std::cerr << tr(s2a::errorMessageKey(outcome.error().code)) << '\n';
        return kFailure;
    }
    if (const auto diagnosis = s2a::toolchain::diagnoseInstall(outcome.value());
        diagnosis.problem != s2a::toolchain::Problem::None) {
        return report(diagnosis);
    }
    return kSuccess;
}

int Cli::ensureLibraries(const ArduinoCli& cli, const fs::path& ino) const {
    const auto source = readFile(ino);
    if (!source) {
        fileFailed(ino, s2a::ErrorCode::ReadFailed); // not an empty sketch needing no library
        return kFailure;
    }
    const auto missing = s2a::toolchain::missingLibraries(cli, s2a::toolchain::requiredLibraries(*source));
    if (!missing.ok()) {
        std::cerr << tr(s2a::errorMessageKey(missing.error().code)) << '\n';
        if (options_.verbose) {
            std::cerr << missing.error().detail << '\n';
        }
        return kFailure;
    }
    if (missing.value().empty()) {
        return kSuccess;
    }
    std::string names;
    for (const std::string& name : missing.value()) {
        names += (names.empty() ? "" : ", ") + name;
    }
    print("cli.installing_libraries", {{"libraries", names}});
    const auto outcome = cli.installLibraries(missing.value());
    if (!outcome.ok()) {
        std::cerr << tr(s2a::errorMessageKey(outcome.error().code)) << '\n';
        return kFailure;
    }
    if (const auto diagnosis = s2a::toolchain::diagnoseInstall(outcome.value());
        diagnosis.problem != s2a::toolchain::Problem::None) {
        return report(diagnosis);
    }
    return kSuccess;
}

int Cli::compile(const ArduinoCli& cli, const s2a::Board& board, const fs::path& sketch, const fs::path& build) const {
    std::error_code error;
    if (!fs::is_directory(sketch, error) || !fs::exists(sketch / (sketch.filename().u8string() + ".ino"), error)) {
        fail("cli.sketch_missing", {{"sketch", sketch.u8string()}});
        return kFailure;
    }
    if (const int status = ensurePlatform(cli, board); status != kSuccess) {
        return status;
    }
    if (const int status = ensureLibraries(cli, sketch / (sketch.filename().u8string() + ".ino")); status != kSuccess) {
        return status;
    }
    print("cli.compiling", {{"sketch", sketch.filename().u8string()}, {"board", board.name}});
    const auto outcome = cli.compile(sketch, board, build);
    if (!outcome.ok()) {
        std::cerr << tr(s2a::errorMessageKey(outcome.error().code)) << '\n';
        return kFailure;
    }
    if (const auto diagnosis = s2a::toolchain::diagnoseCompile(outcome.value());
        diagnosis.problem != s2a::toolchain::Problem::None) {
        return report(diagnosis);
    }
    s2a::TranslationParams params;
    for (const auto& section : outcome.value().memory) {
        const std::string percent = section.max > 0 ? std::to_string(section.size * 100 / section.max) : "?";
        params.emplace_back(section.section, std::to_string(section.size));
        params.emplace_back(section.section + "_max", std::to_string(section.max));
        params.emplace_back(section.section + "_percent", percent);
    }
    print(params.empty() ? "cli.compiled_no_size" : "cli.compiled", params);
    return kSuccess;
}

int Cli::boards() const {
    for (const auto& known : s2a::BoardDatabase::builtin().boards()) {
        std::cout << known.id << "\t" << known.name << "\t" << known.fqbn << '\n';
    }
    return kSuccess;
}

int Cli::bluetooth() const {
    print("cli.bluetooth_searching");
    const auto found = s2a::network::findBluetoothBoards(std::chrono::seconds(8));
    if (!found.ok()) {
        fail(s2a::errorMessageKey(found.error().code)); // Bluetooth off, bluez missing... (#210)
        if (options_.verbose) {
            std::cerr << found.error().detail << '\n';
        }
        return kFailure;
    }
    for (const auto& device : found.value()) {
        std::cout << s2a::network::kBluetoothPrefix << device.address << "\t" << device.name << '\n';
    }
    if (found.value().empty()) {
        print("cli.bluetooth_none");
    }
    return kSuccess;
}

int Cli::ports() const {
    const auto cli = arduinoCli();
    if (!cli) {
        return kFailure;
    }
    const auto ports = cli->detectPorts();
    if (!ports.ok()) {
        std::cerr << tr(s2a::errorMessageKey(ports.error().code)) << '\n';
        return kFailure;
    }
    bool any = false;
    for (const auto& port : ports.value()) {
        if (port.protocol != "serial") {
            continue;
        }
        any = true;
        const auto* known = s2a::BoardDatabase::builtin().find(port.boardId);
        std::cout << port.address << "\t" << (known != nullptr ? known->name : tr("cli.unknown_board_short")) << "\t"
                  << port.protocolLabel << '\n';
    }
    if (!any) {
        print("cli.no_ports");
    }
    return kSuccess;
}

std::optional<s2a::project::Project> Cli::loadProject(const fs::path& path) const {
    s2a::Result<s2a::project::Project> project = [&]() -> s2a::Result<s2a::project::Project> {
        if (hasJsonExtension(path)) {
            std::error_code error;
            const auto content = readFile(path);
            if (!content) {
                return s2a::Error{fs::exists(path, error) ? s2a::ErrorCode::ReadFailed : s2a::ErrorCode::FileNotFound,
                                  path.u8string()};
            }
            return s2a::project::fromJson(*content);
        }
        return s2a::project::load(path);
    }();
    if (!project.ok()) {
        fail("cli.project_invalid", {{"project", path.filename().u8string()},
                                     {"reason", tr(s2a::errorMessageKey(project.error().code))}});
        if (options_.verbose) {
            std::cerr << project.error().detail << '\n';
        }
        return std::nullopt;
    }
    return std::move(project).value();
}

std::optional<fs::path> Cli::sketchFor(const fs::path& path, const s2a::Board*& board) const {
    std::error_code error;
    if (fs::is_directory(path, error)) {
        return path;
    }
    const auto project = loadProject(path);
    if (!project) {
        return std::nullopt;
    }
    if (!options_.boardGiven) {
        board = findBoard(project->boardId);
        if (board == nullptr) {
            return std::nullopt;
        }
    }
    if (s2a::script::isScript(project->language)) {
        fail("text.script_upload"); // Python and JavaScript run with "live"
        return std::nullopt;
    }
    const bool blocks = project->language == s2a::project::ProgramLanguage::Blocks;
    if (blocks && !blocksAreValid(*project, board)) {
        return std::nullopt;
    }
    // "blink/project.json" is named after its folder, "blink.s2a" after the file.
    const fs::path named = hasJsonExtension(path) ? path.parent_path() : path;
    const std::string name = s2a::codegen::identifier(named.stem().u8string());
    fs::path folder = s2a::toolchain::userDataDirectory() / "sketches" / name;
    if (fs::create_directories(folder, error); error) {
        fileFailed(folder, s2a::ErrorCode::WriteFailed);
        return std::nullopt;
    }
    const fs::path ino = folder / (name + ".ino");
    if (!writeFile(ino, blocks ? s2a::codegen::generate(*project, s2a::BlockCatalog::builtin(), board).source
                               : project->code)) {
        fileFailed(ino, s2a::ErrorCode::WriteFailed);
        return std::nullopt;
    }
    // "My code" in C++ is a file of the sketch, included by the code of the blocks. A stale copy
    // left by a failed write or removal would be compiled instead: stop there.
    const fs::path userFile = folder / std::string(s2a::codegen::kUserCodeFile);
    if (blocks && project->userCode && project->userCode->language == s2a::project::ProgramLanguage::Cpp) {
        if (!writeFile(userFile, project->userCode->code + '\n')) {
            fileFailed(userFile, s2a::ErrorCode::WriteFailed);
            return std::nullopt;
        }
    } else if (!fs::remove(userFile, error) && error) {
        fileFailed(userFile, s2a::ErrorCode::WriteFailed);
        return std::nullopt;
    }
    return folder;
}

bool Cli::blocksAreValid(const s2a::project::Project& project, const s2a::Board* board) const {
    const auto issues = s2a::validation::validate(project, s2a::BlockCatalog::builtin(), board, options_.language);
    for (const auto& issue : issues) {
        std::cerr << (issue.severity == s2a::validation::Severity::Error ? "x " : "! ")
                  << s2a::validation::describe(issue, options_.language) << '\n';
    }
    return !s2a::validation::hasErrors(issues);
}

int Cli::generateCommand() const {
    if (options_.positional.size() != 1) {
        return usageError();
    }
    const auto project = loadProject(fs::absolute(fs::u8path(options_.positional[0])));
    if (!project) {
        return kFailure;
    }
    int status = kSuccess;
    const s2a::Board* selected = boardFor(*project, status);
    if (selected == nullptr) {
        return status; // "unknown board" printed, and no code for another board (#310)
    }
    if (project->language != s2a::project::ProgramLanguage::Blocks) {
        std::cout << project->code; // a program typed as text is its own code
        return kSuccess;
    }
    std::cout << s2a::codegen::generate(*project, s2a::BlockCatalog::builtin(), selected).source;
    return kSuccess;
}

namespace {

/// "cpp", "python", "javascript" (or a file extension: ino, py, js...): the language, or Blocks.
s2a::project::ProgramLanguage textLanguage(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name == "cpp" || name == "c++" || name == "ino" || name == "h" || name == "hpp" || name == "arduino") {
        return s2a::project::ProgramLanguage::Cpp;
    }
    if (name == "python" || name == "py") {
        return s2a::project::ProgramLanguage::Python;
    }
    if (name == "javascript" || name == "js") {
        return s2a::project::ProgramLanguage::JavaScript;
    }
    return s2a::project::ProgramLanguage::Blocks;
}

} // namespace

int Cli::convertCommand() const {
    using s2a::project::ProgramLanguage;
    if (options_.positional.size() != 1 || textLanguage(options_.to) == ProgramLanguage::Blocks) {
        return usageError();
    }
    const fs::path file = fs::u8path(options_.positional[0]);
    const ProgramLanguage from = textLanguage(file.extension().u8string().substr(file.has_extension() ? 1 : 0));
    if (from == ProgramLanguage::Blocks) {
        fail("cli.convert_source");
        return kUsage;
    }
    const auto source = readFile(file);
    if (!source) {
        fileFailed(file, s2a::ErrorCode::ReadFailed);
        return kFailure;
    }
    const auto converted = s2a::convert::convert(*source, from, textLanguage(options_.to));
    std::cout << converted.code;
    if (!converted.toCheck.empty()) {
        std::string lines;
        for (const int line : converted.toCheck) {
            lines += (lines.empty() ? "" : ", ") + std::to_string(line);
        }
        std::cerr << s2a::tr("cli.convert_check", options_.language, {{"lines", lines}}) << '\n';
    }
    return kSuccess;
}

int Cli::wiringCommand() const {
    if (options_.positional.size() != 1) {
        return usageError();
    }
    const auto project = loadProject(fs::absolute(fs::u8path(options_.positional[0])));
    if (!project) {
        return kFailure;
    }
    int status = kSuccess;
    const s2a::Board* selected = boardFor(*project, status);
    if (selected == nullptr) {
        return status;
    }
    const auto plan = s2a::wiring::plan(*project, s2a::BlockCatalog::builtin(), *selected, options_.language);
    for (const auto& warning : plan.warnings) {
        std::cout << "! " << warning.message << '\n';
    }
    int number = 0;
    for (const auto& component : plan.components) {
        std::cout << ++number << ". " << component.name << '\n';
        for (const auto& connection : component.connections) {
            std::cout << "   " << connection.componentPin << " -> " << connection.boardPin
                      << (connection.via.empty() ? "" : " (" + connection.via + ")") << '\n';
        }
        if (!component.note.empty()) {
            std::cout << "   " << component.note << '\n';
        }
    }
    if (plan.components.empty()) {
        print("cli.wiring_nothing");
    }
    if (!options_.svg.empty()) {
        const fs::path file = fs::u8path(options_.svg);
        if (!writeFile(file, s2a::wiring::svg(plan, *selected, project->name + " - " + selected->name))) {
            fileFailed(file, s2a::ErrorCode::WriteFailed);
            return kFailure;
        }
    }
    return kSuccess;
}

int Cli::setup() const {
    const auto cli = arduinoCli();
    if (!cli) {
        return kFailure;
    }
    std::vector<const s2a::Board*> boards;
    if (options_.boardGiven) {
        const auto* selected = board();
        if (selected == nullptr) {
            return kUsage;
        }
        boards.push_back(selected);
    } else {
        // The boards shipped with the application; the others are installed on request
        // (s2a-cli board install).
        for (const auto& package : s2a::toolchain::BoardPackages::builtin().packages()) {
            if (package.shipped && !package.boards.empty()) {
                const auto* first = findBoard(package.boards.front());
                if (first == nullptr) {
                    return kFailure; // board-packages.json names a board that does not exist
                }
                boards.push_back(first);
            }
        }
    }
    for (const auto* selected : boards) {
        if (const int status = ensurePlatform(*cli, *selected); status != kSuccess) {
            return status;
        }
    }
    print("cli.ready");
    return kSuccess;
}

int Cli::compileCommand() const {
    if (options_.positional.size() != 1) {
        return usageError();
    }
    const auto* selected = board();
    if (selected == nullptr) {
        return kUsage;
    }
    // The project first (validator, sketch written), then the tools: mistakes show even without arduino-cli.
    const auto folder = sketchFor(sketchPath(options_.positional[0]), selected);
    if (!folder) {
        return kFailure;
    }
    const auto cli = arduinoCli();
    if (!cli) {
        return kFailure;
    }
    const fs::path& sketch = *folder;
    const fs::path build = buildDirectory(sketch, *selected);
    return compile(*cli, *selected, sketch, build);
}

int Cli::uploadCommand() const {
    if (options_.positional.size() != 1 || options_.port.empty()) {
        return usageError();
    }
    const auto* selected = board();
    if (selected == nullptr) {
        return kUsage;
    }
    // The project first (validator, sketch written), then the tools: mistakes show even without arduino-cli.
    const auto folder = sketchFor(sketchPath(options_.positional[0]), selected);
    if (!folder) {
        return kFailure;
    }
    const auto cli = arduinoCli();
    if (!cli) {
        return kFailure;
    }
    const fs::path& sketch = *folder;
    const fs::path build = buildDirectory(sketch, *selected);
    if (const int status = compile(*cli, *selected, sketch, build); status != kSuccess) {
        return status;
    }
    print("cli.uploading", {{"port", options_.port}});
    const auto outcome = cli->upload(sketch, *selected, build, options_.port);
    if (!outcome.ok()) {
        std::cerr << tr(s2a::errorMessageKey(outcome.error().code)) << '\n';
        return kFailure;
    }
    if (const auto diagnosis = s2a::toolchain::diagnoseUpload(outcome.value(), options_.port);
        diagnosis.problem != s2a::toolchain::Problem::None) {
        return report(diagnosis);
    }
    print("cli.uploaded");
    return kSuccess;
}

int Cli::liveCommand() const {
    using namespace std::chrono;
    if (options_.positional.size() != 1 || options_.port.empty()) {
        return usageError();
    }
    const auto project = loadProject(fs::absolute(fs::u8path(options_.positional[0])));
    if (!project) {
        return kFailure;
    }
    int status = kSuccess;
    const s2a::Board* selected = boardFor(*project, status);
    if (selected == nullptr) {
        return status;
    }
    if (project->language == s2a::project::ProgramLanguage::Cpp) {
        fail("text.live_cpp");
        return kFailure;
    }
    const bool scripted = s2a::script::isScript(project->language);
    if (!scripted && !blocksAreValid(*project, selected)) {
        return kFailure;
    }

    print("cli.live_connecting", {{"port", options_.port}});
    const auto open = s2a::live::Session::opener(); // USB, Wi-Fi or Bluetooth
    auto port = open(options_.port);
    if (port.ok() && !s2a::network::isWireless(options_.port)) {
        s2a::live::LiveLink probe(*port.value());
        if (!probe.handshake().ok()) {
            port.value().reset(); // free the port for the upload
            const auto cli = arduinoCli();
            if (!cli) {
                return kFailure;
            }
            print("cli.live_flashing", {{"board", selected->name}});
            std::string details;
            if (const auto flashed = s2a::live::uploadFirmware(*cli, *selected, options_.port,
                                                               s2a::toolchain::userDataDirectory(), details, options_.language);
                !flashed.ok()) {
                std::cerr << tr(s2a::errorMessageKey(flashed.error().code)) << '\n';
                if (options_.verbose) {
                    std::cerr << flashed.error().detail << '\n' << details << '\n';
                }
                return kFailure;
            }
            port = open(options_.port);
        }
    }
    if (!port.ok()) {
        std::cerr << tr(s2a::errorMessageKey(port.error().code)) << '\n';
        if (options_.verbose) {
            std::cerr << port.error().detail << '\n';
        }
        return kFailure;
    }
    s2a::live::LiveLink link(*port.value());
    if (const auto ready = link.handshake(); !ready.ok()) {
        std::cerr << tr(s2a::errorMessageKey(ready.error().code)) << '\n';
        return kFailure;
    }

    const OutputsOff outputsOff(link); // every return below, and an exception, turns the outputs off
    catchStopSignals();
    print("cli.live_running");
    if (scripted) {
        return runScript(*project, *selected, link);
    }
    s2a::live::Interpreter interpreter(*project, s2a::BlockCatalog::builtin(), *selected, link);
    const auto start = steady_clock::now();
    std::map<std::string, double> shown;
    while (!stopRequested && !interpreter.finished()) {
        const auto now = duration_cast<milliseconds>(steady_clock::now() - start);
        if (options_.seconds > 0 && static_cast<double>(now.count()) > options_.seconds * 1000) {
            break;
        }
        interpreter.step(now);
        if (const auto error = link.takeError()) {
            std::cerr << tr(s2a::errorMessageKey(error->code)) << '\n';
            return kFailure;
        }
        for (const std::string& line : interpreter.takeOutput()) {
            std::cout << "> " << line << '\n'; // "write to the serial monitor"
        }
        for (const auto& variable : project->variables) {
            const double value = interpreter.variables().at(variable.id);
            if (const auto it = shown.find(variable.id); it == shown.end() || it->second != value) {
                std::cout << variable.name << " = " << value << '\n';
                shown[variable.id] = value;
            }
        }
        std::this_thread::sleep_for(milliseconds(10));
    }
    return stopLive(link, interpreter.finished() ? "cli.live_finished" : "cli.live_stopped");
}

int Cli::runScript(const s2a::project::Project& project, const s2a::Board& selected, s2a::live::LiveLink& link) const {
    using namespace std::chrono;
    s2a::script::Host host;
    host.pins = &link;
    host.board = &selected;
    host.stop = &stopRequested; // Ctrl+C stops even a loop without delay()
    host.print = [](const std::string& line) { std::cout << "> " << line << '\n'; };
    const auto start = steady_clock::now();
    host.sleep = [&](milliseconds wait) {
        const auto end = steady_clock::now() + wait;
        do {
            if (options_.seconds > 0 && steady_clock::now() - start > duration<double>(options_.seconds)) {
                stopRequested = true;
            }
            if (stopRequested) {
                return false;
            }
            std::this_thread::sleep_for(std::min(milliseconds(10), wait));
        } while (steady_clock::now() < end);
        return true;
    };
    const auto error = s2a::script::run(project.language, project.code, host, options_.language);
    if (error) {
        link.reset(); // before the message; liveCommand's guard resets again on the way out
        std::cerr << s2a::script::describe(*error, options_.language) << '\n';
        if (options_.verbose) {
            std::cerr << error->details << '\n';
        }
        return kFailure;
    }
    return stopLive(link, stopRequested ? "cli.live_stopped" : "cli.live_finished");
}

int Cli::libCommand() const {
    const auto& args = options_.positional;
    const std::string action = args.empty() ? std::string{} : args[0];
    const bool valid = action == "list" ? args.size() == 1
                       : action == "search" ? args.size() >= 2
                       : action == "install" || action == "remove" ? args.size() == 2
                                                                    : false;
    if (!valid) {
        return usageError();
    }
    const auto cli = arduinoCli();
    if (!cli) {
        return kFailure;
    }
    const auto error = [&](const s2a::Error& failed) {
        std::cerr << tr(s2a::errorMessageKey(failed.code)) << '\n';
        if (options_.verbose) {
            std::cerr << failed.detail << '\n';
        }
        return kFailure;
    };
    const auto outcome = [&](const s2a::Result<s2a::toolchain::CommandOutcome>& result) {
        if (!result.ok()) {
            return error(result.error());
        }
        if (const auto diagnosis = s2a::toolchain::diagnoseInstall(result.value());
            diagnosis.problem != s2a::toolchain::Problem::None) {
            return report(diagnosis);
        }
        if (!result.value().success) {
            std::cerr << result.value().error << '\n';
            return kFailure;
        }
        print("cli.done");
        return kSuccess;
    };
    if (action == "list") {
        const auto libraries = cli->listLibraries();
        if (!libraries.ok()) {
            return error(libraries.error());
        }
        for (const auto& library : libraries.value()) {
            std::cout << library.name << ' ' << library.version << (library.builtIn ? " *" : "") << '\n';
        }
        return kSuccess;
    }
    if (action == "search") {
        std::string query;
        for (std::size_t index = 1; index < args.size(); ++index) {
            query += args[index] + " ";
        }
        if (const auto index = cli->updateLibraryIndex(); !index.ok()) {
            return error(index.error());
        }
        const auto found = cli->searchLibraries(query, 30);
        if (!found.ok()) {
            return error(found.error());
        }
        for (const auto& library : found.value()) {
            std::cout << library.name << ' ' << library.latestVersion << "  " << library.sentence << '\n';
        }
        return kSuccess;
    }
    if (action == "install") {
        const std::string& argument = args[1];
        const auto at = argument.rfind('@');
        if (const auto index = cli->updateLibraryIndex(); !index.ok()) {
            return error(index.error());
        }
        return at == std::string::npos ? outcome(cli->installLibrary(argument, ""))
                                       : outcome(cli->installLibrary(argument.substr(0, at), argument.substr(at + 1)));
    }
    return outcome(cli->uninstallLibrary(args[1]));
}

int Cli::boardCommand() const {
    using s2a::toolchain::BoardPackage;
    using s2a::toolchain::BoardPackages;
    using s2a::toolchain::formatSize;
    const auto& args = options_.positional;
    const std::string action = args.empty() ? std::string{} : args[0];
    const bool valid = action == "list" ? args.size() == 1
                       : action == "install" ? args.size() >= 2
                       : action == "remove" ? args.size() == 2
                                            : false;
    if (!valid) {
        return usageError();
    }
    const BoardPackages& packages = BoardPackages::builtin();
    std::vector<const BoardPackage*> selected;
    for (std::size_t index = 1; index < args.size(); ++index) {
        const BoardPackage* package = packages.find(args[index]);
        if (package == nullptr) {
            std::string ids;
            for (const auto& known : packages.packages()) {
                ids += (ids.empty() ? "" : ", ") + known.id;
            }
            fail("cli.unknown_package", {{"package", args[index]}, {"packages", ids}});
            return kUsage;
        }
        selected.push_back(package);
    }
    const auto cli = arduinoCli();
    if (!cli) {
        return kFailure;
    }
    const auto error = [&](const s2a::Error& failed) {
        std::cerr << tr(s2a::errorMessageKey(failed.code)) << '\n';
        if (options_.verbose) {
            std::cerr << failed.detail << '\n';
        }
        return kFailure;
    };
    const auto outcome = [&](const s2a::Result<s2a::toolchain::CommandOutcome>& result) {
        if (!result.ok()) {
            return error(result.error());
        }
        if (const auto diagnosis = s2a::toolchain::diagnoseInstall(result.value());
            diagnosis.problem != s2a::toolchain::Problem::None) {
            return report(diagnosis);
        }
        if (!result.value().success) {
            std::cerr << result.value().error << '\n';
            return kFailure;
        }
        return kSuccess;
    };
    const auto states = s2a::toolchain::packageStates(*cli, packages);
    if (!states.ok()) {
        return error(states.error());
    }
    const auto stateOf = [&](const BoardPackage& package) {
        return *std::find_if(states.value().begin(), states.value().end(),
                             [&](const auto& state) { return state.package == &package; });
    };
    const s2a::Language language = options_.language;
    if (action == "list") {
        for (const auto& state : states.value()) {
            const BoardPackage& package = *state.package;
            std::string boards;
            for (const auto& id : package.boards) {
                const auto* known = s2a::BoardDatabase::builtin().find(id);
                boards += (boards.empty() ? "" : ", ") + (known != nullptr ? known->name : id);
            }
            std::string status;
            if (!state.installedVersion.empty()) {
                status = tr("cli.package_installed",
                            {{"version", state.installedVersion}, {"size", formatSize(state.diskBytes, language)}});
                if (state.downloadBytes > 0) {
                    status += " " + tr("cli.package_update", {{"version", package.version},
                                                               {"size", formatSize(state.downloadBytes, language)}});
                }
            } else if (package.shipped) {
                status = tr("cli.package_shipped");
            } else {
                status = tr("cli.package_available", {{"download", formatSize(state.downloadBytes, language)},
                                                      {"disk", formatSize(state.diskBytes, language)}});
            }
            std::cout << package.id << "\t" << package.name(language) << " (" << boards << ")\t" << status << '\n';
        }
        return kSuccess;
    }
    if (action == "install") {
        for (const BoardPackage* package : selected) {
            const auto state = stateOf(*package);
            if (!state.installedVersion.empty() && state.downloadBytes == 0) {
                print("cli.package_already", {{"package", package->name(language)}});
                continue;
            }
            if (state.downloadBytes > 0) {
                print("cli.installing_package",
                      {{"package", package->name(language)}, {"size", formatSize(state.downloadBytes, language)}});
            } else {
                print("cli.installing_package_downloaded", {{"package", package->name(language)}});
            }
            if (const int status = outcome(s2a::toolchain::installBoardPackage(*cli, *package)); status != kSuccess) {
                return status;
            }
        }
        print("cli.done");
        return kSuccess;
    }
    const BoardPackage& package = *selected.front();
    if (package.shipped) {
        fail("cli.package_kept", {{"package", package.name(language)}});
        return kFailure;
    }
    const auto state = stateOf(package);
    if (state.installedVersion.empty()) {
        print("cli.package_absent", {{"package", package.name(language)}});
        return kSuccess;
    }
    print("cli.removing_package", {{"package", package.name(language)}, {"size", formatSize(state.diskBytes, language)}});
    if (const int status = outcome(s2a::toolchain::removeBoardPackage(*cli, package)); status != kSuccess) {
        return status;
    }
    print("cli.done");
    return kSuccess;
}

int Cli::version() const {
    std::cout << s2a::version::kAppName << ' ' << s2a::version::kString << '\n';
    const fs::path executable = s2a::toolchain::locateArduinoCli();
    if (executable.empty()) {
        fail("cli.arduino_cli_missing");
        return kFailure;
    }
    const ArduinoCli cli(executable, s2a::toolchain::Directories::defaults());
    const auto version = cli.version();
    std::cout << "arduino-cli " << (version.ok() ? version.value() : "?") << " (" << executable.u8string() << ")\n";
    return version.ok() ? kSuccess : kFailure;
}

int Cli::run() {
    if (options_.command == "boards") {
        return boards();
    }
    if (options_.command == "ports") {
        return ports();
    }
    if (options_.command == "bluetooth") {
        return bluetooth();
    }
    if (options_.command == "setup") {
        return setup();
    }
    if (options_.command == "generate") {
        return generateCommand();
    }
    if (options_.command == "convert") {
        return convertCommand();
    }
    if (options_.command == "wiring") {
        return wiringCommand();
    }
    if (options_.command == "compile") {
        return compileCommand();
    }
    if (options_.command == "live") {
        return liveCommand();
    }
    if (options_.command == "upload") {
        return uploadCommand();
    }
    if (options_.command == "lib") {
        return libCommand();
    }
    if (options_.command == "board") {
        return boardCommand();
    }
    if (options_.command == "version" || options_.command == "--version") {
        return version();
    }
    if (options_.command.empty() || options_.command == "help" || options_.command == "--help" ||
        options_.command == "-h") {
        print("cli.usage");
        return kSuccess;
    }
    return usageError();
}

/// Options followed by a value ("--board uno" or "--board=uno").
bool takesValue(const std::string& name) {
    return name == "--board" || name == "-b" || name == "--port" || name == "-p" || name == "--lang" ||
           name == "--to" || name == "--svg" || name == "--seconds";
}

/// "--help" and "--version" in place of the command ("s2a-cli --help").
bool isCommandOption(const std::string& arg) {
    return arg == "--help" || arg == "-h" || arg == "--version";
}

/// Stores the value of an option of takesValue(); false when it is wrong (not a number of seconds).
bool setOption(Options& options, const std::string& name, const std::string& value) {
    if (name == "--board" || name == "-b") {
        options.boardId = value;
        options.boardGiven = true;
    } else if (name == "--port" || name == "-p") {
        options.port = value;
    } else if (name == "--lang") {
        options.language = s2a::languageFromLocale(value);
    } else if (name == "--to") {
        options.to = value;
    } else if (name == "--svg") {
        options.svg = value;
    } else { // --seconds
        char* end = nullptr;
        options.seconds = std::strtod(value.c_str(), &end);
        if (end == value.c_str() || *end != '\0' || !std::isfinite(options.seconds) || options.seconds < 0) {
            return false;
        }
    }
    return true;
}

/// A missing, empty or wrong option value is kept in badOption, an unknown option ("--bord",
/// "--verbos") in unknownOption, to be refused: never taken as the command or a file name.
/// "--" ends the options.
Options parse(const std::vector<std::string>& args) {
    Options options;
    bool optionsEnded = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        const bool looksLikeOption = !optionsEnded && arg.size() > 1 && arg[0] == '-';
        const auto equals = arg.rfind("--", 0) == 0 ? arg.find('=') : std::string::npos;
        const std::string name = looksLikeOption ? arg.substr(0, equals) : arg;
        if (looksLikeOption && takesValue(name)) {
            const bool hasValue = equals != std::string::npos || i + 1 < args.size();
            const std::string value = !hasValue ? std::string{}
                                      : equals != std::string::npos ? arg.substr(equals + 1)
                                                                    : args[++i];
            if ((value.empty() || !setOption(options, name, value)) && options.badOption.empty()) {
                options.badOption = name;
            }
        } else if (looksLikeOption && arg == "--") {
            optionsEnded = true;
        } else if (looksLikeOption && (arg == "--verbose" || arg == "-v")) {
            options.verbose = true;
        } else if (looksLikeOption && !(options.command.empty() && isCommandOption(arg))) {
            if (options.unknownOption.empty()) {
                options.unknownOption = arg;
            }
        } else if (options.command.empty()) {
            options.command = arg;
        } else {
            options.positional.push_back(arg);
        }
    }
    return options;
}


/// Arguments in UTF-8. On Windows argv uses the ANSI code page, so read the UTF-16 command
/// line instead (paths with accents would not be found otherwise).
std::vector<std::string> utf8Arguments(int argc, char* argv[]) {
#ifdef _WIN32
    (void)argc;
    (void)argv;
    std::vector<std::string> result;
    int count = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (wide == nullptr) {
        return result;
    }
    for (int i = 1; i < count; ++i) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        std::string arg(size > 1 ? static_cast<std::size_t>(size - 1) : 0U, '\0');
        if (size > 1) {
            WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, arg.data(), size, nullptr, nullptr);
        }
        result.push_back(std::move(arg));
    }
    LocalFree(static_cast<HLOCAL>(wide));
    return result;
#else
    return {argv + 1, argv + argc};
#endif
}

} // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8); // accents in French messages
#endif
    const std::vector<std::string> args = utf8Arguments(argc, argv);
    Options options = parse(args);
    // "--bord" or "--verbos" is a typo: refused, not taken as a command or a file name (#310).
    if (!options.badOption.empty() || !options.unknownOption.empty()) {
        std::cerr << (options.badOption.empty()
                          ? s2a::tr("cli.unknown_option", options.language, {{"option", options.unknownOption}})
                          : s2a::tr("cli.bad_option_value", options.language, {{"option", options.badOption}}))
                  << '\n'
                  << s2a::tr("cli.usage", options.language) << '\n';
        return kUsage;
    }
    // Caught here so that the stack unwinds: Live mode's guard turns the outputs off on the way.
    try {
        const int status = Cli(std::move(options)).run();
        std::cout.flush();
        return status == kSuccess && !std::cout ? kFailure : status; // output lost (full disk, closed pipe)
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; // unexpected: a crash would tell less
        return kFailure;
    } catch (...) {
        return kFailure;
    }
}
