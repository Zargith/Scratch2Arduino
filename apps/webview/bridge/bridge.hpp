#pragma once

#include "emboite/arduino_cli.hpp"
#include "emboite/i18n.hpp"
#include "emboite/live.hpp"
#include "emboite/serial.hpp"
#include "emboite/simulator.hpp"
#include "emboite/userdata.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <filesystem>
#include <future>
#include <list>
#include <memory>
#include <set>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "host_window.hpp"

namespace emboite::webview {

/// JavaScript functions offered to the frontend (frontend/src/bridge.ts). Slow calls
/// (dialogs, arduino-cli) run on worker threads and resolve their promise when done.
class Bridge {
public:
    Bridge(HostWindow& window, Language language);
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;
    Bridge(Bridge&&) = delete;
    Bridge& operator=(Bridge&&) = delete;
    /// Closes the open file dialogs, stops the programs still running (a compile: uploads and
    /// installs finish) and waits for
    /// the calls to end; the Live outputs are switched off first (audit #167).
    ~Bridge();

    void bind();

    /// Project given to the program (file dropped on its icon, double-clicked .emboite file):
    /// the editor opens it once it has started.
    void setStartupFile(std::filesystem::path path) { startupFile_ = std::move(path); }

    /// A project the system gives to the program while it runs (Finder, macOS): kept like the
    /// start-up one, and the editor is told with the "emb-open-file" event, so that it asks for it
    /// (audit #309). Called on the UI thread.
    void openFileNow(std::filesystem::path path);

private:
    /// What "open" returns to the editor for the project at `path`; adds it to the recent projects.
    /// A project made with a newer version gives {"newer": true, "name": ...} unless `acceptNewer`:
    /// the editor asks the user, then calls emb_open_anyway (audit #188).
    [[nodiscard]] std::string openedJson(const std::filesystem::path& path, Language language, bool acceptNewer = false);

    std::filesystem::path startupFile_;
    /// Runs `work` and resolves the call `id` with its answer, or with a message when it throws, whatever
    /// the exception: one that left a callback or a thread would end the whole program (audit #286).
    template <typename Work> void answer(const std::string& id, Work&& work);
    void resolveUnknown(const std::string& id) noexcept;
    template <typename Work> void async(const std::string& id, Work work);
    /// Binds a call that answers at once; any exception rejects its promise instead of ending the program.
    template <typename Handler> void bindSync(const std::string& name, Handler handler);
    /// Binds a call that uses the board's port (serial monitor, Live start and stop): it runs on
    /// the port thread, one call after the other in the order they were made, off the UI thread.
    template <typename Handler> void bindPortCall(const std::string& name, Handler handler);
    /// Runs the queued port calls; ends once stopping and empty.
    void runPortQueue();
    std::mutex portMutex_;
    std::condition_variable portReady_;
    std::deque<std::function<void()>> portJobs_; ///< Guarded by portMutex_.
    bool portStopping_ = false;                  ///< Guarded by portMutex_.
    std::thread portThread_;

    HostWindow& window_;
    std::atomic<Language> language_; ///< Changed by emb_save_settings while worker threads read it.
    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex mutex_;
    std::list<Worker> workers_; ///< Finished ones are joined when the next call starts.
    std::atomic<bool> updating_{false}; ///< An update is being downloaded: a second one is refused.
    std::atomic<bool> closing_{false}; ///< The app is closing: open dialogs close themselves.
    std::mutex liveMutex_;
    std::unique_ptr<live::Session> live_; ///< Live mode, when started.
    std::string livePort_; ///< Port (or "sim:" / wireless target) of live_, guarded by liveMutex_.
    /// Ports an upload is using, guarded by liveMutex_: Live and the serial monitor answer "port
    /// busy" there until the upload ends, instead of taking the port in the middle of it (#298).
    std::multiset<std::string> uploadPorts_;
    /// Keeps a port in `uploadPorts_` for as long as it lives (an upload, or the flash of the Live
    /// firmware): Live, the monitor and another upload answer "port busy" meanwhile (#298, #362).
    struct PortMark {
        Bridge* bridge = nullptr;
        std::string port;
        PortMark() = default;
        PortMark(const PortMark&) = delete;
        PortMark& operator=(const PortMark&) = delete;
        /// `liveMutex_` held by the caller.
        void claim(Bridge& owner, std::string name) {
            bridge = &owner;
            port = std::move(name);
            owner.uploadPorts_.insert(port);
        }
        ~PortMark() {
            if (bridge != nullptr) {
                const std::lock_guard<std::mutex> lock(bridge->liveMutex_);
                bridge->uploadPorts_.erase(bridge->uploadPorts_.find(port));
            }
        }
    };
    /// Teardown of the last stopped session (outputs off, port closed), guarded by liveMutex_:
    /// whatever needs the port again waits for it (audit #167).
    std::shared_future<void> liveClosing_;
    /// Virtual board of the simulation (Live mode on a "sim:" port), kept after Stop to show it off.
    std::shared_ptr<sim::VirtualBoard> simBoard_; ///< Guarded by liveMutex_.
    std::mutex monitorMutex_;
    std::unique_ptr<serial::Monitor> monitor_; ///< Serial monitor, when open.
    std::mutex monitorStateMutex_;
    std::string monitorState_ = R"({"open":false})"; ///< Last answer of emb_monitor_state, for when a send holds monitorMutex_.
    std::mutex userMutex_;
    userdata::Store user_; ///< Recent projects and autosave (guarded by userMutex_).
    /// Order of the calls that replace the autosave (autosave, clear, save): each call takes a
    /// number when it arrives (in the page's order), and one that finds a later call already applied
    /// is dropped, so a slow worker never brings back an autosave that was cleared (audit #295).
    std::atomic<unsigned long> autosaveTicket_{0};
    unsigned long autosaveApplied_ = 0; ///< Guarded by userMutex_.
    /// The last project found to come from a newer version: the only file emb_open_anyway opens,
    /// so the page cannot make the program read another one (guarded by userMutex_).
    std::filesystem::path newerFile_;
    /// Library manager: one arduino-cli library command at a time; the list of the registry is
    /// downloaded at the first search of the session.
    std::mutex librariesMutex_;
    bool libraryIndexReady_ = false; ///< Guarded by librariesMutex_.
    std::mutex packagesMutex_; ///< One board package installed or removed at a time.
    /// The installs under way or waiting for packagesMutex_, all stopped by emb_board_package_cancel.
    /// Guarded by packageCancelMutex_ (never held while installing).
    std::mutex packageCancelMutex_;
    std::vector<std::shared_ptr<process::Canceller>> packageCancellers_;
    /// Bytes written by the install under way (read by emb_board_package_progress), reset by each install.
    toolchain::InstallProgress packageProgress_;

    /// Frees the board's port for an upload or the Live mode.
    void closeMonitor();
    /// Stops the Live session off the UI thread (liveMutex_ held). Teardowns run one after the other.
    void retireLive();
    /// Waits until the stopped Live sessions have switched off their outputs and closed the port.
    void waitForLiveClosed();
    /// The board on the USB `port`, running the Live firmware: for settings saved on the board.
    /// Stops the Live mode and the serial monitor. When the board does not answer, the firmware is
    /// uploaded only if `mayUploadFirmware` (the user agreed to replace its program, issue #306);
    /// otherwise nothing is uploaded and the result is null.
    [[nodiscard]] std::unique_ptr<serial::SerialPort> openLiveOverUsb(const Board& board, const std::string& port,
                                                                       Language language, bool mayUploadFirmware,
                                                                       PortMark& mark);
    /// Answer of a setup dialog when the board needs the Live firmware and the user was not asked yet.
    [[nodiscard]] static std::string needsFirmwareAnswer(const Board& board, Language language);
};

/// Folder holding index.html of the frontend, or empty when it cannot be found.
[[nodiscard]] std::filesystem::path locateFrontend();

/// The project to open at start-up among the program's arguments (the program name is not one of
/// them): the first that is not an option ("--help", the "-psn_..." that old macOS versions add),
/// as an absolute path. Empty when there is none (audit #309).
[[nodiscard]] std::filesystem::path startupFileFrom(const std::vector<std::filesystem::path>& arguments);

/// The URL of an absolute path written with "/" (what fileUrl does with it, apart from asking the
/// file system for the absolute path): split off so that every platform can test the Windows forms.
[[nodiscard]] std::string fileUrlOfGenericPath(std::string path);

/// file:// URL of a local file; a Windows network path (//server/share/...) gives file://server/share/...
[[nodiscard]] std::string fileUrl(const std::filesystem::path& file);

} // namespace emboite::webview
