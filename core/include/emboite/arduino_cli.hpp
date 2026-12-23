#pragma once

#include "emboite/boards.hpp"
#include "emboite/process.hpp"
#include "emboite/project.hpp"
#include "emboite/result.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace emboite::toolchain {

/// Per-user folder of Emboîte:
/// %LOCALAPPDATA%\Emboite, ~/Library/Application Support/Emboite or
/// $XDG_DATA_HOME/Emboite (~/.local/share/Emboite).
/// The folder of the old name (Scratch2Arduino, before 2.0) stays the one used while it holds the
/// downloaded boards and the new one does not: they take several GB.
[[nodiscard]] std::filesystem::path userDataDirectory();

/// `base`/Emboite, or `base`/Scratch2Arduino when only that one holds downloaded boards.
[[nodiscard]] std::filesystem::path boardsDirectoryIn(const std::filesystem::path& base);

/// Where arduino-cli keeps its cores, downloads and libraries. Private to Emboîte, so
/// it never interferes with an Arduino IDE installed on the same computer.
struct Directories {
    std::filesystem::path data;
    std::filesystem::path downloads;
    std::filesystem::path user;

    /// <userDataDirectory()>/arduino/{data,downloads,user}
    [[nodiscard]] static Directories defaults();
};

/// Finds arduino-cli: $EMBOITE_ARDUINO_CLI, next to the running executable (bundled copy),
/// <exe>/../libexec/emboite (Linux install), then the PATH. Empty if not found.
[[nodiscard]] std::filesystem::path locateArduinoCli();

/// A serial port seen by arduino-cli, with the board we think is plugged in.
struct DetectedPort {
    std::string address;       ///< "/dev/ttyACM0", "COM3"
    std::string label;         ///< Name to show.
    std::string protocol;      ///< "serial", "network"...
    std::string protocolLabel; ///< "Serial Port (USB)"
    std::optional<UsbId> usb;
    std::vector<std::string> matchingFqbns; ///< Boards recognised by arduino-cli.
    std::string boardId; ///< Our board id ("uno"...), empty when unknown.
};

/// A serial port of macOS itself, never a board ("/dev/cu.debug-console",
/// "/dev/cu.Bluetooth-Incoming-Port", "/dev/cu.wlan-debug"): left out of the detected ports, so
/// that with no board plugged in the list is empty (and the virtual board is chosen).
[[nodiscard]] bool isSystemSerialPort(std::string_view address);

/// Result of an arduino-cli command that ran (successfully or not).
struct CommandOutcome {
    bool success = false;
    bool timedOut = false;
    bool cancelled = false; ///< The user (or the app closing) stopped it: nothing went wrong.
    std::string out;   ///< Tool output for the user (compiler/uploader messages).
    std::string err;   ///< Tool error output.
    std::string error; ///< arduino-cli's own error message, if any (a removal that succeeded: what was left behind).
};

struct MemoryUsage {
    std::string section; ///< "text" (program storage) or "data" (global variables).
    std::uint64_t size = 0;
    std::uint64_t max = 0;
};

struct CompileOutcome : CommandOutcome {
    std::vector<MemoryUsage> memory;
};

/// A library of the Arduino registry (arduino-cli lib search).
struct LibraryInfo {
    std::string name;     ///< Registry name, as given to installLibrary() ("Adafruit NeoPixel").
    std::string author;
    std::string sentence; ///< One-line description (in English, as published).
    std::string category; ///< "Display", "Sensors"...
    std::string website;
    std::string latestVersion;
    std::vector<std::string> versions;      ///< Every published version, oldest first.
    std::vector<std::string> architectures; ///< "avr", "esp32", "*" (any)...
};

/// A library installed for arduino-cli (arduino-cli lib list).
struct InstalledLibrary {
    std::string name;
    std::string version;
    std::string author;
    std::string sentence;
    std::string website;
    std::vector<std::string> includes; ///< Headers it provides ("Servo.h").
    /// Comes with a board package (Wire, SoftwareSerial...): it cannot be removed.
    bool builtIn = false;
};

/// A platform (board core) installed for arduino-cli (arduino-cli core list).
struct InstalledPlatform {
    std::string id;      ///< "arduino:avr"
    std::string version; ///< "1.8.6"
};

/// Progress of a platform install, read from another thread (see ArduinoCli::installPlatform()).
struct InstallProgress {
    std::atomic<std::uint64_t> bytes{0};
};

/// Drives the arduino-cli executable (JSON output).
class ArduinoCli {
public:
    ArduinoCli(std::filesystem::path executable, Directories directories,
               process::Runner runner = process::systemRunner());

    [[nodiscard]] const std::filesystem::path& executable() const noexcept { return executable_; }
    [[nodiscard]] const Directories& directories() const noexcept { return directories_; }

    /// arduino-cli version, e.g. "1.5.1".
    [[nodiscard]] Result<std::string> version() const;

    /// True when the platform (core) of a board, e.g. "arduino:avr", is installed.
    [[nodiscard]] Result<bool> isPlatformInstalled(std::string_view platform) const;

    /// The installed platforms, with their version.
    [[nodiscard]] Result<std::vector<InstalledPlatform>> installedPlatforms() const;

    /// Downloads and installs a platform (needs the internet, once per platform), at `version`
    /// when given, else the latest one. When the installer ships the platform (an "arduino-seed"
    /// folder next to arduino-cli, see seedFromBundle()), the shipped version is installed from the
    /// shipped archives, without the internet.
    /// `canceller`: lets the user stop the download and the install at any time (the outcome is
    /// then `cancelled`; what was installed halfway is left for the caller to clean, see
    /// installBoardPackage()).
    /// `progress`: filled while it runs with the bytes written on the disk since it started (downloads,
    /// then files unpacked), so that a slow download is seen as progressing and not as a hang. An
    /// install that writes nothing for ten minutes is stopped: the outcome is then `timedOut`, whatever
    /// the total time (a slow connection that keeps downloading is never cut).
    [[nodiscard]] Result<CommandOutcome> installPlatform(std::string_view platform, std::string_view version = {},
                                                         const process::Canceller* canceller = nullptr,
                                                         InstallProgress* progress = nullptr) const;

    /// How often an install is measured, and how long it may write nothing (tests shorten both).
    void setInstallWatch(std::chrono::milliseconds scanEvery, std::chrono::milliseconds idleLimit) noexcept {
        installScanEvery_ = scanEvery;
        installIdleLimit_ = idleLimit;
    }

    /// Removes an installed platform (arduino-cli also removes the tools no other platform needs).
    [[nodiscard]] Result<CommandOutcome> uninstallPlatform(std::string_view platform) const;

    /// Copies the board indexes and archives shipped in <arduino-cli folder>/arduino-seed into
    /// the private folders, only those missing (never replaces a file). Does nothing without a seed.
    void seedFromBundle() const;

    /// Version of `platform` shipped in the seed ("1.8.6"), empty when it is not shipped.
    [[nodiscard]] std::string seededVersion(std::string_view platform) const;

    /// Names of the Arduino libraries installed in the private folder ("Servo"...).
    [[nodiscard]] Result<std::vector<std::string>> installedLibraries(std::string_view fqbn = {}) const;

    /// Downloads and installs libraries by name (needs the internet, once per library; with the library
    /// index already downloaded, an index that cannot be refreshed offline is not an error).
    /// A name may carry a version: "Servo@1.2.0".
    [[nodiscard]] Result<CommandOutcome> installLibraries(const std::vector<std::string>& names) const;

    /// The installed libraries, with their version. Those bundled in a board package (Servo and
    /// LiquidCrystal of arduino:avr) are only listed for a board: pass its `fqbn` (audit #301).
    [[nodiscard]] Result<std::vector<InstalledLibrary>> listLibraries(std::string_view fqbn = {}) const;

    /// Downloads the list of the libraries of the Arduino registry (needs the internet).
    [[nodiscard]] Result<CommandOutcome> updateLibraryIndex() const;

    /// Libraries of the registry matching `query` (words searched in names, authors and
    /// descriptions), best matches first, at most `limit`. Uses the downloaded list: call
    /// updateLibraryIndex() first when it may be missing or old.
    [[nodiscard]] Result<std::vector<LibraryInfo>> searchLibraries(std::string_view query, std::size_t limit) const;

    /// Installs one library (its latest version when `version` is empty) and the libraries it
    /// needs. Replaces an installed copy of another version.
    [[nodiscard]] Result<CommandOutcome> installLibrary(std::string_view name, std::string_view version) const;

    /// Removes an installed library.
    [[nodiscard]] Result<CommandOutcome> uninstallLibrary(std::string_view name) const;

    /// Serial ports, with the matching board of `boards` when it can be recognised.
    [[nodiscard]] Result<std::vector<DetectedPort>> detectPorts(const BoardDatabase& boards = BoardDatabase::builtin()) const;

    /// Compiles the sketch folder `sketch` (containing <name>/<name>.ino) for `board`.
    [[nodiscard]] Result<CompileOutcome> compile(const std::filesystem::path& sketch, const Board& board,
                                                 const std::filesystem::path& buildDirectory) const;

    /// Uploads a sketch compiled by compile() with the same build directory.
    [[nodiscard]] Result<CommandOutcome> upload(const std::filesystem::path& sketch, const Board& board,
                                                const std::filesystem::path& buildDirectory,
                                                std::string_view port) const;

private:
    [[nodiscard]] Result<process::Output> run(std::vector<std::string> args, std::chrono::milliseconds timeout,
                                              const process::Canceller* canceller = nullptr) const;
    /// Runs a platform install with its watch: progress, and a stop after ten idle minutes.
    [[nodiscard]] Result<process::Output> runInstallWatched(std::vector<std::string> args,
                                                            const process::Canceller* canceller,
                                                            InstallProgress* progress) const;

    std::chrono::milliseconds installScanEvery_{5000};
    std::chrono::milliseconds installIdleLimit_{600000};
    std::filesystem::path executable_;
    Directories directories_;
    process::Runner runner_;
};

/// Arduino libraries (registry names) a sketch includes, for the libraries Emboîte
/// knows how to install ("#include <Servo.h>" -> "Servo"). Sorted, without duplicates.
[[nodiscard]] std::vector<std::string> requiredLibraries(std::string_view source);

/// The libraries of `required` that are not installed yet (for the board `fqbn`: the libraries of its
/// package count as installed).
[[nodiscard]] Result<std::vector<std::string>> missingLibraries(const ArduinoCli& cli, const std::vector<std::string>& required,
                                                                std::string_view fqbn = {});

/// What to install for a project: the libraries of `required` (names, any version) and of
/// `requests` (Project::libraries) that are not installed, or not in the requested version.
/// Returned as arguments of installLibraries(): "Name" or "Name@1.2.3". `installed` is the
/// result of listLibraries().
[[nodiscard]] std::vector<std::string> librariesToInstall(const std::vector<std::string>& required,
                                                          const std::vector<project::Library>& requests,
                                                          const std::vector<InstalledLibrary>& installed);

/// Registry names worth suggesting for a missing header ("ArduinoJson.h" -> "ArduinoJson"):
/// the libraries named like the header first, then those declaring it. Empty when unknown.
[[nodiscard]] Result<std::vector<std::string>> librariesProviding(const ArduinoCli& cli, std::string_view header);

} // namespace emboite::toolchain
