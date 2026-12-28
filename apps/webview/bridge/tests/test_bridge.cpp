// Tests of the JavaScript <-> C++ bridge without a webview (audit #197): a fake window records the
// bound functions, calls them as the editor would and waits for their answer.
#include "bridge.hpp"
#include "bridge_helpers.hpp"

#include "emboite/integrity.hpp"
#include "emboite/process.hpp"
#include "emboite/userdata.hpp"
#include "emboite/version.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <regex>
#include <set>
#include <string>
#include <thread>

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using emboite::webview::HostWindow;

/// The answer to a call: fulfilled (ok) or rejected, with its JSON text.
struct Answer {
    bool ok = false;
    std::string result;
};

/// Makes a stand-in file "the arduino-cli program" for a test, then puts the old setting back: calls that
/// refuse before running any tool then need no real tool.
class ArduinoCliStandIn {
public:
    explicit ArduinoCliStandIn(const fs::path& file) {
        std::ofstream(file) << "not a program";
        old_ = emboite::process::environmentPath("EMBOITE_ARDUINO_CLI").u8string(); // getenv warns on Windows
        set(file.u8string());
    }
    ~ArduinoCliStandIn() { set(old_); }
    ArduinoCliStandIn(const ArduinoCliStandIn&) = delete;
    ArduinoCliStandIn& operator=(const ArduinoCliStandIn&) = delete;

private:
    static void set(const std::string& value) {
#ifdef _WIN32
        _putenv_s("EMBOITE_ARDUINO_CLI", value.c_str()); // an empty value removes it
#elif defined(__APPLE__) || defined(__linux__)
        if (value.empty()) {
            unsetenv("EMBOITE_ARDUINO_CLI"); // NOLINT(concurrency-mt-unsafe): no other thread reads it
        } else {
            setenv("EMBOITE_ARDUINO_CLI", value.c_str(), 1); // NOLINT(concurrency-mt-unsafe)
        }
#endif
    }
    std::string old_;
};

class FakeWindow final : public HostWindow {
public:
    void bind(const std::string& name, Callback callback) override {
        const std::lock_guard<std::mutex> lock(mutex_);
        bound_[name] = std::move(callback);
    }
    void resolve(const std::string& id, bool ok, const std::string& result) override {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            answers_[id] = Answer{ok, result};
        }
        answered_.notify_all();
    }
    void setTitle(const std::string& title) override {
        const std::lock_guard<std::mutex> lock(mutex_);
        title_ = title;
    }
    void dispatch(std::function<void()> work) override { work(); }
    void eval(const std::string& code) override {
        const std::lock_guard<std::mutex> lock(mutex_);
        evaluated_.push_back(code);
    }
    void terminate() override {}

    [[nodiscard]] std::vector<std::string> evaluated() const {
        const std::lock_guard<std::mutex> lock(mutex_);
        return evaluated_;
    }

    [[nodiscard]] std::set<std::string> names() const {
        const std::lock_guard<std::mutex> lock(mutex_);
        std::set<std::string> result;
        for (const auto& entry : bound_) {
            result.insert(entry.first);
        }
        return result;
    }
    [[nodiscard]] std::string title() const {
        const std::lock_guard<std::mutex> lock(mutex_);
        return title_;
    }

    /// Calls `name` with the JSON array `arguments`, as the editor does, and waits for the answer.
    Answer call(const std::string& name, const Json& arguments) { return callRaw(name, arguments.dump()); }

    /// Starts `name` as the editor does and returns at once; `answered(id)` tells when it has been answered.
    std::string start(const std::string& name, const Json& arguments) {
        Callback callback;
        std::string id;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            callback = bound_.at(name);
            id = std::to_string(++nextId_);
        }
        callback(id, arguments.dump());
        return id;
    }
    [[nodiscard]] bool answered(const std::string& id) const {
        const std::lock_guard<std::mutex> lock(mutex_);
        return answers_.count(id) != 0;
    }

    /// Calls `name` with the text `request` as it is (even when it is not JSON), and waits for the answer.
    Answer callRaw(const std::string& name, const std::string& request) {
        Callback callback;
        std::string id;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto found = bound_.find(name);
            if (found == bound_.end()) {
                ADD_FAILURE() << name << " is not bound";
                return {};
            }
            callback = found->second;
            id = std::to_string(++nextId_);
        }
        callback(id, request);
        std::unique_lock<std::mutex> lock(mutex_);
        if (!answered_.wait_for(lock, std::chrono::seconds(10), [&] { return answers_.count(id) != 0; })) {
            ADD_FAILURE() << name << " never answered";
            return {};
        }
        return answers_[id];
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable answered_;
    std::map<std::string, Callback> bound_;
    std::map<std::string, Answer> answers_;
    std::string title_;
    std::vector<std::string> evaluated_;
    int nextId_ = 0;
};

/// Settings, recent projects and autosave in a folder of the test, never the user's.
class BridgeTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Unique per process and test: ctest runs the tests side by side.
        userDir_ = fs::temp_directory_path() / ("emb-bridge-test-" + std::to_string(std::random_device{}()) + "-" +
                                                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(userDir_);
#ifdef _WIN32
        _putenv_s("EMBOITE_USER_DIR", userDir_.u8string().c_str());
#else
        setenv("EMBOITE_USER_DIR", userDir_.u8string().c_str(), 1); // NOLINT(concurrency-mt-unsafe): before the bridge's threads
#endif
        bridge_.emplace(window_, emboite::Language::English);
        bridge_->bind();
    }
    void TearDown() override {
        bridge_.reset(); // joins the worker threads before the folder goes
        std::error_code ignored;
        fs::remove_all(userDir_, ignored);
    }

    static Json blinkProject() {
        std::ifstream in(fs::path(EMBOITE_EXAMPLES_DIR) / "blink" / "project.json");
        return Json::parse(in);
    }

    FakeWindow window_;
    std::optional<emboite::webview::Bridge> bridge_;
    fs::path userDir_;
};

/// Every emb_... function that frontend/src/bridge.ts calls.
std::set<std::string> frontendFunctions() {
    std::ifstream in(EMBOITE_FRONTEND_BRIDGE_TS);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::set<std::string> names;
    const std::regex pattern(R"(\b(emb_[a-z0-9_]+)\b)");
    for (auto it = std::sregex_iterator(text.begin(), text.end(), pattern); it != std::sregex_iterator(); ++it) {
        names.insert((*it)[1].str());
    }
    return names;
}

// The contract between the editor and the program: a function the editor calls but the program
// does not offer would only fail on a user's computer.
TEST_F(BridgeTest, OffersEveryFunctionTheEditorCalls) {
    const std::set<std::string> called = frontendFunctions();
    ASSERT_GT(called.size(), 40U) << "frontend/src/bridge.ts not found or changed shape";
    const std::set<std::string> bound = window_.names();
    for (const std::string& name : called) {
        EXPECT_EQ(bound.count(name), 1U) << name << " is called by the editor but not bound";
    }
    for (const std::string& name : bound) {
        EXPECT_EQ(called.count(name), 1U) << name << " is bound but the editor never calls it";
    }
}

#ifndef _WIN32
// Audit #326: closing the app while a call is still running waits for it, answers it, and ends.
TEST_F(BridgeTest, DestructionWaitsForASlowWorkerAndAnswersIt) {
    const fs::path fake = userDir_ / "slow-arduino-cli";
    {
        std::ofstream script(fake);
        script << "#!/bin/sh\ntouch '" << (userDir_ / "cli-started").string() << "'\nsleep 2\necho '[]'\n";
    }
    fs::permissions(fake, fs::perms::owner_all);
    setenv("EMBOITE_ARDUINO_CLI", fake.u8string().c_str(), 1); // NOLINT(concurrency-mt-unsafe): no other thread of the test calls getenv now
    const std::string id = window_.start("emb_ports", Json::array());
    // The call runs the fake tool (so the variable was honoured) before the app closes.
    for (int waited = 0; waited < 200 && !fs::exists(userDir_ / "cli-started"); ++waited) {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    ASSERT_TRUE(fs::exists(userDir_ / "cli-started")) << "the worker never ran the tool";
    ASSERT_FALSE(window_.answered(id)) << "answered before the tool ended: not a slow worker";
    const auto begin = std::chrono::steady_clock::now();
    bridge_.reset();
    const auto waited = std::chrono::steady_clock::now() - begin;
    unsetenv("EMBOITE_ARDUINO_CLI"); // NOLINT(concurrency-mt-unsafe)
    EXPECT_TRUE(window_.answered(id)) << "a call left without an answer when the app closed";
    EXPECT_LT(waited, std::chrono::seconds(20));
}
#endif

// Audit #326: a request the program cannot read is answered (never thrown, never left waiting).
// Only a broken request: an empty argument list would open dialogs or start the board tools.
TEST_F(BridgeTest, AnswersEveryCallWhoseRequestIsNotJson) {
    // emb_ports reads nothing from the request and runs arduino-cli at once: tested on real computers.
    const std::set<std::string> runTheBoardTools = {"emb_ports"};
    for (const std::string& name : window_.names()) {
        if (runTheBoardTools.count(name) != 0) {
            continue;
        }
        SCOPED_TRACE(name);
        const Answer answer = window_.callRaw(name, "");
        if (answer.ok) {
            continue; // a call that needs no argument
        }
        ASSERT_FALSE(answer.result.empty());
        const Json message = Json::parse(answer.result, nullptr, false);
        ASSERT_FALSE(message.is_discarded()) << answer.result;
        EXPECT_TRUE(message.is_string() && !message.get<std::string>().empty()) << answer.result;
    }
}

// Cancel with no install under way is harmless (the button can be pressed as the install ends).
TEST_F(BridgeTest, CancelsNothingWhenNoBoardPackageIsBeingInstalled) {
    const Answer answer = window_.call("emb_board_package_cancel", Json::array());
    EXPECT_TRUE(answer.ok) << answer.result;
}

TEST_F(BridgeTest, SaysHelloWithItsVersion) {
    const Answer answer = window_.call("emb_hello", Json::array());
    ASSERT_TRUE(answer.ok) << answer.result;
    const Json hello = Json::parse(answer.result);
    EXPECT_EQ(hello["version"], emboite::version::kString);
    EXPECT_EQ(hello["language"], "en");
    EXPECT_FALSE(hello["system"].get<std::string>().empty());
}

TEST_F(BridgeTest, SetsTheWindowTitle) {
    EXPECT_TRUE(window_.call("emb_set_title", Json::array({"Robot - Emboîte"})).ok);
    EXPECT_EQ(window_.title(), "Robot - Emboîte");
}

TEST_F(BridgeTest, TreatsAMissingTextAsEmpty) {
    // A number where a text is expected: an empty title, not a crash.
    EXPECT_TRUE(window_.call("emb_set_title", Json::array({42})).ok);
    EXPECT_EQ(window_.title(), "");
}

TEST_F(BridgeTest, GeneratesTheSketchOfAProject) {
    const Answer answer = window_.call("emb_generate", Json::array({blinkProject()}));
    ASSERT_TRUE(answer.ok) << answer.result;
    const std::string sketch = Json::parse(answer.result).get<std::string>();
    EXPECT_NE(sketch.find("void setup()"), std::string::npos);
    EXPECT_NE(sketch.find("void loop()"), std::string::npos);
}

// A broken project from the editor is refused with a message, never by ending the program.
TEST_F(BridgeTest, RejectsABrokenProjectWithAMessage) {
    const Answer missing = window_.call("emb_generate", Json::array());
    EXPECT_FALSE(missing.ok);
    EXPECT_TRUE(Json::parse(missing.result).is_string());

    const Answer broken = window_.call("emb_generate", Json::array({Json{{"format", "something else"}}}));
    EXPECT_FALSE(broken.ok);
    EXPECT_FALSE(Json::parse(broken.result).get<std::string>().empty());
}

TEST_F(BridgeTest, KeepsTheSettingsItSaves) {
    const Answer saved = window_.call(
        "emb_save_settings", Json::array({Json{{"language", "fr"}, {"checkUpdates", false}, {"theme", "dark"}}}));
    ASSERT_TRUE(saved.ok) << saved.result;
    const Json settings = Json::parse(window_.call("emb_settings", Json::array()).result);
    EXPECT_EQ(settings["language"], "fr");
    EXPECT_EQ(settings["checkUpdates"], false);
    EXPECT_EQ(settings["theme"], "dark");
}

TEST_F(BridgeTest, AnswersInTheLanguageJustChosen) {
    // Calls that do not send the language (autosave, ports, library) follow the new setting at
    // once, not after a restart (audit #303).
    for (const std::string language : {"en", "fr", "en"}) {
        ASSERT_TRUE(window_.call("emb_save_settings", Json::array({Json{{"language", language}}})).ok);
        const Json hello = Json::parse(window_.call("emb_hello", Json::array()).result);
        EXPECT_EQ(hello["language"], language);
    }
}

TEST_F(BridgeTest, LiveIsStoppedAtFirst) {
    const Answer answer = window_.call("emb_live_state", Json::array());
    ASSERT_TRUE(answer.ok);
    EXPECT_EQ(Json::parse(answer.result)["state"], "stopped");
}

TEST_F(BridgeTest, AnswersALiveEditTheBoardRefusesWithTheFaultyBlocks) {
    // On the virtual board: Live runs the blink example; an edit with an empty slot is refused (#285).
    Json blink = blinkProject();
    const Answer started = window_.call("emb_live_start", Json::array({blink, "sim:uno", "en"}));
    ASSERT_TRUE(started.ok);
    ASSERT_EQ(Json::parse(started.result)["ok"], true) << started.result;

    Json broken = blink;
    Json wait = {{"id", "faulty"}, {"type", "control_wait"}, {"inputs", {{"SECONDS", {{"value", ""}}}}}};
    auto& blocks = broken["scripts"][0]["blocks"];
    blocks.insert(blocks.begin() + 1, wait); // before the forever loop, which nothing follows
    const Answer refused = window_.call("emb_live_update", Json::array({broken}));
    ASSERT_TRUE(refused.ok);
    const Json body = Json::parse(refused.result);
    EXPECT_EQ(body["ok"], false);
    EXPECT_FALSE(body["message"].get<std::string>().empty());
    ASSERT_TRUE(body["blockIds"].is_array());
    EXPECT_EQ(body["blockIds"], Json::array({"faulty"}));

    const Answer accepted = window_.call("emb_live_update", Json::array({blink}));
    ASSERT_TRUE(accepted.ok);
    EXPECT_EQ(Json::parse(accepted.result)["ok"], true);
    EXPECT_TRUE(window_.call("emb_live_stop", Json::array()).ok);
}

TEST_F(BridgeTest, SettingUpAnotherBoardDoesNotStopTheVirtualBoardsLive) {
    // A Wi-Fi setup over a USB cable needs that port only: Live on the virtual board goes on (#362).
    const Answer started = window_.call("emb_live_start", Json::array({blinkProject(), "sim:uno", "en"}));
    ASSERT_TRUE(started.ok);
    ASSERT_EQ(Json::parse(started.result)["ok"], true) << started.result;

    const Answer setup = window_.call(
        "emb_wifi_setup", Json::array({"/dev/emb-no-such-port", "home", "secret", "esp32", "en", false}));
    EXPECT_FALSE(setup.ok); // no such port: an answer, not a crash
    // The port is released again: a second try fails the same way, not with "port busy".
    const Answer again = window_.call(
        "emb_wifi_setup", Json::array({"/dev/emb-no-such-port", "home", "secret", "esp32", "en", false}));
    EXPECT_FALSE(again.ok);
    EXPECT_EQ(again.result, setup.result);

    const Answer state = window_.call("emb_live_state", Json::array());
    ASSERT_TRUE(state.ok);
    EXPECT_NE(Json::parse(state.result)["state"], "stopped");
    EXPECT_TRUE(window_.call("emb_live_stop", Json::array()).ok);
}

TEST_F(BridgeTest, OpensNoLinkOutsideTheProject) {
    const Answer answer = window_.call("emb_open_url", Json::array({"https://example.com/"}));
    ASSERT_TRUE(answer.ok);
    EXPECT_EQ(Json::parse(answer.result), false);
}

TEST_F(BridgeTest, ConvertsCodeBetweenLanguages) {
    const Answer answer = window_.call("emb_convert", Json::array({"digitalWrite(13, HIGH);", "cpp", "python"}));
    ASSERT_TRUE(answer.ok) << answer.result;
    const Json converted = Json::parse(answer.result);
    EXPECT_NE(converted["code"].get<std::string>(), "digitalWrite(13, HIGH);") << converted["code"];
}

TEST_F(BridgeTest, SavesToARecentProject) {
    const fs::path file = userDir_ / "robot.emboite";
    bridge_.reset();
    ASSERT_TRUE(emboite::userdata::Store(userDir_).addRecentProject(file).ok());
    bridge_.emplace(window_, emboite::Language::English);
    bridge_->bind();

    const Answer saved = window_.call("emb_save", Json::array({blinkProject(), file.u8string(), "en"}));
    ASSERT_TRUE(saved.ok) << saved.result;
    EXPECT_EQ(Json::parse(saved.result).get<std::string>(), file.u8string());
    EXPECT_TRUE(fs::exists(file));
}

// Audit #326: the autosave calls, in the order the editor makes them.
TEST_F(BridgeTest, KeepsAnAutosaveUntilItIsCleared) {
    EXPECT_EQ(Json::parse(window_.call("emb_autosaved", Json::array()).result), nullptr);

    const Answer saved = window_.call("emb_autosave", Json::array({blinkProject(), ""}));
    ASSERT_TRUE(saved.ok) << saved.result;
    const Json copy = Json::parse(window_.call("emb_autosaved", Json::array()).result);
    ASSERT_TRUE(copy.is_object());
    EXPECT_EQ(copy["project"]["board"], blinkProject()["board"]);
    EXPECT_EQ(copy["path"], ""); // never saved: no file to go back to

    ASSERT_TRUE(window_.call("emb_autosave_clear", Json::array()).ok);
    EXPECT_EQ(Json::parse(window_.call("emb_autosaved", Json::array()).result), nullptr);
}

// Audit #326: My blocks, add / list / rename / remove.
TEST_F(BridgeTest, KeepsTheGroupsOfMyBlocksTheChildAdds) {
    EXPECT_EQ(Json::parse(window_.call("emb_library", Json::array()).result), Json::array());

    const Answer added = window_.call("emb_library_add", Json::array({"Blinker", blinkProject()}));
    ASSERT_TRUE(added.ok) << added.result;
    const std::string id = Json::parse(added.result)["id"];
    ASSERT_FALSE(id.empty());

    Json listed = Json::parse(window_.call("emb_library", Json::array()).result);
    ASSERT_EQ(listed.size(), 1U);
    EXPECT_EQ(listed[0]["name"], "Blinker");

    ASSERT_TRUE(window_.call("emb_library_rename", Json::array({id, "Flasher"})).ok);
    listed = Json::parse(window_.call("emb_library", Json::array()).result);
    EXPECT_EQ(listed[0]["name"], "Flasher");

    ASSERT_TRUE(window_.call("emb_library_remove", Json::array({id})).ok);
    EXPECT_EQ(Json::parse(window_.call("emb_library", Json::array()).result), Json::array());
}

// A group that does not exist is refused with a message, not ignored.
TEST_F(BridgeTest, RefusesToRenameOrRemoveAGroupThatIsNotThere) {
    const Answer renamed = window_.call("emb_library_rename", Json::array({"no-such-group", "x"}));
    EXPECT_FALSE(renamed.ok);
    EXPECT_FALSE(Json::parse(renamed.result).get<std::string>().empty());
    EXPECT_FALSE(window_.call("emb_library_remove", Json::array({"no-such-group"})).ok);
}

// The recent list answers with what was saved, and the bridge opens it again.
TEST_F(BridgeTest, ListsTheProjectsItSavedAsRecent) {
    const fs::path file = userDir_ / "listed.emboite";
    bridge_.reset();
    ASSERT_TRUE(emboite::userdata::Store(userDir_).addRecentProject(file).ok());
    bridge_.emplace(window_, emboite::Language::English);
    bridge_->bind();
    ASSERT_TRUE(window_.call("emb_save", Json::array({blinkProject(), file.u8string(), "en"})).ok);

    const Json recent = Json::parse(window_.call("emb_recent", Json::array()).result);
    ASSERT_TRUE(recent.is_array());
    ASSERT_EQ(recent.size(), 1U);
    EXPECT_EQ(recent[0]["path"], file.u8string());

    const Answer opened = window_.call("emb_open_recent", Json::array({file.u8string(), "en"}));
    ASSERT_TRUE(opened.ok) << opened.result;
    EXPECT_EQ(Json::parse(opened.result)["path"], file.u8string());
}

// A path the child never opened or saved is not opened for the page (audit #177).
TEST_F(BridgeTest, RefusesToOpenAFileThatIsNotRecent) {
    const Answer opened = window_.call("emb_open_recent", Json::array({(userDir_ / "stranger.emboite").u8string(), "en"}));
    EXPECT_FALSE(opened.ok);
    EXPECT_FALSE(Json::parse(opened.result).get<std::string>().empty());
}

// The board tools of Arduino AVR ship with the application: removing them is refused.
TEST_F(BridgeTest, RefusesToRemoveTheBoardPackageThatShipsWithTheApplication) {
    const ArduinoCliStandIn standIn(userDir_ / "arduino-cli");
    const Answer removed = window_.call("emb_board_package_remove", Json::array({"arduino-avr", "en"}));
    EXPECT_FALSE(removed.ok); // refused, and the cause is told (the editor hides the button anyway)
    EXPECT_NE(removed.result.find("come with Emboîte"), std::string::npos) << removed.result;
}

// A project that cannot build is answered with the faulty blocks, with no toolchain needed.
TEST_F(BridgeTest, AnswersABuildOfAnIncompleteProjectWithTheFaultyBlocks) {
    Json project = blinkProject();
    Json empty = {{"id", "faulty"}, {"type", "control_repeat"}, {"inputs", {{"TIMES", {{"value", ""}}}}}};
    auto& blocks = project["scripts"][0]["blocks"];
    blocks.insert(blocks.begin() + 1, empty);
    const ArduinoCliStandIn standIn(userDir_ / "arduino-cli"); // the project is checked before any tool runs
    const Answer built = window_.call("emb_build", Json::array({project, "en"}));
    ASSERT_TRUE(built.ok) << built.result;
    const Json body = Json::parse(built.result);
    EXPECT_EQ(body["ok"], false) << built.result;
    ASSERT_TRUE(body["blockIds"].is_array());
    EXPECT_NE(std::find(body["blockIds"].begin(), body["blockIds"].end(), "faulty"), body["blockIds"].end()) << built.result;
}

// Audit #326: closing the window while Live runs (the child quits at once) ends within seconds.
TEST_F(BridgeTest, ClosesPromptlyWhileLiveRuns) {
    const Answer started = window_.call("emb_live_start", Json::array({blinkProject(), "sim:uno", "en"}));
    ASSERT_TRUE(started.ok);
    ASSERT_EQ(Json::parse(started.result)["ok"], true) << started.result;

    const auto before = std::chrono::steady_clock::now();
    bridge_.reset();
    EXPECT_LT(std::chrono::steady_clock::now() - before, std::chrono::seconds(10));
}

// The page names the file to save only for a project it opened or saved (audit #177): any other
// path, or a file that is not an .emboite project, goes through the save dialog.
TEST(BridgeHelpers, SavesWithoutAskingOnlyToRecentProjects) {
    using emboite::webview::detail::isSavableWithoutAsking;
    const fs::path home = fs::temp_directory_path(); // absolute on every system
    EXPECT_TRUE(isSavableWithoutAsking(home / "robot.emboite", true));
    EXPECT_TRUE(isSavableWithoutAsking(home / "ROBOT.EMBOITE", true));
    EXPECT_FALSE(isSavableWithoutAsking(home / "robot.emboite", false));
    EXPECT_FALSE(isSavableWithoutAsking(home / ".bashrc", true));
    EXPECT_FALSE(isSavableWithoutAsking(home / "project.json", true));
    EXPECT_FALSE(isSavableWithoutAsking(fs::path{}, true));
    // Matches a recent project as text, but "link/.." may lead elsewhere once links are followed.
    EXPECT_FALSE(isSavableWithoutAsking(home / "link" / ".." / "robot.emboite", true));
    EXPECT_FALSE(isSavableWithoutAsking(home / "." / "robot.emboite", true));
    EXPECT_FALSE(isSavableWithoutAsking(fs::u8path("robot.emboite"), true)); // relative: depends on the folder
}

TEST(BridgeHelpers, RecognisesProjectFilesWhateverTheCase) {
    using emboite::webview::detail::hasProjectExtension;
    EXPECT_TRUE(hasProjectExtension(fs::u8path("robot.emboite")));
    EXPECT_TRUE(hasProjectExtension(fs::u8path("ROBOT.EMBOITE")));
    EXPECT_FALSE(hasProjectExtension(fs::u8path("project.json")));
    EXPECT_FALSE(hasProjectExtension(fs::u8path("robot.s2a"))); // before 2.0: saved as a new .emboite file
    EXPECT_FALSE(hasProjectExtension(fs::u8path("robot.emboite.txt")));
}

TEST(BridgeHelpers, Base64RoundTrip) {
    for (const std::string& bytes : {std::string{}, std::string("a"), std::string("ab"), std::string("abc"),
                                     std::string("\x00\xff\x10 binary", 10)}) {
        EXPECT_EQ(emboite::webview::detail::base64Decode(emboite::webview::detail::base64Encode(bytes)), bytes);
    }
    EXPECT_EQ(emboite::webview::detail::base64Encode("Man"), "TWFu");
    EXPECT_EQ(emboite::webview::detail::base64Decode("data:image/png;base64,TWFu"), "Man");
}

TEST(BridgeHelpers, DownloadsOnlyTheProjectsInstallers) {
    using emboite::webview::detail::isReleaseInstaller;
    EXPECT_TRUE(isReleaseInstaller(
        "https://github.com/Zargith/Scratch2Arduino/releases/download/v1.3.3/Emboite_installer.exe"));
    EXPECT_FALSE(isReleaseInstaller("https://github.com/Zargith/Scratch2Arduino/releases/download/v1.3.3/setup.dmg"));
    EXPECT_FALSE(isReleaseInstaller("https://evil.example/Emboite/releases/download/v1/x.exe"));
    EXPECT_FALSE(isReleaseInstaller("https://github.com/Zargith/Scratch2Arduino/releases/download/../../x.exe"));
    EXPECT_FALSE(isReleaseInstaller("https://github.com/Zargith/Scratch2Arduino/releases/download/v1/a b.exe"));
}

TEST(BridgeHelpers, InstallsOnlyANewerRelease) {
    using emboite::webview::detail::isNewerRelease;
    const std::string base = "https://github.com/Zargith/Scratch2Arduino/releases/download/";
    const std::string file = "/Emboite_installer.exe";
    EXPECT_TRUE(isNewerRelease(base + "v1.3.4" + file, 1, 3, 3));
    EXPECT_TRUE(isNewerRelease(base + "v1.4.0" + file, 1, 3, 9));
    EXPECT_TRUE(isNewerRelease(base + "v2.0.0" + file, 1, 9, 9));
    EXPECT_TRUE(isNewerRelease(base + "v1.10.0" + file, 1, 9, 0)); // numbers, not text
    EXPECT_FALSE(isNewerRelease(base + "v1.3.3" + file, 1, 3, 3)); // the running version
    EXPECT_FALSE(isNewerRelease(base + "v1.2.9" + file, 1, 3, 3)); // an older one
    EXPECT_FALSE(isNewerRelease(base + "latest" + file, 1, 3, 3));
    EXPECT_FALSE(isNewerRelease(base + "v1.3" + file, 1, 3, 3));
    EXPECT_FALSE(isNewerRelease(base + "v1.3.4-beta" + file, 1, 3, 3));
    EXPECT_FALSE(isNewerRelease("https://example.org/v9.0.0/x.exe", 1, 3, 3));
}

// The repository is to be renamed "Emboite": a 2.0 installation must still update itself afterwards.
TEST(BridgeHelpers, AcceptsBothNamesOfTheRepository) {
    using emboite::webview::detail::isNewerRelease;
    using emboite::webview::detail::isProjectPage;
    using emboite::webview::detail::isReleaseInstaller;
    for (const std::string repository :
         {"https://github.com/Zargith/Scratch2Arduino/", "https://github.com/Zargith/Emboite/"}) {
        const std::string installer = repository + "releases/download/v2.0.1/Emboite_installer.exe";
        EXPECT_TRUE(isReleaseInstaller(installer));
        EXPECT_TRUE(isNewerRelease(installer, 2, 0, 0));
        EXPECT_FALSE(isNewerRelease(installer, 2, 0, 1));
        EXPECT_TRUE(isProjectPage(repository + "releases/tag/v2.0.1"));
    }
    EXPECT_FALSE(isReleaseInstaller("https://github.com/Zargith/EmboiteX/releases/download/v9.0.0/x.exe"));
    EXPECT_FALSE(isReleaseInstaller("https://github.com/someone/Emboite/releases/download/v9.0.0/x.exe"));
    EXPECT_FALSE(isProjectPage("https://github.com/Zargith/Emboite-other/"));
}

TEST(BridgeHelpers, KeepsTheFoldersOfARecentUpdate) {
    namespace fs = std::filesystem;
    using emboite::webview::detail::isOlderThan;
    const fs::path folder = fs::temp_directory_path() / "emb-older-than-test";
    fs::create_directories(folder);
    EXPECT_FALSE(isOlderThan(folder, std::chrono::hours(24)));
    fs::last_write_time(folder, fs::file_time_type::clock::now() - std::chrono::hours(48));
    EXPECT_TRUE(isOlderThan(folder, std::chrono::hours(24)));
    EXPECT_FALSE(isOlderThan(folder / "missing", std::chrono::hours(24)));
    fs::remove_all(folder);
}

TEST(BridgeHelpers, OpensOnlyThePagesOfTheProject) {
    using emboite::webview::detail::isProjectPage;
    EXPECT_TRUE(isProjectPage("https://github.com/Zargith/Scratch2Arduino/releases/tag/v1.3.3"));
    EXPECT_FALSE(isProjectPage("https://github.com/someone/else"));
    EXPECT_FALSE(isProjectPage("https://github.com/Zargith/Scratch2Arduino/\"; rm -rf ~"));
    EXPECT_FALSE(isProjectPage("https://github.com/Zargith/Scratch2Arduino/" + std::string(600, 'a')));
}

/// Dialog that the user answers after `answerAfter` checks (never when negative), and that closes
/// at the `closesAtKill`-th kill (on Windows a kill misses a dialog whose window is not shown yet).
struct FakeDialog {
    int answerAfter = -1;
    int closesAtKill = 1;
    mutable int checks = 0;
    mutable int kills = 0;
    mutable bool killed = false;
    bool ready(int /*timeout*/) const {
        ++checks;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return killed || (answerAfter >= 0 && checks > answerAfter);
    }
    bool kill() const {
        killed = ++kills >= closesAtKill;
        return true;
    }
};

// Audit #307: the closing app that waits too long for a worker ends the program, and one that is quick does not.
TEST(BridgeHelpers, EndsTheProgramWhenClosingTakesTooLong) {
    std::atomic<bool> expired{false};
    {
        const emboite::webview::detail::ShutdownWatchdog watchdog(std::chrono::milliseconds(50), [&expired] { expired = true; });
        for (int waited = 0; waited < 200 && !expired; ++waited) {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        EXPECT_TRUE(expired);
    }
}

TEST(BridgeHelpers, LetsAQuickClosingEndNormally) {
    std::atomic<bool> expired{false};
    {
        const emboite::webview::detail::ShutdownWatchdog watchdog(std::chrono::seconds(30), [&expired] { expired = true; });
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    EXPECT_FALSE(expired);
}

TEST(BridgeHelpers, WaitsForTheUsersAnswerToADialog) {
    const FakeDialog dialog{3};
    const std::atomic<bool> closing{false};
    EXPECT_TRUE(emboite::webview::detail::waitForAnswer(dialog, closing));
    EXPECT_FALSE(dialog.killed);
}

// Closing the app while a file dialog is open closes the dialog instead of waiting for it (audit #167).
TEST(BridgeHelpers, ClosesADialogWhenTheAppCloses) {
    const FakeDialog dialog;
    std::atomic<bool> closing{false};
    std::thread closer([&closing] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        closing = true;
    });
    EXPECT_FALSE(emboite::webview::detail::waitForAnswer(dialog, closing));
    closer.join();
    EXPECT_TRUE(dialog.killed);
}

TEST(BridgeHelpers, KeepsClosingADialogThatMissedTheFirstKills) {
    const FakeDialog dialog{-1, 3};
    const std::atomic<bool> closing{true};
    EXPECT_FALSE(emboite::webview::detail::waitForAnswer(dialog, closing));
    EXPECT_EQ(dialog.kills, 3);
}

// Audit #326: the update installer is started only when it has the hash published with the release.
namespace {

namespace fs = std::filesystem;
constexpr const char* kInstallerUrl = "https://github.com/Zargith/Scratch2Arduino/releases/download/v9.9.9/installer.exe";

struct FakeRelease {
    std::string installerBytes = "MZ-the-installer";
    std::string sums;
    bool sumsDownloads = true;
    bool installerDownloads = true;
    int started = 0;
    fs::path folder = fs::temp_directory_path() / ("emb-update-test-" + std::to_string(std::random_device{}()));

    FakeRelease() {
        fs::create_directories(folder);
        sums = emboite::integrity::sha256Hex(installerBytes) + "  installer.exe\n";
    }
    ~FakeRelease() {
        std::error_code error;
        fs::remove_all(folder, error);
    }
    FakeRelease(const FakeRelease&) = delete;
    FakeRelease& operator=(const FakeRelease&) = delete;

    bool run() {
        const auto download = [this](const std::string& url, const fs::path& target, bool (*accept)(const fs::path&)) {
            const bool isSums = url.size() >= 14 && url.compare(url.size() - 14, 14, "SHA256SUMS.txt") == 0;
            if (isSums ? !sumsDownloads : !installerDownloads) {
                return false;
            }
            std::ofstream(target, std::ios::binary) << (isSums ? sums : installerBytes);
            return accept(target);
        };
        const auto start = [this](const fs::path&) {
            ++started;
            return true;
        };
        return emboite::webview::detail::installVerifiedUpdate(kInstallerUrl, folder, download, start);
    }
};

} // namespace

TEST(BridgeUpdate, StartsTheInstallerWhenItsHashMatches) {
    FakeRelease release;
    EXPECT_TRUE(release.run());
    EXPECT_EQ(release.started, 1);
}

TEST(BridgeUpdate, RefusesAndDeletesAnInstallerWithAnotherHash) {
    FakeRelease release;
    release.sums = std::string(64, '0') + "  installer.exe\n";
    EXPECT_FALSE(release.run());
    EXPECT_EQ(release.started, 0);
    EXPECT_FALSE(fs::exists(release.folder / "Emboite_installer.exe"));
}

TEST(BridgeUpdate, RefusesAnInstallerThatTheReleaseDoesNotList) {
    FakeRelease release;
    release.sums = emboite::integrity::sha256Hex(release.installerBytes) + "  other.exe\n";
    EXPECT_FALSE(release.run());
    EXPECT_EQ(release.started, 0);
}

TEST(BridgeUpdate, StartsNothingWhenADownloadFails) {
    FakeRelease noSums;
    noSums.sumsDownloads = false;
    EXPECT_FALSE(noSums.run());
    EXPECT_EQ(noSums.started, 0);
    FakeRelease noInstaller;
    noInstaller.installerDownloads = false;
    EXPECT_FALSE(noInstaller.run());
    EXPECT_EQ(noInstaller.started, 0);
}

TEST(BridgeUpdate, ReportsAnInstallerThatCannotBeStarted) {
    FakeRelease release;
    const auto download = [&release](const std::string& url, const fs::path& target, bool (*accept)(const fs::path&)) {
        const bool isSums = url.size() >= 14 && url.compare(url.size() - 14, 14, "SHA256SUMS.txt") == 0;
        std::ofstream(target, std::ios::binary) << (isSums ? release.sums : release.installerBytes);
        return accept(target);
    };
    EXPECT_FALSE(emboite::webview::detail::installVerifiedUpdate(kInstallerUrl, release.folder, download,
                                                             [](const fs::path&) { return false; }));
}

TEST(BridgeUpdate, RefusesAnAddressWithoutAFileName) {
    FakeRelease release;
    const auto never = [](const std::string&, const fs::path&, bool (*)(const fs::path&)) { return true; };
    EXPECT_FALSE(emboite::webview::detail::installVerifiedUpdate("no-slash", release.folder, never,
                                                             [](const fs::path&) { return true; }));
}

TEST(BridgeUpdate, RefusesAnErrorPageInPlaceOfTheInstaller) {
    FakeRelease release;
    release.installerBytes = "<html>404</html>";
    release.sums = emboite::integrity::sha256Hex(release.installerBytes) + "  installer.exe\n";
    EXPECT_FALSE(release.run()); // not a program ("MZ"): the download is not accepted
    EXPECT_EQ(release.started, 0);
}

// Audit #309: what the program makes of its arguments and of its install path.
TEST(StartupFile, SkipsOptionsAndMakesThePathAbsolute) {
    namespace fs = std::filesystem;
    using emboite::webview::startupFileFrom;
    EXPECT_TRUE(startupFileFrom({}).empty());
    EXPECT_TRUE(startupFileFrom({"--help"}).empty());
    EXPECT_TRUE(startupFileFrom({"-psn_0_12345"}).empty()); // added by old versions of macOS
    EXPECT_EQ(startupFileFrom({"-psn_0_12345", "projet.emboite"}), fs::absolute("projet.emboite"));
    EXPECT_EQ(startupFileFrom({"a.emboite", "b.emboite"}), fs::absolute("a.emboite")); // the first one
    EXPECT_TRUE(startupFileFrom({""}).empty());
}

TEST(FileUrl, KeepsTheServerOfANetworkPath) {
    using emboite::webview::fileUrlOfGenericPath;
    EXPECT_EQ(fileUrlOfGenericPath("/home/lea/Mon projet/index.html"), "file:///home/lea/Mon%20projet/index.html");
    EXPECT_EQ(fileUrlOfGenericPath("C:/Program Files/EMB/index.html"), "file:///C:/Program%20Files/EMB/index.html");
    // A share of Windows (generic form //server/share/...) is file://server/share/..., not file:////server/...
    EXPECT_EQ(fileUrlOfGenericPath("//serveur/partage/emboite/index.html"), "file://serveur/partage/emboite/index.html");
}

// In the test's folder (BridgeTest): a bridge never touches the user's own settings here.
TEST_F(BridgeTest, AFileGivenWhileRunningIsKeptAndTheEditorIsTold) {
    FakeWindow window;
    emboite::webview::Bridge bridge(window, emboite::Language::French);
    bridge.bind();
    bridge.openFileNow("/tmp/projet.emboite");
    const auto events = window.evaluated();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_NE(events.front().find("emb-open-file"), std::string::npos);
}

} // namespace
