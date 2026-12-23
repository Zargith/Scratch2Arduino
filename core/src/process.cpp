#include "emboite/process.hpp"

#include <cstring>
#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <mutex>
#include <map>
#include <utility>
#include <vector>
#include <reproc++/run.hpp>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <cstdint>
#include <unistd.h>
#else
#include <unistd.h>
#endif
#ifndef _WIN32
#include <csignal>
#include <sys/types.h>
#endif

#ifndef _WIN32
extern char** environ; // NOLINT(readability-redundant-declaration): not declared by every libc
#endif

namespace emboite::process {

#ifdef _WIN32
namespace {

/// A variable of the environment, read with the wide API ("C:\Users\André" stays whole); empty when
/// it is not set. _wdupenv_s, not _wgetenv, which MSVC marks as deprecated (an error with /WX).
std::wstring wideEnvironment(const wchar_t* name) {
    wchar_t* value = nullptr;
    std::size_t size = 0;
    if (_wdupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    std::wstring copy(value);
    std::free(value); // NOLINT(cppcoreguidelines-no-malloc): _wdupenv_s allocates with malloc
    return copy;
}

} // namespace
#endif

std::filesystem::path environmentPath(const char* name) {
#ifdef _WIN32
    const std::wstring wide(name, name + std::strlen(name));
    const std::wstring value = wideEnvironment(wide.c_str());
    return value.empty() ? std::filesystem::path{} : std::filesystem::path(value);
#else
    const char* value = std::getenv(name); // NOLINT(concurrency-mt-unsafe): nothing calls setenv
    return value != nullptr && *value != '\0' ? std::filesystem::u8path(value) : std::filesystem::path{};
#endif
}

namespace {

/// Parent environment with `overrides` replacing variables of the same name. reproc's
/// `extend` mode only appends, so a child calling getenv() could still see the old value.
using Environment = std::vector<std::pair<std::string, std::string>>;

Environment mergedEnvironment(const std::map<std::string, std::string>& overrides) {
    Environment result;
    const auto overridden = [&overrides](const std::string& name) {
        for (const auto& [key, value] : overrides) {
#ifdef _WIN32
            // Variable names are case-insensitive on Windows.
            if (key.size() == name.size() &&
                std::equal(key.begin(), key.end(), name.begin(), [](char a, char b) {
                    return std::towupper(static_cast<unsigned char>(a)) == std::towupper(static_cast<unsigned char>(b));
                })) {
                return true;
            }
#else
            if (key == name) {
                return true;
            }
#endif
        }
        return false;
    };
    const auto add = [&](const std::string& entry) {
        const auto equals = entry.find('=', 1); // skips Windows' hidden "=C:=C:\\" entries
        if (equals == std::string::npos) {
            return;
        }
        std::string name = entry.substr(0, equals);
        if (!overridden(name)) {
            result.emplace_back(std::move(name), entry.substr(equals + 1));
        }
    };
#ifdef _WIN32
    if (wchar_t* block = GetEnvironmentStringsW()) {
        for (const wchar_t* entry = block; *entry != L'\0'; entry += std::wcslen(entry) + 1) {
            add(std::filesystem::path(entry).u8string());
        }
        FreeEnvironmentStringsW(block);
    }
#else
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
        add(*entry);
    }
#endif
    result.insert(result.end(), overrides.begin(), overrides.end());
    return result;
}

/// Programs started by run() whose outputs are still read (except those that must finish), with
/// their canceller: stopAllPrograms() and Canceller::cancel() end them from their own thread. A
/// program leaves the map before run() reaps it, so its id is never reused here.
std::mutex runningMutex;
/// A program in runningIds: its canceller, and whether it was killed to stop it.
struct RunningProgram {
    const Canceller* canceller = nullptr;
    bool killed = false;
    bool mustFinish = false; ///< Left alone by stopAllPrograms(): only its canceller stops it.
};
std::map<int, RunningProgram> runningIds; // guarded by runningMutex
bool stoppingAll = false;                    // guarded by runningMutex

bool isStoppingAll() {
    const std::lock_guard<std::mutex> lock(runningMutex);
    return stoppingAll;
}

/// stopAllPrograms() or the command's canceller asks it to stop.
bool isStopped(const Command& command) {
    return (command.canceller != nullptr && command.canceller->cancelled()) ||
           (!command.mustFinish && isStoppingAll());
}

// The tools started by arduino-cli (avrdude, esptool, the compilers) are its children: stopping only
// arduino-cli leaves them running, an avrdude keeping the serial port (audit #294). The programs
// of a stopped command are therefore ended with it.
#ifdef _WIN32
std::mutex jobsMutex;
std::map<int, HANDLE> jobs; // one job per running program, guarded by jobsMutex

/// Puts the program in a job: TerminateJobObject then ends it with everything it started.
void attachTree(int id) {
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job == nullptr) {
        return;
    }
    HANDLE handle = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, static_cast<DWORD>(id));
    const bool assigned = handle != nullptr && AssignProcessToJobObject(job, handle) != FALSE;
    if (handle != nullptr) {
        CloseHandle(handle);
    }
    if (!assigned) {
        CloseHandle(job);
        return;
    }
    const std::lock_guard<std::mutex> lock(jobsMutex);
    jobs[id] = job;
}

void detachTree(int id) {
    const std::lock_guard<std::mutex> lock(jobsMutex);
    if (const auto found = jobs.find(id); found != jobs.end()) {
        CloseHandle(found->second); // no kill-on-close: a program that ended on its own leaves what it started
        jobs.erase(found);
    }
}

/// Ends what the program started (and the program itself, in its job).
void killDescendants(int id) {
    const std::lock_guard<std::mutex> lock(jobsMutex);
    if (const auto found = jobs.find(id); found != jobs.end()) {
        (void)TerminateJobObject(found->second, 1);
    }
}
#else
void attachTree(int /*id*/) {}
void detachTree(int /*id*/) {}

/// Ends every process that descends from `root` (SIGKILL, deepest first). Taken from one snapshot of
/// the process table: a child that appears meanwhile escapes, which a hung tool does not do.
void killDescendants(int root) {
    // Stopped first: it cannot start another program (a retry) between the snapshot and the kills.
    (void)::kill(static_cast<pid_t>(root), SIGSTOP);
    std::map<pid_t, std::vector<pid_t>> children;
    Command ps;
    ps.program = "/bin/ps"; // the same path on Linux and macOS
    ps.args = {"-A", "-o", "pid=", "-o", "ppid="};
    ps.timeout = std::chrono::seconds(5);
    ps.mustFinish = true; // not stopped by stopAllPrograms() itself
    if (const auto table = run(ps); table.ok()) {
        std::istringstream lines(table.value().out);
        long pid = 0;
        long parent = 0;
        while (lines >> pid >> parent) {
            children[static_cast<pid_t>(parent)].push_back(static_cast<pid_t>(pid));
        }
    }
    std::vector<pid_t> order{static_cast<pid_t>(root)};
    for (std::size_t next = 0; next < order.size(); ++next) {
        if (const auto found = children.find(order[next]); found != children.end()) {
            order.insert(order.end(), found->second.begin(), found->second.end());
        }
    }
    for (std::size_t index = order.size(); index-- > 1;) { // not the root itself
        (void)::kill(order[index], SIGKILL);
    }
}
#endif

void killProgram(int id) {
    killDescendants(id);
#ifdef _WIN32
    if (HANDLE handle = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(id))) {
        (void)TerminateProcess(handle, 1);
        CloseHandle(handle);
    }
#else
    (void)::kill(static_cast<pid_t>(id), SIGKILL);
#endif
}

/// Releases the job of a program when run() ends.
struct TreeGuard {
    int id = -1;
    TreeGuard() = default;
    TreeGuard(const TreeGuard&) = delete;
    TreeGuard& operator=(const TreeGuard&) = delete;
    ~TreeGuard() {
        if (id >= 0) {
            detachTree(id);
        }
    }
};

/// Keeps a started program in runningIds while its outputs are read.
class RunningEntry {
public:
    RunningEntry(const Canceller* canceller, bool mustFinish) : canceller_(canceller), mustFinish_(mustFinish) {}
    /// False when stopAllPrograms() or the canceller was called: the program must not run.
    bool add(int id) {
        const std::lock_guard<std::mutex> lock(runningMutex);
        // The canceller sets its flag before taking the lock: either it is seen here, or
        // cancel() finds the program in the map.
        if (stopped()) {
            return false;
        }
        id_ = id;
        runningIds.emplace(id, RunningProgram{canceller_, false, mustFinish_});
        return true;
    }
    /// Removes the program; true when stopAllPrograms() or the canceller killed it (a program
    /// that failed on its own meanwhile is not reported as stopped).
    bool remove() {
        const std::lock_guard<std::mutex> lock(runningMutex);
        if (id_ < 0) {
            return killed_;
        }
        const auto found = runningIds.find(id_);
        if (found != runningIds.end()) {
            killed_ = found->second.killed;
            runningIds.erase(found);
        }
        id_ = -1;
        return killed_;
    }
    RunningEntry(const RunningEntry&) = delete;
    RunningEntry& operator=(const RunningEntry&) = delete;
    RunningEntry(RunningEntry&&) = delete;
    RunningEntry& operator=(RunningEntry&&) = delete;
    ~RunningEntry() { (void)remove(); }

private:
    /// runningMutex held.
    [[nodiscard]] bool stopped() const {
        return (stoppingAll && !mustFinish_) || (canceller_ != nullptr && canceller_->cancelled());
    }

    const Canceller* canceller_;
    bool mustFinish_;
    int id_ = -1;
    bool killed_ = false;
};

/// How often a program that closed its outputs is checked for stopAllPrograms().
constexpr std::chrono::milliseconds kStopCheckInterval{100};

} // namespace

void stopAllPrograms() {
    std::vector<int> toKill;
    {
        const std::lock_guard<std::mutex> lock(runningMutex);
        stoppingAll = true;
        for (auto& [id, program] : runningIds) {
            if (!program.mustFinish) {
                program.killed = true;
                toKill.push_back(id);
            }
        }
    }
    // Outside the lock: finding the descendants runs `ps`, which can be slow.
    for (const int id : toKill) {
        killProgram(id);
    }
}

void Canceller::cancel() {
    cancelled_ = true;
    std::vector<int> toKill;
    {
        const std::lock_guard<std::mutex> lock(runningMutex);
        for (auto& [id, program] : runningIds) {
            if (program.canceller == this) {
                program.killed = true;
                toKill.push_back(id);
            }
        }
    }
    for (const int id : toKill) {
        killProgram(id);
    }
}

void allowPrograms() {
    const std::lock_guard<std::mutex> lock(runningMutex);
    stoppingAll = false;
}

Result<Output> run(const Command& command) {
    std::vector<std::string> arguments;
    arguments.reserve(command.args.size() + 1);
    arguments.push_back(command.program.u8string());
    arguments.insert(arguments.end(), command.args.begin(), command.args.end());

    reproc::options options;
    const Environment environment = mergedEnvironment(command.env);
    options.env.behavior = reproc::env::empty;
    options.env.extra = reproc::env(environment);
    const std::string workingDirectory = command.workingDirectory.u8string();
    if (!workingDirectory.empty()) {
        options.working_directory = workingDirectory.c_str();
    }
    if (command.timeout.count() > 0) {
        options.deadline = reproc::milliseconds(command.timeout.count());
    }
    // Capture both output streams; no input, so a tool can never block waiting for the keyboard.
    options.redirect.in.type = reproc::redirect::discard;
    options.redirect.out.type = reproc::redirect::pipe;
    options.redirect.err.type = reproc::redirect::pipe;
    // When the deadline is reached (or on early return): ask politely, then force.
#ifdef _WIN32
    // terminate sends CTRL-BREAK, which fails when the applications (GUI programs) have no
    // console, and reproc then stops the sequence: kill directly.
    options.stop = {{reproc::stop::wait, reproc::milliseconds(0)}, {reproc::stop::kill, reproc::milliseconds(2000)}};
#else
    options.stop = {{reproc::stop::wait, reproc::milliseconds(0)},
                    {reproc::stop::terminate, reproc::milliseconds(2000)},
                    {reproc::stop::kill, reproc::milliseconds(2000)}};
#endif

    Output output;
    reproc::process process;
    // Followed (and so stoppable) unless it must finish; one that must finish is followed too when
    // its canceller may stop it.
    const bool stoppable = !command.mustFinish || (command.cancellable && command.canceller != nullptr);
    // A cancelled caller wants nothing more to start, not even a program that must finish.
    if ((!command.mustFinish && isStoppingAll()) || (command.canceller != nullptr && command.canceller->cancelled())) {
        output.cancelled = true;
        return output;
    }
    const auto deadline = std::chrono::steady_clock::now() + command.timeout; // as reproc counts it
    std::error_code error = process.start(arguments, options);
    if (error) {
        return Error{ErrorCode::ProcessFailed,
                     "cannot start " + command.program.u8string() + ": " + error.message()};
    }
    RunningEntry running(command.canceller, command.mustFinish);
    TreeGuard tree;
    const auto pidResult = process.pid();
    const int id = pidResult.first;
    const std::error_code idError = pidResult.second;
    if (!idError) {
        tree.id = id;
        attachTree(id);
    }
    // What the program started goes with it when it is stopped (audit #294); the program itself is
    // killed at once (a stopped one would not act on the polite request of process.stop).
    const auto stopProgram = [&]() {
        if (!idError) {
            killProgram(id);
        }
        (void)process.stop(options.stop);
    };
    if (stoppable) {
        if (idError) {
            (void)process.stop(options.stop);
            return Error{ErrorCode::ProcessFailed,
                         "cannot follow " + command.program.u8string() + ": " + idError.message()};
        }
        if (!running.add(id)) { // stopAllPrograms() was called while it started
            stopProgram();
            output.cancelled = true;
            return output;
        }
    }
    reproc::sink::string outSink(output.out);
    reproc::sink::string errSink(output.err);
    error = reproc::drain(process, outSink, errSink);
    const bool stopped = running.remove();
    if (error == std::errc::timed_out) {
        output.timedOut = true;
    } else if (error && !stopped) {
        stopProgram();
        return Error{ErrorCode::ProcessFailed,
                     "error while running " + command.program.u8string() + ": " + error.message()};
    }
    if (output.timedOut) {
        stopProgram();
        return output;
    }
    // A tool can close its outputs and keep running: the deadline and stopAllPrograms() still
    // apply. Waiting in short steps lets this thread stop it (no other thread touches `process`).
    for (;;) {
        auto step = kStopCheckInterval;
        if (command.timeout.count() > 0) {
            const auto left =
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
            if (left.count() <= 0) {
                stopProgram();
                output.timedOut = true;
                return output;
            }
            step = (std::min)(step, left);
        }
        const auto [status, waitError] = process.wait(reproc::milliseconds(step.count()));
        if (!waitError) {
            output.exitCode = status;
            // Killed by stopAllPrograms() or the canceller rather than ended on its own.
            output.cancelled = stopped && status != 0;
            return output;
        }
        if (waitError != std::errc::timed_out) {
            stopProgram();
            return Error{ErrorCode::ProcessFailed,
                         "cannot wait for " + command.program.u8string() + ": " + waitError.message()};
        }
        if (stoppable && isStopped(command)) {
            stopProgram();
            output.cancelled = true;
            return output;
        }
    }
}

Runner systemRunner() {
    return [](const Command& command) { return run(command); };
}

std::filesystem::path findInPath(const std::string& name) {
#ifdef _WIN32
    // Wide API: the narrow one uses the ANSI code page ("C:\Users\André" would be garbled).
    const std::wstring path = wideEnvironment(L"PATH");
    if (path.empty()) {
        return {};
    }
    constexpr wchar_t kSeparator = L';';
    // Only real executables: CreateProcessW cannot start .cmd/.bat scripts without a shell.
    const std::vector<std::string> suffixes{".exe", ".com"};
    std::wstringstream entries(path);
    std::wstring directory;
#else
    const char* path = std::getenv("PATH"); // NOLINT(concurrency-mt-unsafe)
    if (path == nullptr) {
        return {};
    }
    constexpr char kSeparator = ':';
    const std::vector<std::string> suffixes{""};
    std::stringstream entries(path);
    std::string directory;
#endif
    while (std::getline(entries, directory, kSeparator)) {
        if (directory.empty()) {
            continue;
        }
        for (const auto& suffix : suffixes) {
            const std::filesystem::path candidate = std::filesystem::path(directory) / std::filesystem::u8path(name + suffix);
            std::error_code error;
            if (!std::filesystem::is_regular_file(candidate, error)) {
                continue;
            }
#ifndef _WIN32
            if (::access(candidate.c_str(), X_OK) != 0) {
                continue; // a later directory may hold a runnable one
            }
#endif
            return candidate;
        }
    }
    return {};
}

std::filesystem::path executableDirectory() {
#ifdef _WIN32
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return {};
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    return std::filesystem::path(buffer).parent_path();
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
        return {};
    }
    std::error_code error;
    const auto resolved = std::filesystem::canonical(buffer.c_str(), error);
    return error ? std::filesystem::path{} : resolved.parent_path();
#else
    std::error_code error;
    const auto resolved = std::filesystem::read_symlink("/proc/self/exe", error);
    return error ? std::filesystem::path{} : resolved.parent_path();
#endif
}

} // namespace emboite::process
