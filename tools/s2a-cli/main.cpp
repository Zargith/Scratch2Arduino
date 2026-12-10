// s2a-cli - Scratch2Arduino toolchain from the command line.
//
//   s2a-cli boards                                 supported boards
//   s2a-cli ports                                  plugged-in boards
//   s2a-cli bluetooth                              Bluetooth boards around (ESP32), as bt:<address> ports
//   s2a-cli setup [--board <id>]                   install the tools for a board (by default: the shipped boards)
//   s2a-cli generate <project>                     print the Arduino code of a project
//   s2a-cli wiring <project> [--svg <file>]        components to wire, their pins and the warnings (and the diagram)
//   s2a-cli compile <sketch|project> [--board <id>] compile a sketch folder or a project
//   s2a-cli upload <sketch|project> --port <port> [--board <id>]
//   s2a-cli live <project> --port <port> [--seconds <n>]  run the blocks live (Ctrl+C stops)
// A project is a .s2a file or a project.json; its board is used unless --board is given.
//   options: --lang fr|en, --verbose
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
};

std::atomic<bool> stopRequested{false};

extern "C" void onInterrupt(int /*signal*/) {
    stopRequested = true;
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

    [[nodiscard]] const s2a::Board* board() const;
    [[nodiscard]] std::optional<ArduinoCli> arduinoCli() const;
    int ensurePlatform(const ArduinoCli& cli, const s2a::Board& board) const;
    int ensureLibraries(const ArduinoCli& cli, const fs::path& ino) const;
    int compile(const ArduinoCli& cli, const s2a::Board& board, const fs::path& sketch, const fs::path& build) const;

    [[nodiscard]] std::optional<s2a::project::Project> loadProject(const fs::path& path) const;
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

const s2a::Board* Cli::board() const {
    const auto& database = s2a::BoardDatabase::builtin();
    if (const auto* found = database.find(options_.boardId)) {
        return found;
    }
    std::string ids;
    for (const auto& known : database.boards()) {
        ids += (ids.empty() ? "" : ", ") + known.id;
    }
    fail("cli.unknown_board", {{"board", options_.boardId}, {"boards", ids}});
    return nullptr;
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
    std::ifstream file(ino, std::ios::binary);
    const std::string source((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const auto missing = s2a::toolchain::missingLibraries(cli, s2a::toolchain::requiredLibraries(source));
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
        print(s2a::errorMessageKey(found.error().code)); // Bluetooth off, bluez missing... (#210)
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
        if (path.extension() == ".json") {
            std::ifstream file(path, std::ios::binary);
            if (!file) {
                return s2a::Error{s2a::ErrorCode::FileNotFound, path.u8string()};
            }
            std::ostringstream content;
            content << file.rdbuf();
            return s2a::project::fromJson(content.str());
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
        board = s2a::BoardDatabase::builtin().find(project->boardId);
        if (board == nullptr) {
            fail("cli.unknown_board_short");
            return std::nullopt;
        }
    }
    if (s2a::script::isScript(project->language)) {
        fail("text.script_upload"); // Python and JavaScript run with "live"
        return std::nullopt;
    }
    // "blink/project.json" is named after its folder, "blink.s2a" after the file.
    const fs::path named = path.extension() == ".json" ? path.parent_path() : path;
    const std::string name = s2a::codegen::identifier(named.stem().u8string());
    fs::path folder = s2a::toolchain::userDataDirectory() / "sketches" / name;
    fs::create_directories(folder, error);
    std::ofstream file(folder / (name + ".ino"), std::ios::binary | std::ios::trunc);
    file << (project->language == s2a::project::ProgramLanguage::Cpp
                 ? project->code
                 : s2a::codegen::generate(*project, s2a::BlockCatalog::builtin(), board).source);
    if (!file) {
        fail("cli.sketch_missing", {{"sketch", folder.u8string()}});
        return std::nullopt;
    }
    // "My code" in C++ is a file of the sketch, included by the code of the blocks.
    const fs::path userFile = folder / std::string(s2a::codegen::kUserCodeFile);
    if (project->language == s2a::project::ProgramLanguage::Blocks && project->userCode &&
        project->userCode->language == s2a::project::ProgramLanguage::Cpp) {
        std::ofstream user(userFile, std::ios::binary | std::ios::trunc);
        user << project->userCode->code << '\n';
    } else {
        fs::remove(userFile, error);
    }
    return folder;
}

int Cli::generateCommand() const {
    if (options_.positional.size() != 1) {
        print("cli.usage");
        return kUsage;
    }
    const auto project = loadProject(fs::absolute(fs::u8path(options_.positional[0])));
    if (!project) {
        return kFailure;
    }
    const s2a::Board* selected = options_.boardGiven ? board() : s2a::BoardDatabase::builtin().find(project->boardId);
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
        print("cli.usage");
        return kUsage;
    }
    const fs::path file = fs::u8path(options_.positional[0]);
    const ProgramLanguage from = textLanguage(file.extension().u8string().substr(file.has_extension() ? 1 : 0));
    std::ifstream input(file, std::ios::binary);
    if (from == ProgramLanguage::Blocks || !input) {
        print("cli.convert_source");
        return kUsage;
    }
    const std::string source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const auto converted = s2a::convert::convert(source, from, textLanguage(options_.to));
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
        print("cli.usage");
        return kUsage;
    }
    const auto project = loadProject(fs::absolute(fs::u8path(options_.positional[0])));
    if (!project) {
        return kFailure;
    }
    const s2a::Board* selected = options_.boardGiven ? board() : s2a::BoardDatabase::builtin().find(project->boardId);
    if (selected == nullptr) {
        return kUsage;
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
        std::ofstream file(fs::u8path(options_.svg), std::ios::binary);
        file << s2a::wiring::svg(plan, *selected, project->name + " - " + selected->name);
        if (!file) {
            std::cerr << tr(s2a::errorMessageKey(s2a::ErrorCode::WriteFailed)) << '\n';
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
                boards.push_back(s2a::BoardDatabase::builtin().find(package.boards.front()));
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
        print("cli.usage");
        return kUsage;
    }
    const auto* selected = board();
    const auto cli = arduinoCli();
    if (selected == nullptr || !cli) {
        return kFailure;
    }
    const auto folder = sketchFor(sketchPath(options_.positional[0]), selected);
    if (!folder) {
        return kFailure;
    }
    const fs::path& sketch = *folder;
    const fs::path build = buildDirectory(sketch, *selected);
    return compile(*cli, *selected, sketch, build);
}

int Cli::uploadCommand() const {
    if (options_.positional.size() != 1 || options_.port.empty()) {
        print("cli.usage");
        return kUsage;
    }
    const auto* selected = board();
    const auto cli = arduinoCli();
    if (selected == nullptr || !cli) {
        return kFailure;
    }
    const auto folder = sketchFor(sketchPath(options_.positional[0]), selected);
    if (!folder) {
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
        print("cli.usage");
        return kUsage;
    }
    const auto project = loadProject(fs::absolute(fs::u8path(options_.positional[0])));
    if (!project) {
        return kFailure;
    }
    const s2a::Board* selected = options_.boardGiven ? board() : s2a::BoardDatabase::builtin().find(project->boardId);
    if (selected == nullptr) {
        fail("cli.unknown_board_short");
        return kFailure;
    }
    if (project->language == s2a::project::ProgramLanguage::Cpp) {
        fail("text.live_cpp");
        return kFailure;
    }
    const bool scripted = s2a::script::isScript(project->language);
    const auto issues = scripted ? std::vector<s2a::validation::Issue>{}
                                 : s2a::validation::validate(*project, s2a::BlockCatalog::builtin(), selected,
                                                             options_.language);
    for (const auto& issue : issues) {
        std::cerr << (issue.severity == s2a::validation::Severity::Error ? "x " : "! ")
                  << s2a::validation::describe(issue, options_.language) << '\n';
    }
    if (s2a::validation::hasErrors(issues)) {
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
                                                               s2a::toolchain::userDataDirectory(), details);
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

    print("cli.live_running");
    std::signal(SIGINT, onInterrupt);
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
    link.reset();
    print(interpreter.finished() ? "cli.live_finished" : "cli.live_stopped");
    return kSuccess;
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
    link.reset();
    if (error) {
        std::cerr << s2a::script::describe(*error, options_.language) << '\n';
        if (options_.verbose) {
            std::cerr << error->details << '\n';
        }
        return kFailure;
    }
    print(stopRequested ? "cli.live_stopped" : "cli.live_finished");
    return kSuccess;
}

int Cli::libCommand() const {
    const auto& args = options_.positional;
    const std::string action = args.empty() ? std::string{} : args[0];
    const bool valid = action == "list" ? args.size() == 1
                       : action == "search" ? args.size() >= 2
                       : action == "install" || action == "remove" ? args.size() == 2
                                                                    : false;
    if (!valid) {
        print("cli.usage");
        return kUsage;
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
        print("cli.usage");
        return kUsage;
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
    print("cli.usage");
    return options_.command.empty() || options_.command == "help" || options_.command == "--help" ? kSuccess : kUsage;
}

std::optional<Options> parse(const std::vector<std::string>& args) {
    Options options;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        const auto value = [&]() -> std::optional<std::string> {
            return i + 1 < args.size() ? std::optional(args[++i]) : std::nullopt;
        };
        if (arg == "--board" || arg == "-b") {
            const auto board = value();
            if (!board) {
                return std::nullopt;
            }
            options.boardId = *board;
            options.boardGiven = true;
        } else if (arg == "--port" || arg == "-p") {
            const auto port = value();
            if (!port) {
                return std::nullopt;
            }
            options.port = *port;
        } else if (arg == "--lang") {
            const auto language = value();
            if (!language) {
                return std::nullopt;
            }
            options.language = s2a::languageFromLocale(*language);
        } else if (arg == "--to") {
            const auto target = value();
            if (!target) {
                return std::nullopt;
            }
            options.to = *target;
        } else if (arg == "--svg") {
            const auto file = value();
            if (!file) {
                return std::nullopt;
            }
            options.svg = *file;
        } else if (arg == "--seconds") {
            const auto seconds = value();
            if (!seconds) {
                return std::nullopt;
            }
            char* end = nullptr;
            options.seconds = std::strtod(seconds->c_str(), &end);
            if (end == seconds->c_str() || *end != '\0' || !std::isfinite(options.seconds) || options.seconds < 0) {
                return std::nullopt; // not a number of seconds
            }
        } else if (arg == "--verbose" || arg == "-v") {
            options.verbose = true;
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
    auto options = parse(args);
    if (!options) {
        std::cerr << s2a::tr("cli.usage", s2a::detectSystemLanguage()) << '\n';
        return kUsage;
    }
    try {
        return Cli(std::move(*options)).run();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; // unexpected: a crash would tell less
        return kFailure;
    }
}
