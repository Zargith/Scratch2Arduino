#pragma once

#include "emboite/result.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace emboite::process {

/// Path held by the environment variable `name`, or empty. Read in UTF-16 on Windows: getenv gives
/// the ANSI code page, which spoils a user name with an accent (audit #187).
[[nodiscard]] std::filesystem::path environmentPath(const char* name);

/// Stops, from another thread, the programs run() started with it (Stop in Live mode while the
/// firmware compiles, audit #181). Must outlive the run() calls that use it. One use only: once
/// cancelled it stays so. Only the program itself is stopped: the compilers arduino-cli started
/// end on their own a moment later.
class Canceller {
public:
    /// Ends the programs of this canceller that are still running (except those with `mustFinish`
    /// that are not `cancellable`)
    /// and makes run() start none of them any more, `mustFinish` ones included. Thread-safe.
    void cancel();
    [[nodiscard]] bool cancelled() const noexcept { return cancelled_.load(); }

private:
    std::atomic<bool> cancelled_{false};
};

/// An external program to run (arduino-cli, ...).
struct Command {
    std::filesystem::path program;
    std::vector<std::string> args;
    /// Added to (or overriding) the parent environment.
    std::map<std::string, std::string> env;
    /// Empty: the current directory.
    std::filesystem::path workingDirectory;
    /// 0: no limit. The program is stopped when the limit is reached.
    std::chrono::milliseconds timeout{0};
    /// Left running by stopAllPrograms(): stopping it halfway would break something (an upload,
    /// a board package or library install).
    bool mustFinish = false;
    /// Optional: lets another thread stop this program (see Canceller).
    const Canceller* canceller = nullptr;
    /// A `mustFinish` program that its canceller may still stop: the user cancels a long install
    /// on purpose. stopAllPrograms() (the app closing) still leaves it alone.
    bool cancellable = false;
};

struct Output {
    int exitCode = -1;
    std::string out; ///< Everything written to stdout.
    std::string err; ///< Everything written to stderr.
    bool timedOut = false;
    /// Stopped by stopAllPrograms() (the app is closing) or by its Canceller, or never started for that reason.
    bool cancelled = false;

    [[nodiscard]] bool succeeded() const noexcept { return !timedOut && !cancelled && exitCode == 0; }
};

/// Runs a program and waits for it. Fails only when the program cannot be started; a program
/// that runs and fails is a successful Result with a non-zero exit code.
[[nodiscard]] Result<Output> run(const Command& command);

/// Stops the programs started by run() that are still running (except those with `mustFinish`),
/// and makes run() start none of them until allowPrograms(): closing the app does not wait for a
/// long compile (audit #167). Their run() returns an Output with `cancelled` set. Only the program
/// itself is stopped: the compilers arduino-cli started end on their own a moment later.
/// Safe to call from any thread.
void stopAllPrograms();

/// Lets run() start programs again after stopAllPrograms().
void allowPrograms();

/// Something that runs commands. Production code uses run(); tests inject fakes.
using Runner = std::function<Result<Output>(const Command&)>;

/// The real runner (process::run).
[[nodiscard]] Runner systemRunner();

/// Looks for an executable in the PATH ("arduino-cli" finds "arduino-cli.exe" on Windows).
[[nodiscard]] std::filesystem::path findInPath(const std::string& name);

/// Directory containing the running executable (empty if unknown).
[[nodiscard]] std::filesystem::path executableDirectory();

} // namespace emboite::process
