#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <filesystem>
#include <string>
#include <string_view>

/// Pure helpers of the bridge, apart so that the tests can call them (audit #197).
namespace s2a::webview::detail {

/// Bytes of a base64 text (a "data:...;base64," prefix is skipped); invalid characters are ignored.
[[nodiscard]] std::string base64Decode(std::string_view text);
/// Base64 text of some bytes (with padding).
[[nodiscard]] std::string base64Encode(std::string_view bytes);
/// An installer of a release of the project: the only files the in-app update downloads.
[[nodiscard]] bool isReleaseInstaller(const std::string& url);
/// A page of the project's repository: the only links the editor may open in the browser.
[[nodiscard]] bool isProjectPage(const std::string& url);

/// A project file: extension .s2a, in any case ("ROBOT.S2A" from an old FAT drive).
[[nodiscard]] bool hasProjectExtension(const std::filesystem::path& path);

/// A .s2a file the page may save to without a dialog: one of the recent projects (`isRecent`),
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

} // namespace s2a::webview::detail
