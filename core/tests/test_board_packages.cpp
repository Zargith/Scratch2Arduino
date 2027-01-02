#include "test_directories.hpp"
#include "emboite/board_packages.hpp"

#include <gtest/gtest.h>
#include <algorithm>
#include <fstream>
#include <set>
#include <string>

namespace {

namespace fs = std::filesystem;
using emboite::process::Command;
using emboite::process::Output;
using emboite::toolchain::ArduinoCli;
using emboite::toolchain::BoardPackages;
using emboite::toolchain::Directories;
using emboite::toolchain::HostSystem;
using emboite::toolchain::InstalledPlatform;

/// A board index in the form arduino-cli downloads: two versions of a platform, and a tool shared
/// with another platform. Sizes are strings, as in the real indexes.
constexpr std::string_view kIndex = R"j({
  "packages": [{
    "name": "acme",
    "platforms": [
      {"architecture": "rocket", "version": "1.9.0", "archiveFileName": "rocket-1.9.0.zip", "size": "500",
       "toolsDependencies": [{"packager": "acme", "name": "gcc", "version": "1"}]},
      {"architecture": "rocket", "version": "1.10.0", "archiveFileName": "rocket-1.10.0.zip", "size": "1000",
       "toolsDependencies": [{"packager": "acme", "name": "gcc", "version": "2"},
                             {"packager": "acme", "name": "uploader", "version": "1"}]},
      {"architecture": "anvil", "version": "3.0.0", "archiveFileName": "anvil-3.0.0.zip", "size": "70",
       "toolsDependencies": [{"packager": "acme", "name": "uploader", "version": "1"}]}
    ],
    "tools": [
      {"name": "gcc", "version": "1", "systems": [
        {"host": "x86_64-pc-linux-gnu", "archiveFileName": "gcc-1-linux.tar.bz2", "size": "40"}]},
      {"name": "gcc", "version": "2", "systems": [
        {"host": "x86_64-pc-linux-gnu", "archiveFileName": "gcc-2-linux.tar.bz2", "size": "200"},
        {"host": "i686-mingw32", "archiveFileName": "gcc-2-win32.zip", "size": "300"},
        {"host": "x86_64-apple-darwin", "archiveFileName": "gcc-2-mac.tar.bz2", "size": "250"}]},
      {"name": "uploader", "version": "1", "systems": [
        {"host": "x86_64-pc-linux-gnu", "archiveFileName": "uploader-linux.tar.gz", "size": "20"},
        {"host": "x86_64-mingw32", "archiveFileName": "uploader-win64.zip", "size": "25"},
        {"host": "i686-mingw32", "archiveFileName": "uploader-win32.zip", "size": "22"},
        {"host": "i386-apple-darwin11", "archiveFileName": "uploader-mac.tar.gz", "size": "21"}]}
    ]
  }]
})j";

struct Folders {
    fs::path root;
    Directories directories;

    explicit Folders(const std::string& name) : root(fs::temp_directory_path() / name) {
        fs::remove_all(root);
        directories = {root / "data", root / "downloads", root / "user"};
        fs::create_directories(directories.data);
        fs::create_directories(directories.downloads / "packages");
        write(directories.data / "package_acme_index.json", std::string(kIndex));
    }
    ~Folders() {
        std::error_code error;
        fs::remove_all(root, error);
    }
    Folders(const Folders&) = delete;
    Folders& operator=(const Folders&) = delete;

    static void write(const fs::path& path, const std::string& text) {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }
    void download(const std::string& name, std::size_t bytes = 1) const {
        write(directories.downloads / "packages" / name, std::string(bytes, 'x'));
    }
};

TEST(BoardPackages, EveryBoardBelongsToOnePackage) {
    const auto& packages = BoardPackages::builtin();
    ASSERT_FALSE(packages.packages().empty()) << "resources/board-packages.json did not load";
    for (const auto& board : emboite::BoardDatabase::builtin().boards()) {
        const auto* package = packages.forBoard(board);
        ASSERT_NE(package, nullptr) << board.id;
        EXPECT_NE(std::find(package->boards.begin(), package->boards.end(), board.id), package->boards.end());
    }
}

TEST(BoardPackages, OnlyArduinoAvrIsShipped) {
    const auto& packages = BoardPackages::builtin();
    for (const auto& package : packages.packages()) {
        EXPECT_EQ(package.shipped, package.platform == "arduino:avr") << package.id;
        EXPECT_FALSE(package.nameFr.empty());
        EXPECT_FALSE(package.nameEn.empty());
        EXPECT_FALSE(package.boards.empty()) << package.id;
        // Shipped or downloaded, every core has a pinned version (audit #176).
        EXPECT_FALSE(package.version.empty()) << package.id << ": every package has a pinned version";
        if (!package.shipped) {
            EXPECT_GT(package.downloadBytes, 0U) << package.id;
            EXPECT_GE(package.diskBytes, package.downloadBytes) << package.id;
        }
    }
    const auto* esp32 = packages.find("esp32");
    ASSERT_NE(esp32, nullptr);
    EXPECT_FALSE(esp32->shipped);
    EXPECT_EQ(esp32->boards, std::vector<std::string>{"esp32"});
}

TEST(BoardPackages, AdditionalIndexesComeFromThePackages) {
    const std::string urls = BoardPackages::builtin().additionalIndexUrls();
    EXPECT_NE(urls.find("package_esp32_index.json"), std::string::npos);
    EXPECT_NE(urls.find("package_esp8266com_index.json"), std::string::npos);
    EXPECT_EQ(urls.find("  "), std::string::npos);
}

TEST(BoardPackages, RejectsABoardWithoutPackage) {
    const auto result = BoardPackages::fromJson(
        R"j({"packages": [{"id": "avr", "name": {"fr": "a", "en": "a"}, "platform": "arduino:avr", "shipped": true}]})j",
        emboite::BoardDatabase::builtin());
    ASSERT_FALSE(result.ok());
    EXPECT_NE(result.error().detail.find("esp32"), std::string::npos);
}

TEST(BoardPackages, NeedsExactlyOneShippedPackage) {
    const auto result = BoardPackages::fromJson(
        R"j({"packages": [{"id": "a", "name": {"fr": "a", "en": "a"}, "platform": "x:y"}]})j", emboite::BoardDatabase{});
    EXPECT_FALSE(result.ok());
}

TEST(BoardPackages, FormatsSizesForPeople) {
    using emboite::Language;
    using emboite::toolchain::formatSize;
    EXPECT_EQ(formatSize(1'940'000'000, Language::French), "1,9 Go");
    EXPECT_EQ(formatSize(1'940'000'000, Language::English), "1.9 GB");
    EXPECT_EQ(formatSize(8'000'000'000, Language::English), "8 GB");
    EXPECT_EQ(formatSize(12'400'000'000, Language::English), "12 GB");
    EXPECT_EQ(formatSize(125'000'000, Language::French), "125 Mo");
    EXPECT_EQ(formatSize(1'500'000, Language::English), "1.5 MB");
    EXPECT_EQ(formatSize(1'200, Language::French), "2 ko");
}

TEST(BoardPackages, DownloadSizeCountsThePlatformAndItsToolsForTheHost) {
    const Folders folders("emb-packages-size-test");
    // Latest version (1.10.0 > 1.9.0): 1000 + gcc 2 + uploader.
    EXPECT_EQ(downloadSize(folders.directories, "acme:rocket", "", HostSystem::LinuxX64), 1000U + 200U + 20U);
    // No 64-bit Windows gcc: the 32-bit one, as arduino-cli does.
    EXPECT_EQ(downloadSize(folders.directories, "acme:rocket", "", HostSystem::WindowsX64), 1000U + 300U + 25U);
    // Apple Silicon takes the Intel builds; a host with a version number matches.
    EXPECT_EQ(downloadSize(folders.directories, "acme:rocket", "", HostSystem::MacArm64), 1000U + 250U + 21U);
    EXPECT_EQ(downloadSize(folders.directories, "acme:rocket", "1.9.0", HostSystem::LinuxX64), 500U + 40U);
    EXPECT_FALSE(downloadSize(folders.directories, "acme:rocket", "9.9.9", HostSystem::LinuxX64).has_value());
    EXPECT_FALSE(downloadSize(folders.directories, "other:board", "", HostSystem::LinuxX64).has_value());
}

TEST(BoardPackages, DownloadSizeLeavesOutWhatIsAlreadyThere) {
    const Folders folders("emb-packages-size-cached-test");
    folders.download("rocket-1.10.0.zip");                                               // archive kept
    fs::create_directories(folders.directories.data / "packages/acme/tools/uploader/1"); // tool installed
    EXPECT_EQ(downloadSize(folders.directories, "acme:rocket", "1.10.0", HostSystem::LinuxX64), 200U);
}

TEST(BoardPackages, DiskUsageAddsTheFoldersAndArchives) {
    const Folders folders("emb-packages-disk-test");
    Folders::write(folders.directories.data / "packages/acme/hardware/rocket/1.10.0/platform.txt", std::string(100, 'p'));
    Folders::write(folders.directories.data / "packages/acme/tools/gcc/2/bin/gcc", std::string(300, 'g'));
    Folders::write(folders.directories.data / "packages/acme/tools/gcc/1/bin/gcc", std::string(999, 'o')); // other version
    folders.download("rocket-1.10.0.zip", 50);
    EXPECT_EQ(diskUsage(folders.directories, "acme:rocket", "1.10.0"), 100U + 300U + 50U);
}

TEST(BoardPackages, ArchivesOfARemovedPlatformSkipThoseStillNeeded) {
    const Folders folders("emb-packages-archives-test");
    for (const char* name : {"rocket-1.9.0.zip", "rocket-1.10.0.zip", "gcc-1-linux.tar.bz2", "gcc-2-linux.tar.bz2",
                             "uploader-linux.tar.gz", "anvil-3.0.0.zip", "unrelated.zip"}) {
        folders.download(name);
    }
    const std::vector<InstalledPlatform> kept{{"acme:anvil", "3.0.0"}};
    std::set<std::string> names;
    for (const fs::path& archive : archivesOnlyUsedBy(folders.directories, "acme:rocket", kept)) {
        names.insert(archive.filename().string());
    }
    // Every version of the platform and its tools go; the uploader stays (the anvil needs it).
    EXPECT_EQ(names, (std::set<std::string>{"rocket-1.9.0.zip", "rocket-1.10.0.zip", "gcc-1-linux.tar.bz2",
                                            "gcc-2-linux.tar.bz2"}));
}

/// Records the commands and replies with canned outputs, in order.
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

Output reply(std::string out) {
    Output output;
    output.out = std::move(out);
    output.exitCode = 0;
    return output;
}

constexpr std::string_view kCoreList = R"j({"platforms": [
  {"id": "arduino:avr", "installed_version": "1.8.6", "latest_version": "1.8.6"},
  {"id": "esp32:esp32", "installed_version": "3.0.0", "latest_version": "3.3.12"},
  {"id": "acme:rocket", "latest_version": "1.0.0"}
]})j";

TEST(BoardPackages, ListsInstalledPlatforms) {
    FakeRunner fake;
    fake.replies = {reply(std::string(kCoreList))};
    const ArduinoCli cli("arduino-cli", testDirectories(), fake.runner());
    const auto platforms = cli.installedPlatforms();
    ASSERT_TRUE(platforms.ok());
    ASSERT_EQ(platforms.value().size(), 2U); // no installed_version: not installed
    EXPECT_EQ(platforms.value()[1].id, "esp32:esp32");
    EXPECT_EQ(platforms.value()[1].version, "3.0.0");
}

TEST(BoardPackages, StatesTellWhatIsInstalledAndWhatToDownload) {
    const Folders folders("emb-packages-states-test");
    FakeRunner fake;
    fake.replies = {reply(std::string(kCoreList))};
    const ArduinoCli cli("arduino-cli", folders.directories, fake.runner());
    const auto states = packageStates(cli);
    ASSERT_TRUE(states.ok());
    ASSERT_EQ(states.value().size(), BoardPackages::builtin().packages().size());
    for (const auto& state : states.value()) {
        if (state.package->id == "arduino-avr") {
            EXPECT_EQ(state.installedVersion, "1.8.6");
            EXPECT_EQ(state.downloadBytes, 0U); // shipped
        } else if (state.package->id == "esp32") {
            EXPECT_EQ(state.installedVersion, "3.0.0");
            // Another version than the pinned one: updating downloads (the estimate: no index here).
            EXPECT_EQ(state.downloadBytes, state.package->downloadBytes);
        } else if (state.package->id == "esp8266") {
            EXPECT_EQ(state.installedVersion, "");
            EXPECT_EQ(state.downloadBytes, state.package->downloadBytes);
            EXPECT_EQ(state.diskBytes, state.package->diskBytes);
        }
    }
}

TEST(BoardPackages, InstallsThePinnedVersion) {
    const Folders folders("emb-packages-install-test");
    FakeRunner fake;
    fake.replies = {reply(R"j({"platforms": []})j"), reply("{}"), reply("{}")};
    const ArduinoCli cli(folders.root / "bin" / "arduino-cli", folders.directories, fake.runner());
    const auto* esp32 = BoardPackages::builtin().find("esp32");
    ASSERT_NE(esp32, nullptr);
    const auto outcome = installBoardPackage(cli, *esp32);
    ASSERT_TRUE(outcome.ok());
    ASSERT_EQ(fake.commands.size(), 3U);
    EXPECT_EQ(fake.commands[0].args.at(1), "list");
    EXPECT_EQ(fake.commands[1].args.at(1), "update-index");
    EXPECT_EQ(fake.commands[2].args.at(2), "esp32:esp32@" + esp32->version);
}

Output stopped() {
    Output output;
    output.exitCode = -1;
    output.cancelled = true;
    return output;
}

// Killed by the 30 minute limit on a slow link: the same clean-up, never "installed" (audit #299).
TEST(BoardPackages, CleansAnInstallThatRanOutOfTime) {
    const Folders folders("emb-packages-timeout-test");
    FakeRunner fake;
    Output late;
    late.exitCode = -1;
    late.timedOut = true;
    fake.replies = {reply(R"j({"platforms": []})j"), reply("{}"), late, reply("{}")};
    const ArduinoCli cli(folders.root / "bin" / "arduino-cli", folders.directories, fake.runner());
    const auto* esp32 = BoardPackages::builtin().find("esp32");
    ASSERT_NE(esp32, nullptr);
    const emboite::process::Canceller canceller;
    const auto outcome = installBoardPackage(cli, *esp32, &canceller);
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().timedOut);
    ASSERT_EQ(fake.commands.size(), 4U);
    EXPECT_EQ(fake.commands[3].args.at(1), "uninstall");
}

// The user cancels a long download: the install ends at once, and a platform that was not there
// before is removed, so what was extracted halfway is never shown as installed.
TEST(BoardPackages, CleansAnInstallTheUserCancelled) {
    const Folders folders("emb-packages-cancel-test");
    FakeRunner fake;
    fake.replies = {reply(R"j({"platforms": []})j"), reply("{}"), stopped(), reply("{}")};
    const ArduinoCli cli(folders.root / "bin" / "arduino-cli", folders.directories, fake.runner());
    const auto* esp32 = BoardPackages::builtin().find("esp32");
    ASSERT_NE(esp32, nullptr);
    const emboite::process::Canceller canceller;
    const auto outcome = installBoardPackage(cli, *esp32, &canceller);
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().cancelled);
    EXPECT_FALSE(outcome.value().success);
    ASSERT_EQ(fake.commands.size(), 4U);
    EXPECT_EQ(fake.commands[2].args.at(1), "install");
    EXPECT_NE(fake.commands[2].canceller, nullptr); // the download can be stopped (the watch relays Cancel)
    EXPECT_TRUE(fake.commands[2].cancellable);
    EXPECT_EQ(fake.commands[3].args.at(1), "uninstall");
    EXPECT_FALSE(fake.commands[3].cancellable); // the clean-up itself is not cancelled
}

TEST(BoardPackages, KeepsTheInstalledVersionWhenTheUserCancelsAnUpdate) {
    const Folders folders("emb-packages-cancel-update-test");
    FakeRunner fake;
    fake.replies = {reply(std::string(kCoreList)), reply("{}"), stopped()};
    const ArduinoCli cli(folders.root / "bin" / "arduino-cli", folders.directories, fake.runner());
    const auto* esp32 = BoardPackages::builtin().find("esp32");
    ASSERT_NE(esp32, nullptr);
    const emboite::process::Canceller canceller;
    const auto outcome = installBoardPackage(cli, *esp32, &canceller);
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().cancelled);
    ASSERT_EQ(fake.commands.size(), 3U); // no uninstall: the old version stays
}

// When arduino-cli cannot say what was installed, a cancelled install removes nothing.
TEST(BoardPackages, RemovesNothingWhenItCannotTellWhatWasInstalled) {
    const Folders folders("emb-packages-cancel-unknown-test");
    FakeRunner fake;
    Output failed;
    failed.exitCode = 1;
    fake.replies = {failed, reply("{}"), stopped()};
    const ArduinoCli cli(folders.root / "bin" / "arduino-cli", folders.directories, fake.runner());
    const auto* esp32 = BoardPackages::builtin().find("esp32");
    ASSERT_NE(esp32, nullptr);
    const emboite::process::Canceller canceller;
    const auto outcome = installBoardPackage(cli, *esp32, &canceller);
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().cancelled);
    EXPECT_EQ(fake.commands.size(), 3U); // list, update-index, install: no uninstall
}

TEST(BoardPackages, RemovesAPackageWithArduinoCli) {
    const Folders folders("emb-packages-remove-test");
    FakeRunner fake;
    fake.replies = {reply(std::string(kCoreList)), reply("{}")};
    const ArduinoCli cli("arduino-cli", folders.directories, fake.runner());
    const auto* esp32 = BoardPackages::builtin().find("esp32");
    ASSERT_NE(esp32, nullptr);
    const auto outcome = removeBoardPackage(cli, *esp32);
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().success);
    ASSERT_EQ(fake.commands.size(), 2U); // the platforms to keep are listed first: one call fewer to fail afterwards
    EXPECT_EQ(fake.commands[0].args.at(1), "list");
    EXPECT_EQ(fake.commands[1].args.at(1), "uninstall");
    EXPECT_EQ(fake.commands[1].args.at(2), "esp32:esp32");
}

TEST(BoardPackages, TheShippedPackageCannotBeRemoved) {
    FakeRunner fake;
    const ArduinoCli cli("arduino-cli", testDirectories(), fake.runner());
    const auto* avr = BoardPackages::builtin().find("arduino-avr");
    ASSERT_NE(avr, nullptr);
    EXPECT_FALSE(removeBoardPackage(cli, *avr).ok());
    EXPECT_TRUE(fake.commands.empty());
}

/// An ESP32 index (every host listed, so that the tests do not depend on the system running them).
void writeEsp32Index(const Folders& folders) {
    Folders::write(folders.directories.data / "package_esp32_index.json", R"j({"packages": [{
      "name": "esp32",
      "platforms": [{"architecture": "esp32", "version": "3.0.0", "archiveFileName": "esp32-3.0.0.zip", "size": "10",
        "toolsDependencies": [{"packager": "esp32", "name": "xtensa", "version": "1"}]}],
      "tools": [{"name": "xtensa", "version": "1", "systems": [
        {"host": "x86_64-pc-linux-gnu", "archiveFileName": "x-linux.tar.gz", "size": "5"},
        {"host": "aarch64-linux-gnu", "archiveFileName": "x-arm.tar.gz", "size": "5"},
        {"host": "x86_64-mingw32", "archiveFileName": "x-win.zip", "size": "5"},
        {"host": "x86_64-apple-darwin", "archiveFileName": "x-mac.tar.gz", "size": "5"},
        {"host": "arm64-apple-darwin", "archiveFileName": "x-mac-arm.tar.gz", "size": "5"}]}]
    }]})j");
}

constexpr std::string_view kEsp32Listed = R"j({"platforms": [
  {"id": "esp32:esp32", "installed_version": "3.0.0", "latest_version": "3.0.0"}]})j";

// Audit #299: arduino-cli lists a core whose install was killed before the tools were extracted.
TEST(BoardPackages, ToolsInstalledTellsAnInterruptedInstall) {
    const Folders folders("emb-packages-tools-test");
    EXPECT_FALSE(toolsInstalled(folders.directories, "acme:rocket", "1.10.0", HostSystem::LinuxX64));
    fs::create_directories(folders.directories.data / "packages/acme/tools/gcc/2"); // an empty folder is not a tool
    Folders::write(folders.directories.data / "packages/acme/tools/uploader/1/bin/up", "x");
    EXPECT_FALSE(toolsInstalled(folders.directories, "acme:rocket", "1.10.0", HostSystem::LinuxX64));
    Folders::write(folders.directories.data / "packages/acme/tools/gcc/2/bin/gcc", "x");
    EXPECT_TRUE(toolsInstalled(folders.directories, "acme:rocket", "1.10.0", HostSystem::LinuxX64));
}

TEST(BoardPackages, ToolsInstalledTrustsWhatTheIndexesDoNotDescribe) {
    const Folders folders("emb-packages-tools-unknown-test");
    EXPECT_TRUE(toolsInstalled(folders.directories, "other:board", "1.0.0", HostSystem::LinuxX64));
    // No build of the uploader for this host: nothing to expect on disk for it.
    EXPECT_TRUE(toolsInstalled(folders.directories, "acme:anvil", "3.0.0", HostSystem::LinuxArm64));
}

TEST(BoardPackages, AnInterruptedInstallIsNotAnInstalledPackage) {
    const Folders folders("emb-packages-interrupted-states-test");
    writeEsp32Index(folders);
    FakeRunner fake;
    fake.replies = {reply(std::string(kEsp32Listed))};
    const ArduinoCli cli("arduino-cli", folders.directories, fake.runner());
    const auto states = packageStates(cli);
    ASSERT_TRUE(states.ok());
    bool found = false;
    for (const auto& state : states.value()) {
        if (state.package->id == "esp32") {
            found = true;
            EXPECT_EQ(state.installedVersion, ""); // listed, but the xtensa tools are missing
        }
    }
    EXPECT_TRUE(found);
}

TEST(BoardPackages, ACompleteInstallIsShownAsInstalled) {
    const Folders folders("emb-packages-complete-states-test");
    writeEsp32Index(folders);
    Folders::write(folders.directories.data / "packages/esp32/tools/xtensa/1/bin/gcc", "x");
    FakeRunner fake;
    fake.replies = {reply(std::string(kEsp32Listed))};
    const ArduinoCli cli("arduino-cli", folders.directories, fake.runner());
    const auto states = packageStates(cli);
    ASSERT_TRUE(states.ok());
    bool found = false;
    for (const auto& state : states.value()) {
        if (state.package->id == "esp32") {
            found = true;
            EXPECT_EQ(state.installedVersion, "3.0.0");
        }
    }
    EXPECT_TRUE(found);
}

TEST(BoardPackages, PlatformIsNotReadyWithoutItsTools) {
    const Folders folders("emb-packages-ready-test");
    writeEsp32Index(folders);
    FakeRunner fake;
    fake.replies = {reply(std::string(kEsp32Listed)), reply(std::string(kEsp32Listed))};
    const ArduinoCli cli("arduino-cli", folders.directories, fake.runner());
    const auto missing = isPlatformReady(cli, "esp32:esp32");
    ASSERT_TRUE(missing.ok());
    EXPECT_FALSE(missing.value());
    Folders::write(folders.directories.data / "packages/esp32/tools/xtensa/1/bin/gcc", "x");
    const auto complete = isPlatformReady(cli, "esp32:esp32");
    ASSERT_TRUE(complete.ok());
    EXPECT_TRUE(complete.value());
}

TEST(BoardPackages, ReadinessOfPlatformsWithoutAnIncompleteInstall) {
    const Folders folders("emb-packages-ready-other-test");
    writeEsp32Index(folders);
    FakeRunner fake;
    const std::string withRocket = R"j({"platforms": [
  {"id": "arduino:avr", "installed_version": "1.8.6"},
  {"id": "acme:rocket", "installed_version": "1.0.0"}
]})j";
    fake.replies = {reply(std::string(kCoreList)), reply(std::string(kCoreList)), reply(withRocket)};
    const ArduinoCli cli("arduino-cli", folders.directories, fake.runner());
    const auto shipped = isPlatformReady(cli, "arduino:avr"); // shipped: trusted as arduino-cli lists it
    ASSERT_TRUE(shipped.ok());
    EXPECT_TRUE(shipped.value());
    const auto absent = isPlatformReady(cli, "esp8266:esp8266"); // not listed
    ASSERT_TRUE(absent.ok());
    EXPECT_FALSE(absent.value());
    const auto unknown = isPlatformReady(cli, "acme:rocket"); // installed, no package describes it: trusted
    ASSERT_TRUE(unknown.ok());
    EXPECT_TRUE(unknown.value());
}

TEST(BoardPackages, InstallingOverAnInterruptedInstallStartsClean) {
    const Folders folders("emb-packages-repair-test");
    writeEsp32Index(folders);
    FakeRunner fake;
    fake.replies = {reply(std::string(kEsp32Listed)), reply("{}"), reply("{}"), reply("{}")};
    const ArduinoCli cli(folders.root / "bin" / "arduino-cli", folders.directories, fake.runner());
    const auto* esp32 = BoardPackages::builtin().find("esp32");
    ASSERT_NE(esp32, nullptr);
    const auto outcome = installBoardPackage(cli, *esp32);
    ASSERT_TRUE(outcome.ok());
    ASSERT_EQ(fake.commands.size(), 4U);
    EXPECT_EQ(fake.commands[1].args.at(1), "uninstall"); // the broken core first
    EXPECT_EQ(fake.commands[2].args.at(1), "update-index");
    EXPECT_EQ(fake.commands[3].args.at(1), "install");
}

// Audit #299: the archives are cleaned from the list taken before the removal, not from a second call.
TEST(BoardPackages, RemovalCleansTheArchivesWithoutAskingTheListAgain) {
    const Folders folders("emb-packages-remove-archives-test");
    for (const char* name : {"rocket-1.10.0.zip", "gcc-2-linux.tar.bz2", "uploader-linux.tar.gz", "anvil-3.0.0.zip"}) {
        folders.download(name);
    }
    emboite::toolchain::BoardPackage rocket;
    rocket.id = "rocket";
    rocket.platform = "acme:rocket";
    FakeRunner fake;
    fake.replies = {reply(R"j({"platforms": [
      {"id": "acme:rocket", "installed_version": "1.10.0"}, {"id": "acme:anvil", "installed_version": "3.0.0"}]})j"),
                    reply("{}")}; // no third reply: a second list call would fail
    const ArduinoCli cli("arduino-cli", folders.directories, fake.runner());
    const auto outcome = removeBoardPackage(cli, rocket);
    ASSERT_TRUE(outcome.ok());
    EXPECT_EQ(fake.commands.size(), 2U);
    EXPECT_TRUE(outcome.value().error.empty());
    const fs::path downloads = folders.directories.downloads / "packages";
    EXPECT_FALSE(fs::exists(downloads / "rocket-1.10.0.zip"));
    EXPECT_FALSE(fs::exists(downloads / "gcc-2-linux.tar.bz2"));
    EXPECT_TRUE(fs::exists(downloads / "uploader-linux.tar.gz")); // the anvil needs it
    EXPECT_TRUE(fs::exists(downloads / "anvil-3.0.0.zip"));
}

TEST(BoardPackages, RemovalSaysWhenTheArchivesCouldNotBeCleaned) {
    const Folders folders("emb-packages-remove-leftovers-test");
    folders.download("rocket-1.10.0.zip");
    emboite::toolchain::BoardPackage rocket;
    rocket.id = "rocket";
    rocket.platform = "acme:rocket";
    Output failed;
    failed.exitCode = 1;
    FakeRunner fake;
    fake.replies = {failed, reply("{}"), failed}; // the list fails before and after the removal
    const ArduinoCli cli("arduino-cli", folders.directories, fake.runner());
    const auto outcome = removeBoardPackage(cli, rocket);
    ASSERT_TRUE(outcome.ok());
    EXPECT_TRUE(outcome.value().success);
    EXPECT_NE(outcome.value().error.find("could not be cleaned"), std::string::npos);
    EXPECT_TRUE(fs::exists(folders.directories.downloads / "packages" / "rocket-1.10.0.zip"));
}

} // namespace
