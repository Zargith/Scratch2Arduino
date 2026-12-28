#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

/// Pure helpers of the bridge, apart so that the tests can call them (audit #197).
namespace emboite::webview::detail {

/// Bytes of a base64 text (a "data:...;base64," prefix is skipped); invalid characters are ignored.
[[nodiscard]] std::string base64Decode(std::string_view text);
/// Base64 text of some bytes (with padding).
[[nodiscard]] std::string base64Encode(std::string_view bytes);
/// An installer of a release of the project: the only files the in-app update downloads.
[[nodiscard]] bool isReleaseInstaller(const std::string& url);
/// True when the installer's URL names a release (".../download/v1.3.4/...") strictly newer than
/// major.minor.patch: an older release, perhaps a vulnerable one, is never installed (audit #308).
[[nodiscard]] bool isNewerRelease(const std::string& url, int major, int minor, int patch);
/// True when `path` was last written more than `age` ago: the folders of an update still being
/// downloaded, perhaps by another instance, are left alone.
[[nodiscard]] bool isOlderThan(const std::filesystem::path& path, std::chrono::hours age);
/// Checks `installer` against the SHA256SUMS file `sumsFile` (entry `fileName`); a refused installer is
/// deleted. Done again just before the launch, with the files held, to shorten the swap window (#308).
[[nodiscard]] bool verifyInstaller(const std::filesystem::path& installer, const std::filesystem::path& sumsFile,
                                   const std::string& fileName);
/// Fetches `url` into `target` and answers whether the file is acceptable (`accept` looks at it).
using Downloader = std::function<bool(const std::string& url, const std::filesystem::path& target,
                                      bool (*accept)(const std::filesystem::path&))>;
/// Starts the downloaded installer; false when it could not be started.
using InstallerStarter = std::function<bool(const std::filesystem::path& installer)>;

/// True when `file` holds a Windows program (starts with "MZ"), not an HTML error page.
[[nodiscard]] bool isProgramFile(const std::filesystem::path& file);
/// A SHA256SUMS.txt: a small file (a few lines), not an error page or something else.
[[nodiscard]] bool smallFile(const std::filesystem::path& file);

/// Downloads the installer at `url` into `folder` and checks it against the SHA256SUMS.txt of the same
/// release (audit #174): a truncated, cached or swapped file is deleted and never started. True when the
/// verified installer was started.
[[nodiscard]] bool installVerifiedUpdate(const std::string& url, const std::filesystem::path& folder,
                                         const Downloader& download, const InstallerStarter& start);

/// A page of the project's repository: the only links the editor may open in the browser.
[[nodiscard]] bool isProjectPage(const std::string& url);

/// A project file: extension .emboite, in any case ("ROBOT.EMBOITE" from an old FAT drive).
/// A .s2a file (before 2.0) opens like the others, but is not one: it is saved as a new .emboite file.
[[nodiscard]] bool hasProjectExtension(const std::filesystem::path& path);

/// An .emboite file the page may save to without a dialog: one of the recent projects (`isRecent`),
/// which it opened or saved before (audit #177: the page never picks any other file to write).
/// The path must be absolute, without "." or ".." (the recent list compares paths as text, while
/// "link/.." leads elsewhere once the system follows the link).
[[nodiscard]] bool isSavableWithoutAsking(const std::filesystem::path& path, bool isRecent);

/// Ends the program when it lives longer than `limit` (audit #307): the app closing waits for its workers,
/// and some cannot be cancelled (a download, a Wi-Fi setup, a Bluetooth search); the window is already
/// gone, so the process must not stay behind holding the "running" mutex and the serial port. Destroying
/// it first (the normal end) cancels the countdown. The user's data is written as it changes (autosave).
class ShutdownWatchdog {
public:
    ShutdownWatchdog(std::chrono::milliseconds limit, std::function<void()> expired);
    ~ShutdownWatchdog();
    ShutdownWatchdog(const ShutdownWatchdog&) = delete;
    ShutdownWatchdog& operator=(const ShutdownWatchdog&) = delete;

private:
    std::mutex mutex_;
    std::condition_variable cancelled_;
    bool done_ = false;
    std::thread thread_;
};

/// How long a native dialog is waited for between two looks at the "app closing" flag (ms).
constexpr int kDialogCheckMs = 100;

/// Waits until the user answers a native dialog (pfd), or closes it once `closing` is set: the
/// app then exits without waiting for an open file dialog (audit #167). The kill is repeated until
/// the dialog is gone (on Windows it misses a dialog whose window is not shown yet), since a pfd
/// dialog waits for its end when destroyed. True when answered; an answer given while the app
/// closes is ignored.
template <typename Dialog> [[nodiscard]] bool waitForAnswer(const Dialog& dialog, const std::atomic<bool>& closing) {
    while (!dialog.ready(kDialogCheckMs)) {
        if (closing.load()) {
            (void)dialog.kill();
        }
    }
    return !closing.load();
}

} // namespace emboite::webview::detail
