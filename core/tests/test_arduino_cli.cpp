#include "test_directories.hpp"
#include "emboite/arduino_cli.hpp"

#include <functional>
#include <thread>
#include <chrono>
#include <gtest/gtest.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

namespace fs = std::filesystem;
using emboite::process::Command;
using emboite::process::Output;
using emboite::toolchain::ArduinoCli;
using emboite::toolchain::Directories;

/// Records the commands it receives and replies with canned outputs, in order.
struct FakeRunner {
    std::vector<Command> commands;
    std::vector<Output> replies;

    emboite::process::Runner runner() {
        return [this](const Command& command) -> emboite::Result<Output> {
            commands.push_back(command);
            if (replies.empty()) {
                return emboite::Error{emboite::ErrorCode::ProcessFailed, "no reply"};
            }
            Output reply = replies.front();
            replies.erase(replies.begin());
            return reply;
        };
    }
};

Output reply(std::string out, int exitCode = 0) {
    Output output;
    output.out = std::move(out);
    output.exitCode = exitCode;
    return output;
}

const Directories kDirectories = testDirectories();

const emboite::Board& uno() {
    return *emboite::BoardDatabase::builtin().find("uno");
}

// Outputs captured from arduino-cli 1.5.1.
constexpr std::string_view kBoardList = R"j({
  "detected_ports": [
    {"matching_boards": [{"name": "Arduino Uno", "fqbn": "arduino:avr:uno"}],
     "port": {"address": "/dev/ttyACM0", "label": "/dev/ttyACM0", "protocol": "serial",
              "protocol_label": "Serial Port (USB)", "properties": {"pid": "0x0043", "vid": "0x2341"}}},
    {"port": {"address": "/dev/ttyUSB0", "label": "/dev/ttyUSB0", "protocol": "serial",
              "protocol_label": "Serial Port (USB)", "properties": {"pid": "0x7523", "vid": "0x1A86"}}},
    {"port": {"address": "/dev/ttyS0", "label": "/dev/ttyS0", "protocol": "serial", "protocol_label": "Serial Port"}}
  ]
})j";

constexpr std::string_view kCompileSuccess = R"j({
  "compiler_out": "Sketch uses 924 bytes (2%) of program storage space. Maximum is 32256 bytes.\n",
  "compiler_err": "",
  "builder_result": {"build_path": "/tmp/b",
    "executable_sections_size": [{"name": "text", "size": 924, "max_size": 32256},
                                 {"name": "data", "size": 9, "max_size": 2048}]},
  "upload_result": {}, "success": true
})j";

constexpr std::string_view kCompileFailure = R"j({
  "compiler_out": "",
  "compiler_err": "/s/bad/bad.ino:1:10: fatal error: Servo.h: No such file or directory\n",
  "builder_result": {}, "upload_result": {}, "success": false,
  "error": "Error during build: exit status 1"
})j";

constexpr std::string_view kUploadFailure = R"j({
  "error": "Failed uploading: uploading error: exit status 1",
  "output": {"stdout": "", "stderr": "OS error: cannot open port /dev/ttyNOPE: No such file or directory\n"}
})j";

TEST(ArduinoCli, PassesPrivateDirectoriesAndJsonFlags) {
    FakeRunner fake;
    fake.replies.push_back(reply(R"j({"Application": "arduino-cli", "VersionString": "1.5.1"})j"));
    const ArduinoCli cli("/opt/arduino-cli", kDirectories, fake.runner());
    const auto version = cli.version();
    ASSERT_TRUE(version.ok()) << version.error().detail;
    EXPECT_EQ(version.value(), "1.5.1");

    ASSERT_EQ(fake.commands.size(), 1U);
    const Command& command = fake.commands[0];
    EXPECT_EQ(command.program, fs::path("/opt/arduino-cli"));
    EXPECT_EQ(command.args, (std::vector<std::string>{"version", "--json", "--no-color", "--config-file",
                                                      (kDirectories.data / "arduino-cli.yaml").u8string()}));
    EXPECT_EQ(command.env.at("ARDUINO_DIRECTORIES_DATA"), kDirectories.data.u8string());
    EXPECT_EQ(command.env.at("ARDUINO_DIRECTORIES_USER"), kDirectories.user.u8string());
    EXPECT_EQ(command.env.at("ARDUINO_UPDATER_ENABLE_NOTIFICATION"), "false");
    EXPECT_GT(command.timeout.count(), 0);
    EXPECT_FALSE(command.mustFinish); // closing the app may stop it (audit #167)
}

TEST(ArduinoCli, ReportsWhenArduinoCliCannotRun) {
    FakeRunner fake; // no reply: the runner fails
    const ArduinoCli cli("/missing", kDirectories, fake.runner());
    EXPECT_EQ(cli.version().error().code, emboite::ErrorCode::ProcessFailed);
}

TEST(ArduinoCli, ChecksInstalledPlatforms) {
    FakeRunner fake;
    const std::string installed =
        R"j({"platforms": [{"id": "arduino:avr", "installed_version": "1.8.8", "latest_version": "1.8.8"}]})j";
    fake.replies = {reply(installed), reply(installed), reply(R"j({"platforms": []})j")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    EXPECT_TRUE(cli.isPlatformInstalled("arduino:avr").value());
    EXPECT_FALSE(cli.isPlatformInstalled("esp32:esp32").value());
    EXPECT_FALSE(cli.isPlatformInstalled("arduino:avr").value());
}

TEST(ArduinoCli, InstallsPlatformsAfterUpdatingTheIndex) {
    FakeRunner fake;
    fake.replies = {reply("{}"), reply("{}")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto outcome = cli.installPlatform("arduino:avr");
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().success);
    ASSERT_EQ(fake.commands.size(), 2U);
    EXPECT_EQ(fake.commands[0].args.at(1), "update-index");
    EXPECT_EQ(fake.commands[1].args.at(2), "arduino:avr");
    // A half-installed package would be broken: closing the app lets the install finish (audit
    // #167). The index update can be stopped (it is done again next time), within minutes (#302).
    EXPECT_FALSE(fake.commands[0].mustFinish);
    EXPECT_LE(fake.commands[0].timeout, std::chrono::minutes(5));
    EXPECT_TRUE(fake.commands[1].mustFinish);
}

TEST(ArduinoCli, StopsInstallingWhenTheIndexCannotBeDownloaded) {
    FakeRunner fake;
    fake.replies = {reply(R"j({"error": "dial tcp: lookup downloads.arduino.cc: no such host"})j", 1)};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto outcome = cli.installPlatform("arduino:avr");
    ASSERT_TRUE(outcome.ok());
    EXPECT_FALSE(outcome.value().success);
    EXPECT_NE(outcome.value().error.find("no such host"), std::string::npos);
    EXPECT_EQ(fake.commands.size(), 1U);
}

/// A folder laid out like an installation shipping the AVR core: <root>/bin/arduino-cli and
/// <root>/bin/arduino-seed, plus empty private folders in <root>/user.
struct SeededInstall {
    fs::path root;
    Directories directories;

    explicit SeededInstall(const std::string& name) : root(fs::temp_directory_path() / name) {
        fs::remove_all(root);
        const fs::path seed = root / "bin" / "arduino-seed";
        fs::create_directories(seed / "data");
        fs::create_directories(seed / "downloads" / "packages");
        write(seed / "data" / "package_index.json", "{}");
        write(seed / "downloads" / "packages" / "avr-1.8.6.tar.bz2", "archive");
        write(seed / "platforms.txt", "arduino:avr@1.8.6\r\n");
        directories = {root / "user" / "data", root / "user" / "downloads", root / "user" / "sketches"};
    }
    ~SeededInstall() {
        std::error_code error;
        fs::remove_all(root, error);
    }
    SeededInstall(const SeededInstall&) = delete;
    SeededInstall& operator=(const SeededInstall&) = delete;

    [[nodiscard]] fs::path cli() const { return root / "bin" / "arduino-cli"; }

    static void write(const fs::path& path, const std::string& text) {
        std::ofstream(path, std::ios::binary) << text;
    }
    static std::string read(const fs::path& path) {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }
};

TEST(ArduinoCli, InstallsTheShippedPlatformWithoutDownloadingTheIndex) {
    const SeededInstall install("emb-seed-install-test");
    FakeRunner fake;
    fake.replies = {reply("{}")};
    const ArduinoCli cli(install.cli(), install.directories, fake.runner());
    EXPECT_EQ(cli.seededVersion("arduino:avr"), "1.8.6");
    EXPECT_EQ(cli.seededVersion("esp32:esp32"), "");
    const auto outcome = cli.installPlatform("arduino:avr");
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().success);
    ASSERT_EQ(fake.commands.size(), 1U);
    EXPECT_EQ(fake.commands[0].args.at(1), "install");
    EXPECT_EQ(fake.commands[0].args.at(2), "arduino:avr@1.8.6");
    EXPECT_TRUE(fs::is_regular_file(install.directories.data / "package_index.json"));
    EXPECT_EQ(SeededInstall::read(install.directories.downloads / "packages" / "avr-1.8.6.tar.bz2"), "archive");
}

TEST(ArduinoCli, SeedingNeverReplacesAFile) {
    const SeededInstall install("emb-seed-keep-test");
    fs::create_directories(install.directories.data);
    SeededInstall::write(install.directories.data / "package_index.json", "newer");
    FakeRunner fake;
    const ArduinoCli cli(install.cli(), install.directories, fake.runner());
    cli.seedFromBundle();
    EXPECT_EQ(SeededInstall::read(install.directories.data / "package_index.json"), "newer");
    EXPECT_TRUE(fs::is_regular_file(install.directories.downloads / "packages" / "avr-1.8.6.tar.bz2"));
    EXPECT_FALSE(fs::exists(install.directories.downloads / "packages" / "avr-1.8.6.tar.bz2.part"));
}

TEST(ArduinoCli, UpdatesTheIndexForAPlatformThatIsNotShipped) {
    const SeededInstall install("emb-seed-other-test");
    FakeRunner fake;
    fake.replies = {reply("{}"), reply("{}")};
    const ArduinoCli cli(install.cli(), install.directories, fake.runner());
    const auto outcome = cli.installPlatform("esp32:esp32");
    ASSERT_TRUE(outcome.ok());
    ASSERT_EQ(fake.commands.size(), 2U);
    EXPECT_EQ(fake.commands[0].args.at(1), "update-index");
    EXPECT_EQ(fake.commands[1].args.at(2), "esp32:esp32");
}

TEST(ArduinoCli, InstallsOfflineWhenAnIndexIsAlreadyThere) {
    const SeededInstall install("emb-seed-offline-test");
    FakeRunner fake;
    fake.replies = {reply(R"j({"error": "dial tcp: lookup downloads.arduino.cc: no such host"})j", 1),
                    reply("{}")};
    const ArduinoCli cli(install.cli(), install.directories, fake.runner());
    const auto outcome = cli.installPlatform("esp32:esp32");
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().success);
    ASSERT_EQ(fake.commands.size(), 2U);
    EXPECT_EQ(fake.commands[1].args.at(1), "install");
}

TEST(ArduinoCli, DoesNotInstallWhenTheIndexUpdateWasStopped) {
    // Closing the app stops the index update: the install, which cannot be stopped, must not
    // start after it (audit #302).
    const SeededInstall install("emb-seed-stopped-test");
    FakeRunner fake;
    Output stopped = reply("", 1);
    stopped.cancelled = true;
    fake.replies = {stopped, reply("{}")};
    const ArduinoCli cli(install.cli(), install.directories, fake.runner());
    const auto outcome = cli.installPlatform("esp32:esp32");
    ASSERT_TRUE(outcome.ok());
    EXPECT_FALSE(outcome.value().success);
    EXPECT_EQ(fake.commands.size(), 1U);
}

namespace {
/// An arduino-cli whose `core install` runs `during` (the index update answers at once).
emboite::process::Runner installRunner(std::function<Output(const Command&)> during) {
    return [during = std::move(during)](const Command& command) -> emboite::Result<Output> {
        if (command.args.size() > 1 && command.args[1] == "install") {
            return during(command);
        }
        return reply("{}");
    };
}

Output waitUntilStopped(const Command& command) {
    for (int i = 0; i < 1000 && !(command.canceller != nullptr && command.canceller->cancelled()); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    Output stopped = reply("", 1);
    stopped.cancelled = command.canceller != nullptr && command.canceller->cancelled();
    return stopped;
}
} // namespace

TEST(ArduinoCli, ReportsTheBytesAnInstallWrites) {
    const SeededInstall install("emb-install-progress-test");
    ArduinoCli cli(install.cli(), install.directories, installRunner([&](const Command&) {
                       fs::create_directories(install.directories.downloads / "packages");
                       std::ofstream(install.directories.downloads / "packages" / "esp32.tar.xz", std::ios::binary)
                           << std::string(4096, 'x');
                       std::this_thread::sleep_for(std::chrono::milliseconds(400));
                       return reply("{}");
                   }));
    cli.setInstallWatch(std::chrono::milliseconds(40), std::chrono::minutes(10));
    emboite::toolchain::InstallProgress progress;
    const auto outcome = cli.installPlatform("esp32:esp32", {}, nullptr, &progress);
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().success);
    EXPECT_GE(progress.bytes.load(), 4096U);
}

TEST(ArduinoCli, StopsAnInstallThatWritesNothingAnyMore) {
    const SeededInstall install("emb-install-idle-test");
    ArduinoCli cli(install.cli(), install.directories, installRunner(waitUntilStopped));
    cli.setInstallWatch(std::chrono::milliseconds(20), std::chrono::milliseconds(400));
    const auto outcome = cli.installPlatform("esp32:esp32");
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().timedOut); // told as a time limit, not as the user's Cancel
    EXPECT_FALSE(outcome.value().cancelled);
    EXPECT_FALSE(outcome.value().success);
}

// The point of the watch: a slow download that keeps writing runs longer than the idle limit
// without being cut.
TEST(ArduinoCli, NeverCutsASlowInstallThatKeepsWriting) {
    const SeededInstall install("emb-install-slow-test");
    ArduinoCli cli(install.cli(), install.directories, installRunner([&](const Command& command) {
                       fs::create_directories(install.directories.downloads);
                       std::ofstream file(install.directories.downloads / "slow.tar.xz", std::ios::binary);
                       for (int i = 0; i < 40; ++i) { // 40 x 25 ms = 1 s, the idle limit is 300 ms
                           file << std::string(512, 'x') << std::flush;
                           std::this_thread::sleep_for(std::chrono::milliseconds(25));
                           if (command.canceller != nullptr && command.canceller->cancelled()) {
                               Output stopped = reply("", 1);
                               stopped.cancelled = true;
                               return stopped;
                           }
                       }
                       return reply("{}");
                   }));
    cli.setInstallWatch(std::chrono::milliseconds(40), std::chrono::milliseconds(300));
    const auto outcome = cli.installPlatform("esp32:esp32");
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().success);
    EXPECT_FALSE(outcome.value().timedOut);
}

TEST(ArduinoCli, StillStopsAnInstallWhenTheUserCancels) {
    const SeededInstall install("emb-install-cancel-test");
    ArduinoCli cli(install.cli(), install.directories, installRunner(waitUntilStopped));
    cli.setInstallWatch(std::chrono::milliseconds(20), std::chrono::minutes(10));
    emboite::process::Canceller user;
    std::thread cancelLater([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        user.cancel();
    });
    const auto outcome = cli.installPlatform("esp32:esp32", {}, &user);
    cancelLater.join();
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().cancelled);
    EXPECT_FALSE(outcome.value().timedOut);
}

TEST(ArduinoCli, DetectsPortsAndBoards) {
    FakeRunner fake;
    fake.replies = {reply(std::string(kBoardList))};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto ports = cli.detectPorts();
    ASSERT_TRUE(ports.ok()) << ports.error().detail;
    ASSERT_EQ(ports.value().size(), 3U);

    const auto& unoPort = ports.value()[0];
    EXPECT_EQ(unoPort.address, "/dev/ttyACM0");
    EXPECT_EQ(unoPort.protocolLabel, "Serial Port (USB)");
    ASSERT_TRUE(unoPort.usb.has_value());
    EXPECT_EQ(unoPort.usb->vendor, 0x2341);
    EXPECT_EQ(unoPort.boardId, "uno");

    EXPECT_EQ(ports.value()[1].boardId, "nano"); // CH340 clone: recognised by USB id only
    EXPECT_EQ(ports.value()[2].boardId, "");     // built-in serial port
    EXPECT_FALSE(ports.value()[2].usb.has_value());
}

// A Mac with nothing plugged in still has serial ports: none of them is a board.
TEST(ArduinoCli, LeavesOutTheSerialPortsOfMacOs) {
    FakeRunner fake;
    fake.replies = {reply(R"j({
  "detected_ports": [
    {"port": {"address": "/dev/cu.debug-console", "label": "/dev/cu.debug-console", "protocol": "serial"}},
    {"port": {"address": "/dev/cu.Bluetooth-Incoming-Port", "label": "/dev/cu.Bluetooth-Incoming-Port", "protocol": "serial"}},
    {"port": {"address": "/dev/cu.wlan-debug", "label": "/dev/cu.wlan-debug", "protocol": "serial"}},
    {"port": {"address": "/dev/cu.HC-05", "label": "/dev/cu.HC-05", "protocol": "serial"}},
    {"matching_boards": [{"name": "Arduino Uno", "fqbn": "arduino:avr:uno"}],
     "port": {"address": "/dev/cu.usbmodem1101", "label": "/dev/cu.usbmodem1101", "protocol": "serial",
              "properties": {"pid": "0x0043", "vid": "0x2341"}}}
  ]
})j")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto ports = cli.detectPorts();
    ASSERT_TRUE(ports.ok()) << ports.error().detail;
    ASSERT_EQ(ports.value().size(), 2U);
    EXPECT_EQ(ports.value()[0].address, "/dev/cu.HC-05"); // a paired Bluetooth module stays
    EXPECT_EQ(ports.value()[1].address, "/dev/cu.usbmodem1101");
    EXPECT_EQ(ports.value()[1].boardId, "uno");

    EXPECT_TRUE(emboite::toolchain::isSystemSerialPort("/dev/tty.debug-console"));
    EXPECT_FALSE(emboite::toolchain::isSystemSerialPort("/dev/ttyS0"));
    EXPECT_FALSE(emboite::toolchain::isSystemSerialPort("COM3"));
    EXPECT_FALSE(emboite::toolchain::isSystemSerialPort("/dev/cu.usbserial-1420"));
}

TEST(ArduinoCli, CompilesWithTheBoardFqbn) {
    FakeRunner fake;
    fake.replies = {reply(std::string(kCompileSuccess))};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto outcome = cli.compile("/sketches/blink", uno(), "/build/blink");
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().success);
    ASSERT_EQ(outcome.value().memory.size(), 2U);
    EXPECT_EQ(outcome.value().memory[0].section, "text");
    EXPECT_EQ(outcome.value().memory[0].size, 924U);
    EXPECT_EQ(outcome.value().memory[1].max, 2048U);
    EXPECT_NE(outcome.value().out.find("924 bytes"), std::string::npos);

    const auto& args = fake.commands.at(0).args;
    EXPECT_EQ(args.at(0), "compile");
    EXPECT_EQ(args.at(2), "arduino:avr:uno");
    EXPECT_EQ(args.at(4), fs::absolute("/build/blink").u8string());
    EXPECT_FALSE(fake.commands.at(0).mustFinish);
}

// Audit 2026-11-24: json::value() threw out of compile() when a size was not a number.
TEST(ArduinoCli, IgnoresOddMemorySizes) {
    FakeRunner fake;
    fake.replies = {reply(R"({"success": true, "builder_result": {"executable_sections_size": [
        {"name": "text", "size": "924", "max_size": null}, 3, {"name": "data", "size": 10, "max_size": 2048}]}})")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto outcome = cli.compile("/sketches/blink", uno(), "/build/blink");
    ASSERT_TRUE(outcome.ok());
    ASSERT_EQ(outcome.value().memory.size(), 2U);
    EXPECT_EQ(outcome.value().memory[0].size, 0U);
    EXPECT_EQ(outcome.value().memory[1].max, 2048U);
}

TEST(ArduinoCli, ReportsCompilationFailures) {
    FakeRunner fake;
    fake.replies = {reply(std::string(kCompileFailure), 1)};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto outcome = cli.compile("/s/bad", uno(), "/b");
    ASSERT_TRUE(outcome.ok());
    EXPECT_FALSE(outcome.value().success);
    EXPECT_NE(outcome.value().err.find("Servo.h"), std::string::npos);
    EXPECT_EQ(outcome.value().error, "Error during build: exit status 1");
}

TEST(ArduinoCli, UploadsToThePort) {
    FakeRunner fake;
    fake.replies = {reply(std::string(kUploadFailure), 1)};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto outcome = cli.upload("/s/blink", uno(), "/b", "/dev/ttyNOPE");
    ASSERT_TRUE(outcome.ok());
    EXPECT_FALSE(outcome.value().success);
    EXPECT_NE(outcome.value().err.find("cannot open port"), std::string::npos);
    const auto& args = fake.commands.at(0).args;
    EXPECT_EQ(args.at(0), "upload");
    EXPECT_EQ(args.at(4), "/dev/ttyNOPE");
    EXPECT_TRUE(fake.commands.at(0).mustFinish); // a half-flashed board: never stopped on exit
}

TEST(ArduinoCli, ReadsFatalErrorsWrittenToStderr) {
    FakeRunner fake;
    Output failure = reply("", 1);
    failure.err = R"j({"error": "Error during Upload: Failed uploading: port not found"})j";
    fake.replies = {failure};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto outcome = cli.upload("/s", uno(), "/b", "COM9");
    ASSERT_TRUE(outcome.ok());
    EXPECT_FALSE(outcome.value().success);
    EXPECT_EQ(outcome.value().error, "Error during Upload: Failed uploading: port not found");
    EXPECT_EQ(outcome.value().err.find('{'), std::string::npos);
}

TEST(ArduinoCli, KeepsUploaderMessagesOnSuccess) {
    FakeRunner fake;
    fake.replies = {reply(R"j({"stdout": "", "stderr": "avrdude: 924 bytes of flash verified\n",
                              "updated_upload_port": null})j")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto outcome = cli.upload("/s", uno(), "/b", "COM3");
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().success);
    EXPECT_NE(outcome.value().err.find("verified"), std::string::npos);
}

TEST(ArduinoCli, KeepsRawOutputWhenItIsNotJson) {
    FakeRunner fake;
    Output crash = reply("panic: something", 2);
    crash.err = "goroutine 1";
    fake.replies = {crash};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto outcome = cli.upload("/s", uno(), "/b", "COM3");
    ASSERT_TRUE(outcome.ok());
    EXPECT_FALSE(outcome.value().success);
    EXPECT_EQ(outcome.value().out, "panic: something");
    EXPECT_EQ(outcome.value().err, "goroutine 1");
}

TEST(Directories, ArePrivateToEmboite) {
    const auto directories = Directories::defaults();
    // The folder of the old name is still used on a computer whose boards are there.
    EXPECT_TRUE(directories.data.u8string().find("Emboite") != std::string::npos ||
                directories.data.u8string().find("Scratch2Arduino") != std::string::npos);
    EXPECT_EQ(directories.data.parent_path(), directories.user.parent_path());
}

// Before 2.0 the program was named Scratch2Arduino: its downloaded boards are used where they are.
TEST(Directories, KeepUsingTheBoardsOfTheOldFolder) {
    const fs::path base = fs::temp_directory_path() / "emb-boards-folder-test";
    std::error_code ignored;
    fs::remove_all(base, ignored);
    EXPECT_EQ(emboite::toolchain::boardsDirectoryIn(base), base / "Emboite");
    fs::create_directories(base / "Scratch2Arduino" / "arduino");
    EXPECT_EQ(emboite::toolchain::boardsDirectoryIn(base), base / "Scratch2Arduino");
    fs::create_directories(base / "Emboite" / "arduino");
    EXPECT_EQ(emboite::toolchain::boardsDirectoryIn(base), base / "Emboite");
    fs::remove_all(base, ignored);
}

#ifdef EMBOITE_BUNDLED_ARDUINO_CLI
// The arduino-cli downloaded by the build really runs (no network needed).
TEST(BundledArduinoCli, ReportsItsVersion) {
    const fs::path temp = fs::temp_directory_path() / "emb-arduino-cli-test";
    const ArduinoCli cli(fs::u8path(EMBOITE_BUNDLED_ARDUINO_CLI), {temp / "data", temp / "downloads", temp / "user"});
    const auto version = cli.version();
    ASSERT_TRUE(version.ok()) << version.error().detail;
    EXPECT_EQ(version.value(), EMBOITE_BUNDLED_ARDUINO_CLI_VERSION);
}
#endif

TEST(ArduinoCli, ListsAndInstallsLibraries) {
    FakeRunner fake;
    fake.replies = {reply(R"({"installed_libraries":[{"library":{"name":"Servo","version":"1.3.0"}}]})"),
                    reply(R"({"installed_libraries":[]})"), reply("{}"), reply("{}")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto installed = cli.installedLibraries();
    ASSERT_TRUE(installed.ok());
    EXPECT_EQ(installed.value(), std::vector<std::string>{"Servo"});
    const auto missing = emboite::toolchain::missingLibraries(cli, {"Servo"});
    ASSERT_TRUE(missing.ok());
    EXPECT_EQ(missing.value(), std::vector<std::string>{"Servo"});
    const auto outcome = cli.installLibraries(missing.value());
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().success);
    ASSERT_EQ(fake.commands.size(), 4U);
    EXPECT_EQ(fake.commands[2].args.at(1), "update-index");
    EXPECT_EQ(fake.commands[3].args.at(2), "Servo");
}

// Audit #301: the libraries of a board package are only listed for a board.
TEST(ArduinoCli, ListsTheLibrariesOfTheBoardPackageForABoard) {
    FakeRunner fake;
    fake.replies = {reply(R"({"installed_libraries":[{"library":{"name":"Servo","location":"platform"}}]})"),
                    reply(R"({"installed_libraries":[]})")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto missing = emboite::toolchain::missingLibraries(cli, {"Servo"}, "arduino:avr:uno");
    ASSERT_TRUE(missing.ok());
    EXPECT_TRUE(missing.value().empty()); // Servo comes with the AVR core: nothing to download
    ASSERT_EQ(fake.commands.size(), 1U);
    const auto& args = fake.commands[0].args;
    const auto fqbn = std::find(args.begin(), args.end(), "--fqbn");
    ASSERT_NE(fqbn, args.end());
    EXPECT_EQ(*(fqbn + 1), "arduino:avr:uno");
    EXPECT_FALSE(cli.listLibraries("--bad").ok()); // never read as an option
}

TEST(ArduinoCli, InstallsLibrariesOfflineWhenTheLibraryIndexIsThere) {
    FakeRunner offline;
    offline.replies = {reply("", 1), reply("{}")}; // update-index fails (no network), install runs
    const fs::path data = fs::temp_directory_path() / "emb-lib-index-test";
    fs::remove_all(data);
    fs::create_directories(data);
    const Directories directories{data, kDirectories.downloads, kDirectories.user};

    const ArduinoCli without("arduino-cli", directories, offline.runner());
    const auto refused = without.installLibraries({"Servo"});
    ASSERT_TRUE(refused.ok());
    EXPECT_FALSE(refused.value().success); // no index yet: the failure is reported
    EXPECT_EQ(offline.commands.size(), 1U);

    std::ofstream(data / "library_index.json") << "{}";
    offline.replies = {reply("", 1), reply("{}")};
    offline.commands.clear();
    const ArduinoCli with("arduino-cli", directories, offline.runner());
    const auto installed = with.installLibraries({"Servo"});
    ASSERT_TRUE(installed.ok());
    EXPECT_TRUE(installed.value().success);
    ASSERT_EQ(offline.commands.size(), 2U); // the install was tried
    EXPECT_EQ(offline.commands[1].args.at(1), "install");

    // The install fails too: the index error goes with it, so that "no network" can still be said.
    FakeRunner failing;
    failing.replies = {reply(R"({"error":"dial tcp: lookup downloads.arduino.cc: no such host"})", 1),
                       reply(R"({"error":"library not found"})", 1)};
    const ArduinoCli stale("arduino-cli", directories, failing.runner());
    const auto failed = stale.installLibraries({"Servo"});
    ASSERT_TRUE(failed.ok());
    EXPECT_FALSE(failed.value().success);
    EXPECT_NE(failed.value().err.find("no such host"), std::string::npos);
    fs::remove_all(data);
}

TEST(ArduinoCli, ListsInstalledLibrariesWithTheirVersion) {
    FakeRunner fake;
    fake.replies = {reply(R"j({"installed_libraries": [
      {"library": {"name": "Wire", "version": "1.0", "location": "platform", "provides_includes": ["Wire.h"]}},
      {"library": {"name": "ArduinoJson", "version": "7.2.0", "author": "Benoit", "sentence": "JSON.",
                   "location": "user", "provides_includes": ["ArduinoJson.h", "ArduinoJson.hpp"]}}]})j")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto libraries = cli.listLibraries();
    ASSERT_TRUE(libraries.ok());
    ASSERT_EQ(libraries.value().size(), 2U);
    const auto& json = libraries.value()[0]; // sorted by name
    EXPECT_EQ(json.name, "ArduinoJson");
    EXPECT_EQ(json.version, "7.2.0");
    EXPECT_EQ(json.author, "Benoit");
    EXPECT_EQ(json.includes, (std::vector<std::string>{"ArduinoJson.h", "ArduinoJson.hpp"}));
    EXPECT_FALSE(json.builtIn);
    EXPECT_TRUE(libraries.value()[1].builtIn);
}

TEST(ArduinoCli, SearchesTheRegistry) {
    FakeRunner fake;
    fake.replies = {reply(R"j({"libraries": [
      {"name": "Servo", "latest": {"author": "Arduino", "version": "1.3.0", "sentence": "Servos.",
       "category": "Device Control", "architectures": ["avr", "esp32"]}, "available_versions": ["1.2.0", "1.3.0"]},
      {"name": "ServoEasing", "latest": {"version": "3.0.0"}},
      {"name": "Third"}]})j")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto found = cli.searchLibraries("  servo  -motor ", 2);
    ASSERT_TRUE(found.ok());
    ASSERT_EQ(found.value().size(), 2U);
    EXPECT_EQ(found.value()[0].name, "Servo");
    EXPECT_EQ(found.value()[0].latestVersion, "1.3.0");
    EXPECT_EQ(found.value()[0].versions, (std::vector<std::string>{"1.2.0", "1.3.0"}));
    EXPECT_EQ(found.value()[0].category, "Device Control");
    EXPECT_EQ(found.value()[1].name, "ServoEasing");
    // Every word is an argument; none can be read as an option.
    EXPECT_EQ(withoutConfigFile(fake.commands[0].args),
              (std::vector<std::string>{"lib", "search", "--omit-releases-details", "servo", "motor", "--json",
                                        "--no-color"}));
}

TEST(ArduinoCli, InstallsAndRemovesOneLibrary) {
    FakeRunner fake;
    fake.replies = {reply("{}"), reply("{}"), reply("{}")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    ASSERT_TRUE(cli.installLibrary("Adafruit NeoPixel", "").ok());
    ASSERT_TRUE(cli.installLibrary("Servo", "1.2.0").ok());
    ASSERT_TRUE(cli.uninstallLibrary("Servo").ok());
    EXPECT_EQ(fake.commands[0].args.at(2), "Adafruit NeoPixel");
    EXPECT_EQ(fake.commands[1].args.at(2), "Servo@1.2.0");
    EXPECT_EQ(fake.commands[2].args.at(1), "uninstall");
    // Never an option or a version smuggled in the name.
    EXPECT_FALSE(cli.installLibrary("--git-url", "").ok());
    EXPECT_FALSE(cli.installLibrary("Servo@1.0", "").ok());
    EXPECT_FALSE(cli.installLibrary("Servo", "1.0 --no-deps").ok());
    EXPECT_FALSE(cli.uninstallLibrary("").ok());
    EXPECT_EQ(fake.commands.size(), 3U);
}

TEST(ArduinoCli, RefusesLibraryNamesThatAreOptions) {
    FakeRunner fake;
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    EXPECT_FALSE(cli.installLibraries({"Servo", "--git-url"}).ok());
    EXPECT_FALSE(cli.installLibraries({"--log-file=/tmp/x"}).ok());
    EXPECT_FALSE(cli.installLibraries({"Servo@--zip-path"}).ok());
    EXPECT_FALSE(cli.installLibraries({""}).ok());
    EXPECT_FALSE(cli.installLibraries({"@1.0"}).ok());
    EXPECT_FALSE(cli.installLibraries({"Servo@"}).ok());
    EXPECT_FALSE(cli.installLibraries({"A@1@2"}).ok());
    EXPECT_FALSE(cli.installLibraries({" Servo\n--git-url"}).ok());
    EXPECT_FALSE(cli.installLibraries({std::string(201, 'a')}).ok());
    EXPECT_TRUE(fake.commands.empty());

    // Registry names with spaces and versions still install.
    fake.replies = {reply("{}"), reply("{}")};
    ASSERT_TRUE(cli.installLibraries({"DHT sensor library", "Servo@1.2.3", "Adafruit GFX Library@1.11.9"}).ok());
    ASSERT_EQ(fake.commands.size(), 2U);
    EXPECT_EQ(fake.commands[0].args.at(1), "update-index");
    EXPECT_EQ(fake.commands[1].args.at(2), "DHT sensor library");
    EXPECT_EQ(fake.commands[1].args.at(3), "Servo@1.2.3");
    EXPECT_EQ(fake.commands[1].args.at(4), "Adafruit GFX Library@1.11.9");
    fake.commands.clear();

    // Unsafe requests of a project are dropped before anything is installed.
    EXPECT_EQ(emboite::toolchain::librariesToInstall({}, {{"--git-url", ""}, {"Servo", "-1"}, {"Bounce2", ""}}, {}),
              (std::vector<std::string>{"Bounce2"}));
}

TEST(ArduinoCli, RunsInItsOwnFolderWithItsOwnConfiguration) {
    // Never in the current directory, and no arduino-cli.yaml searched in it or above it.
    const auto root = std::filesystem::temp_directory_path() / "emboite-cli-cwd-test";
    std::filesystem::remove_all(root);
    const emboite::toolchain::Directories directories{root / "data", root / "downloads", root / "user"};
    FakeRunner fake;
    fake.replies = {reply(R"j({"Application": "arduino-cli", "VersionString": "1.5.1"})j")};
    const ArduinoCli cli("arduino-cli", directories, fake.runner());
    ASSERT_TRUE(cli.version().ok());
    ASSERT_EQ(fake.commands.size(), 1U);
    const Command& command = fake.commands[0];
    EXPECT_EQ(command.workingDirectory, directories.data);
    EXPECT_EQ(command.env.at("ARDUINO_LIBRARY_ENABLE_UNSAFE_INSTALL"), "false");
    const auto flag = std::find(command.args.begin(), command.args.end(), "--config-file");
    ASSERT_NE(flag, command.args.end());
    EXPECT_EQ(*(flag + 1), (directories.data / "arduino-cli.yaml").u8string());
    EXPECT_TRUE(std::filesystem::is_regular_file(directories.data / "arduino-cli.yaml"));
    std::filesystem::remove_all(root);
}

TEST(ArduinoCli, DoesNotRunWhenItsFolderCannotBePrepared) {
    const auto root = std::filesystem::temp_directory_path() / "emboite-cli-blocked-test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    std::ofstream(root / "data").put('x'); // a file where the folder should be
    const emboite::toolchain::Directories directories{root / "data", root / "downloads", root / "user"};
    FakeRunner fake;
    const ArduinoCli cli("arduino-cli", directories, fake.runner());
    EXPECT_FALSE(cli.version().ok());
    EXPECT_TRUE(fake.commands.empty());
    std::filesystem::remove_all(root);
}

TEST(ArduinoCli, ChoosesTheLibrariesToInstallForAProject) {
    using emboite::toolchain::InstalledLibrary;
    using emboite::toolchain::librariesToInstall;
    std::vector<InstalledLibrary> installed(3);
    installed[0].name = "Servo";
    installed[0].version = "1.3.0";
    installed[1].name = "ArduinoJson";
    installed[1].version = "7.2.0";
    installed[2].name = "Wire";
    installed[2].version = "1.0";
    installed[2].builtIn = true;
    EXPECT_TRUE(librariesToInstall({"Servo"}, {}, installed).empty());
    EXPECT_EQ(librariesToInstall({"Servo", "U8g2"}, {{"ArduinoJson", ""}, {"Bounce2", ""}}, installed),
              (std::vector<std::string>{"Bounce2", "U8g2"}));
    // A requested version replaces another installed one; built-in libraries stay as they are.
    EXPECT_EQ(librariesToInstall({"Servo"}, {{"Servo", "1.2.0"}, {"ArduinoJson", "7.2.0"}, {"Wire", "2.0"}}, installed),
              (std::vector<std::string>{"Servo@1.2.0"}));
}

TEST(ArduinoCli, SuggestsLibrariesForAMissingHeader) {
    FakeRunner fake;
    fake.replies = {reply(R"j({"libraries": [{"name": "ArduinoJson"}]})j"),
                    reply(R"j({"libraries": [{"name": "ArduinoJson"}, {"name": "Other"}]})j")};
    const ArduinoCli cli("arduino-cli", kDirectories, fake.runner());
    const auto names = emboite::toolchain::librariesProviding(cli, "ArduinoJson.h");
    ASSERT_TRUE(names.ok());
    EXPECT_EQ(names.value(), (std::vector<std::string>{"ArduinoJson", "Other"}));
    EXPECT_EQ(fake.commands[0].args.at(3), "name=ArduinoJson");
    EXPECT_EQ(fake.commands[1].args.at(3), "provides=ArduinoJson.h");
}

TEST(ArduinoCli, FindsTheLibrariesASketchNeeds) {
    using emboite::toolchain::requiredLibraries;
    EXPECT_TRUE(requiredLibraries("void setup() {}\n").empty());
    EXPECT_EQ(requiredLibraries("#include <Servo.h>\n#include \"Servo.h\"\n#include <Wire.h>\n"),
              std::vector<std::string>{"Servo"});
    EXPECT_TRUE(requiredLibraries("// #include <Servo2.h>").empty());
}

} // namespace
