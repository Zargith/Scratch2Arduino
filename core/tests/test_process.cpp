#include "emboite/process.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>
#include <thread>
#ifndef _WIN32
#include <csignal>
#include <sys/types.h>
#endif

namespace {

using namespace std::chrono_literals;
using emboite::process::Command;

Command helper(std::vector<std::string> args) {
    Command command;
    command.program = std::filesystem::u8path(EMBOITE_PROCESS_HELPER);
    command.args = std::move(args);
    return command;
}

TEST(Process, CapturesStdoutAndExitCode) {
    const auto result = emboite::process::run(helper({"echo", "one", "deux mots", "été"}));
    ASSERT_TRUE(result.ok()) << result.error().detail;
    EXPECT_EQ(result.value().exitCode, 0);
    EXPECT_TRUE(result.value().succeeded());
    std::string out = result.value().out;
    out.erase(std::remove(out.begin(), out.end(), '\r'), out.end());
    EXPECT_EQ(out, "one\ndeux mots\nété\n");
}

TEST(Process, ReportsNonZeroExitCodesAsResults) {
    const auto result = emboite::process::run(helper({"exit", "3"}));
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result.value().exitCode, 3);
    EXPECT_FALSE(result.value().succeeded());
}

TEST(Process, CapturesStderr) {
    const auto result = emboite::process::run(helper({"stderr", "oops"}));
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result.value().err, "oops");
    EXPECT_TRUE(result.value().out.empty());
}

TEST(Process, PassesEnvironmentVariables) {
    Command command = helper({"env", "EMBOITE_TEST_VARIABLE"});
    command.env["EMBOITE_TEST_VARIABLE"] = "valeur";
    const auto result = emboite::process::run(command);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result.value().out, "valeur");
}

TEST(Process, UsesTheWorkingDirectory) {
    Command command = helper({"pwd"});
    command.workingDirectory = std::filesystem::temp_directory_path();
    const auto result = emboite::process::run(command);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(std::filesystem::canonical(std::filesystem::u8path(result.value().out)),
              std::filesystem::canonical(command.workingDirectory));
}

TEST(Process, StopsProgramsThatRunTooLong) {
    Command command = helper({"sleep", "10000"});
    command.timeout = 300ms;
    const auto start = std::chrono::steady_clock::now();
    const auto result = emboite::process::run(command);
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(result.value().timedOut);
    EXPECT_FALSE(result.value().succeeded());
    EXPECT_LT(std::chrono::steady_clock::now() - start, 8s);
}

#ifndef _WIN32
// Audit #294: what a stopped program started (avrdude under arduino-cli) is stopped with it.
TEST(Process, StopsWhatAStoppedProgramStarted) {
    const auto file = std::filesystem::temp_directory_path() / "emb-process-grandchild.pid";
    std::filesystem::remove(file);
    Command command = helper({"spawn", file.u8string(), "30000"});
    command.timeout = 1500ms;
    const auto result = emboite::process::run(command);
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(result.value().timedOut);
    long pid = 0;
    std::ifstream(file) >> pid;
    ASSERT_GT(pid, 0);
    bool gone = false;
    for (int i = 0; i < 50 && !gone; ++i) { // a killed child may stay a zombie for a moment, owned by init
        gone = ::kill(static_cast<pid_t>(pid), 0) != 0;
        if (!gone) {
            std::this_thread::sleep_for(100ms);
        }
    }
    EXPECT_TRUE(gone) << "the grandchild " << pid << " still runs";
    std::filesystem::remove(file);
}
#endif

TEST(Process, StopsProgramsThatCloseTheirOutputsAndKeepRunning) {
    Command command = helper({"quiet-sleep", "10000"});
    command.timeout = 300ms;
    const auto start = std::chrono::steady_clock::now();
    const auto result = emboite::process::run(command);
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(result.value().timedOut);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 8s);
}

// Closing the app stops the programs still running (a long compile) instead of waiting for them (audit #167).
TEST(Process, StartsNoProgramOnceStoppingAll) {
    emboite::process::stopAllPrograms();
    const auto refused = emboite::process::run(helper({"echo", "late"}));
    emboite::process::allowPrograms();
    ASSERT_TRUE(refused.ok());
    EXPECT_TRUE(refused.value().cancelled);
    EXPECT_TRUE(refused.value().out.empty());

    const auto allowed = emboite::process::run(helper({"echo", "again"}));
    ASSERT_TRUE(allowed.ok());
    EXPECT_FALSE(allowed.value().cancelled);
    std::string out = allowed.value().out;
    out.erase(std::remove(out.begin(), out.end(), '\r'), out.end());
    EXPECT_EQ(out, "again\n");
}

/// `args` for the helper, which first creates a file telling that it started.
struct Marked {
    std::filesystem::path file;
    Command command;
};
Marked marked(const std::string& name, std::vector<std::string> args) {
    Marked result;
    result.file = std::filesystem::temp_directory_path() / ("emb_process_" + name + ".started");
    std::error_code ignored;
    std::filesystem::remove(result.file, ignored);
    args.insert(args.begin(), {"mark", result.file.u8string()});
    result.command = helper(std::move(args));
    return result;
}

/// Waits (at most 20 s) for the helper of `program` to have started.
bool started(const Marked& program) {
    const auto giveUp = std::chrono::steady_clock::now() + 20s;
    while (!std::filesystem::exists(program.file)) {
        if (std::chrono::steady_clock::now() > giveUp) {
            return false;
        }
        std::this_thread::sleep_for(10ms);
    }
    return true;
}

/// Runs `program` on a thread, calls stopAllPrograms() once it started and returns what run() gave
/// (once it started, not after a fixed delay: on a slow runner the program may not have started, #202).
emboite::Result<emboite::process::Output> runAndStopAll(const Marked& program) {
    emboite::Result<emboite::process::Output> result = emboite::Error{emboite::ErrorCode::ProcessFailed, "not run"};
    std::thread running([&result, &program] { result = emboite::process::run(program.command); });
    EXPECT_TRUE(started(program));
    emboite::process::stopAllPrograms();
    running.join();
    emboite::process::allowPrograms();
    return result;
}

// Closing the app stops the programs still running (a long compile) instead of waiting for them (audit #167).
TEST(Process, StopsRunningProgramsWhenAskedToStopAll) {
    const auto start = std::chrono::steady_clock::now();
    const auto result = runAndStopAll(marked("stop_all", {"sleep", "10000"}));
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(result.value().cancelled);
    EXPECT_FALSE(result.value().succeeded());
    EXPECT_LT(std::chrono::steady_clock::now() - start, 8s);
}

TEST(Process, StopsProgramsThatClosedTheirOutputsWhenAskedToStopAll) {
    const auto start = std::chrono::steady_clock::now();
    const auto result = runAndStopAll(marked("stop_all_quiet", {"quiet-sleep", "10000"}));
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(result.value().cancelled);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 8s);
}

// An upload or a package install stopped halfway would break the board or the install.
TEST(Process, LetsProgramsThatMustFinishRunWhenAskedToStopAll) {
    Marked program = marked("stop_all_finish", {"sleep", "600"});
    program.command.mustFinish = true;
    const auto result = runAndStopAll(program);
    ASSERT_TRUE(result.ok());
    EXPECT_FALSE(result.value().cancelled);
    EXPECT_TRUE(result.value().succeeded());
}

/// Runs `program` with `canceller` on a thread, cancels once it started and returns what run() gave.
emboite::Result<emboite::process::Output> runAndCancel(Marked program, emboite::process::Canceller& canceller) {
    program.command.canceller = &canceller;
    emboite::Result<emboite::process::Output> result = emboite::Error{emboite::ErrorCode::ProcessFailed, "not run"};
    std::thread running([&result, &program] { result = emboite::process::run(program.command); });
    EXPECT_TRUE(started(program));
    canceller.cancel();
    running.join();
    return result;
}

// Stop in Live mode ends the compile of the firmware instead of waiting for it (audit #181).
TEST(Process, StopsTheProgramsOfACancelledCanceller) {
    emboite::process::Canceller canceller;
    const auto start = std::chrono::steady_clock::now();
    const auto result = runAndCancel(marked("cancel", {"sleep", "10000"}), canceller);
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(result.value().cancelled);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 8s);

    Command later = helper({"echo", "late"});
    later.mustFinish = true; // even an upload does not start once cancelled
    later.canceller = &canceller;
    const auto refused = emboite::process::run(later);
    ASSERT_TRUE(refused.ok());
    EXPECT_TRUE(refused.value().cancelled);
    EXPECT_TRUE(refused.value().out.empty());
}

TEST(Process, StopsProgramsThatClosedTheirOutputsWhenCancelled) {
    emboite::process::Canceller canceller;
    const auto start = std::chrono::steady_clock::now();
    const auto result = runAndCancel(marked("cancel_quiet", {"quiet-sleep", "10000"}), canceller);
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(result.value().cancelled);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 8s);
}

TEST(Process, LetsAStartedProgramThatMustFinishRunWhenCancelled) {
    emboite::process::Canceller canceller;
    Marked program = marked("cancel_finish", {"sleep", "600"});
    program.command.mustFinish = true;
    const auto result = runAndCancel(program, canceller);
    ASSERT_TRUE(result.ok());
    EXPECT_FALSE(result.value().cancelled);
    EXPECT_TRUE(result.value().succeeded());
}

// The user cancels a long install on purpose: its canceller may stop it, though it must finish.
TEST(Process, StopsAProgramThatMustFinishWhenItsCancellerMayCancelIt) {
    emboite::process::Canceller canceller;
    Marked program = marked("cancel_cancellable", {"sleep", "10000"});
    program.command.mustFinish = true;
    program.command.cancellable = true;
    const auto start = std::chrono::steady_clock::now();
    const auto result = runAndCancel(program, canceller);
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(result.value().cancelled);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 8s);
}

// ... but closing the app (stopAllPrograms) still waits for it.
TEST(Process, LetsACancellableProgramThatMustFinishRunWhenAskedToStopAll) {
    emboite::process::Canceller canceller;
    Marked program = marked("stop_all_cancellable", {"sleep", "600"});
    program.command.mustFinish = true;
    program.command.cancellable = true;
    program.command.canceller = &canceller;
    const auto result = runAndStopAll(program);
    ASSERT_TRUE(result.ok());
    EXPECT_FALSE(result.value().cancelled);
    EXPECT_TRUE(result.value().succeeded());
}

// A program failing on its own is not reported as stopped because a canceller was used.
TEST(Process, ReportsAFailureAfterCancelAsAFailure) {
    emboite::process::Canceller canceller;
    Marked program = marked("cancel_fail", {"exit", "3"});
    program.command.mustFinish = true; // not killed by cancel()
    program.command.canceller = &canceller;
    emboite::Result<emboite::process::Output> result = emboite::Error{emboite::ErrorCode::ProcessFailed, "not run"};
    std::thread running([&result, &program] { result = emboite::process::run(program.command); });
    ASSERT_TRUE(started(program));
    canceller.cancel();
    running.join();
    ASSERT_TRUE(result.ok());
    EXPECT_FALSE(result.value().cancelled);
    EXPECT_EQ(result.value().exitCode, 3);
}

TEST(Process, LeavesTheProgramsOfOtherCancellersRunning) {
    emboite::process::Canceller other;
    Marked program = marked("cancel_other", {"sleep", "600"});
    program.command.canceller = &other;
    emboite::Result<emboite::process::Output> result = emboite::Error{emboite::ErrorCode::ProcessFailed, "not run"};
    std::thread running([&result, &program] { result = emboite::process::run(program.command); });
    ASSERT_TRUE(started(program));
    emboite::process::Canceller canceller;
    canceller.cancel();
    running.join();
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(result.value().succeeded());
}

TEST(Process, StillTimesOutProgramsThatClosedTheirOutputs) {
    Command command = helper({"quiet-sleep", "10000"});
    command.timeout = 50ms;
    const auto result = emboite::process::run(command);
    ASSERT_TRUE(result.ok());
    EXPECT_TRUE(result.value().timedOut);
    EXPECT_FALSE(result.value().cancelled);
}

TEST(Process, OverridesInheritedEnvironmentVariables) {
#ifdef _WIN32
    _putenv_s("EMBOITE_TEST_OVERRIDE", "parent");
#else
    setenv("EMBOITE_TEST_OVERRIDE", "parent", 1); // NOLINT(concurrency-mt-unsafe)
#endif
    Command command = helper({"env", "EMBOITE_TEST_OVERRIDE"});
    command.env["EMBOITE_TEST_OVERRIDE"] = "child";
    const auto result = emboite::process::run(command);
    ASSERT_TRUE(result.ok());
    EXPECT_EQ(result.value().out, "child");
    // Variables that are not overridden are still inherited.
    const auto inherited = emboite::process::run(helper({"env", "EMBOITE_TEST_OVERRIDE"}));
    ASSERT_TRUE(inherited.ok());
    EXPECT_EQ(inherited.value().out, "parent");
}

TEST(Process, FailsWhenTheProgramDoesNotExist) {
    Command command;
    command.program = std::filesystem::temp_directory_path() / "emb-no-such-program";
    const auto result = emboite::process::run(command);
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.error().code, emboite::ErrorCode::ProcessFailed);
}

TEST(Process, FindsProgramsInThePath) {
#ifdef _WIN32
    EXPECT_FALSE(emboite::process::findInPath("cmd").empty());
#else
    EXPECT_FALSE(emboite::process::findInPath("sh").empty());
#endif
    EXPECT_TRUE(emboite::process::findInPath("emb-certainly-not-installed").empty());
}

#ifndef _WIN32
TEST(Process, SkipsFilesThatAreNotExecutableInThePath) {
    namespace fs = std::filesystem;
    const fs::path first = fs::temp_directory_path() / "emb-path-first";
    const fs::path second = fs::temp_directory_path() / "emb-path-second";
    fs::create_directories(first);
    fs::create_directories(second);
    for (const fs::path& directory : {first, second}) {
        std::ofstream(directory / "emboite-tool") << "#!/bin/sh\n";
    }
    fs::permissions(first / "emboite-tool", fs::perms::owner_read | fs::perms::owner_write);
    fs::permissions(second / "emboite-tool", fs::perms::owner_all);

    const char* saved = std::getenv("PATH"); // NOLINT(concurrency-mt-unsafe)
    const std::string original = saved != nullptr ? saved : "";
    setenv("PATH", (first.string() + ":" + second.string()).c_str(), 1); // NOLINT(concurrency-mt-unsafe)
    const fs::path found = emboite::process::findInPath("emboite-tool");
    setenv("PATH", original.c_str(), 1); // NOLINT(concurrency-mt-unsafe)
    fs::remove_all(first);
    fs::remove_all(second);
    EXPECT_EQ(found, second / "emboite-tool");
}
#endif

TEST(Process, KnowsTheExecutableDirectory) {
    const auto directory = emboite::process::executableDirectory();
    ASSERT_FALSE(directory.empty());
    EXPECT_TRUE(std::filesystem::is_directory(directory));
}

} // namespace
