#include "emboite/i18n.hpp"
#include "emboite/script.hpp"

#include <atomic>
#include <chrono>
#include <gtest/gtest.h>
#if !defined(_WIN32)
#include <pthread.h>
#endif
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace {

using emboite::Language;
using emboite::live::PinMode;
using emboite::project::ProgramLanguage;
using namespace std::chrono_literals;

/// Waits (at most 10 s) for `condition`: tests start on a signal, not after a fixed delay (#202).
template <typename Condition> [[nodiscard]] bool waitUntil(Condition condition) {
    const auto giveUp = std::chrono::steady_clock::now() + 10s;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > giveUp) {
            return false;
        }
        std::this_thread::sleep_for(5ms);
    }
    return true;
}

/// Pins that log what the program does; the clock advances with delay() (no real waiting).
struct FakePins final : emboite::live::Pins {
    std::vector<std::string> log;
    std::map<int, bool> digitalInputs;
    std::map<int, int> analogInputs;

    void setMode(int pin, PinMode mode) override {
        log.push_back("M" + std::to_string(pin) +
                      (mode == PinMode::Output ? "O" : (mode == PinMode::InputPullup ? "U" : "I")));
    }
    void digitalWrite(int pin, bool high) override { log.push_back("D" + std::to_string(pin) + (high ? "=1" : "=0")); }
    void analogWrite(int pin, int value) override { log.push_back("P" + std::to_string(pin) + "=" + std::to_string(value)); }
    bool digitalRead(int pin) override { return digitalInputs[pin]; }
    int analogRead(int pin) override { return analogInputs[pin]; }
    void tone(int pin, int frequency, int ms) override {
        log.push_back("T" + std::to_string(pin) + "=" + std::to_string(frequency) + "/" + std::to_string(ms));
    }
    void servoWrite(int pin, int angle) override { log.push_back("S" + std::to_string(pin) + "=" + std::to_string(angle)); }
    void digits(int clk, int dio, std::optional<long> number) override {
        log.push_back("F" + std::to_string(clk) + "," + std::to_string(dio) + "=" + (number ? std::to_string(*number) : "-"));
    }
    void stepper(const std::array<int, 4>& pins, long steps, int rpm) override {
        log.push_back("Q" + std::to_string(pins[0]) + "," + std::to_string(pins[1]) + "," + std::to_string(pins[2]) + "," +
                      std::to_string(pins[3]) + "=" + std::to_string(steps) + "@" + std::to_string(rpm));
    }
    double distance(int /*trig*/, int /*echo*/) override { return 0; }
    std::optional<std::pair<double, double>> dht(int /*pin*/, int /*model*/) override { return std::nullopt; }
    void lcdLine(int /*row*/, const std::string& /*text*/) override {}
    void lcd16Line(const std::array<int, 6>& /*pins*/, int /*row*/, const std::string& /*text*/) override {}
    void oledLine(int /*row*/, const std::string& /*text*/) override {}
    void pixels(int /*pin*/, int /*count*/, int /*index*/, int /*r*/, int /*g*/, int /*b*/) override {}
    void matrixRow(int /*din*/, int /*clk*/, int /*cs*/, int /*row*/, int /*bits*/) override {}
    void reset() override { log.emplace_back("reset"); }
};

class Script : public ::testing::TestWithParam<ProgramLanguage> {
protected:
    void SetUp() override {
        host.pins = &pins;
        host.board = emboite::BoardDatabase::builtin().find("uno");
        host.print = [this](const std::string& line) { printed.push_back(line); };
        host.reading = [this](const std::string& label, double value) { readings[label] = value; };
        // delay() moves the clock on; after `budget` ms the program is stopped (endless loops).
        host.sleep = [this](std::chrono::milliseconds duration) {
            clock += duration;
            log.push_back("W" + std::to_string(duration.count()));
            if (clock >= budget) {
                stop = true;
            }
            return !stop.load();
        };
        host.now = [this] { return clock; };
        host.stop = &stop;
    }

    std::optional<emboite::script::ScriptError> run(const std::string& code, Language language = Language::English) {
        auto error = emboite::script::run(GetParam(), code, host, language);
        // Waits go in the same log as the pins, in order.
        return error;
    }

    [[nodiscard]] bool python() const { return GetParam() == ProgramLanguage::Python; }

    FakePins pins;
    emboite::script::Host host;
    std::atomic<bool> stop{false};
    std::chrono::milliseconds clock{0};
    std::chrono::milliseconds budget{1'000'000};
    std::vector<std::string> printed;
    std::vector<std::string> log;
    std::map<std::string, double> readings;
};

std::string blink(ProgramLanguage language) {
    if (language == ProgramLanguage::Python) {
        return "pinMode(13, OUTPUT)\n"
               "while True:\n"
               "    digitalWrite(13, HIGH)\n"
               "    delay(1000)\n"
               "    digitalWrite(13, LOW)\n"
               "    delay(1000)\n";
    }
    return "pinMode(13, OUTPUT);\n"
           "while (true) {\n"
           "  digitalWrite(13, HIGH);\n"
           "  delay(1000);\n"
           "  digitalWrite(13, LOW);\n"
           "  delay(1000);\n"
           "}\n";
}

TEST_P(Script, BlinksUntilStopped) {
    budget = 4000ms;
    EXPECT_FALSE(run(blink(GetParam())));
    EXPECT_EQ(pins.log, (std::vector<std::string>{"M13O", "D13=1", "D13=0", "D13=1", "D13=0"}));
    EXPECT_EQ(clock, 4000ms);
}

TEST_P(Script, RunsSetupThenLoopLikeAnArduino) {
    budget = 300ms;
    const std::string code = python() ? "def setup():\n    print('start')\n"
                                        "def loop():\n    digitalWrite(LED_BUILTIN, HIGH)\n    delay(100)\n"
                                      : "function setup() { print('start'); }\n"
                                        "function loop() { digitalWrite(LED_BUILTIN, HIGH); delay(100); }\n";
    EXPECT_FALSE(run(code));
    EXPECT_EQ(printed, std::vector<std::string>{"start"});
    EXPECT_EQ(pins.log, (std::vector<std::string>{"M13O", "D13=1", "D13=1", "D13=1"}));
}

TEST_P(Script, ReadsSensorsAndPrints) {
    pins.analogInputs[14] = 512; // A0 on an Uno
    pins.digitalInputs[2] = true;
    const std::string code = python() ? "print('light', analogRead(A0))\nprint(digitalRead(2) == HIGH)\n"
                                        "import arduino\nprint(arduino.analogRead('A0') + 1)\n"
                                      : "console.log('light', analogRead(A0));\nprint(digitalRead(2) == HIGH);\n"
                                        "print(arduino.analogRead('A0') + 1);\n";
    const auto error = run(code);
    ASSERT_FALSE(error) << error->message << "\n" << error->details;
    EXPECT_EQ(printed, (std::vector<std::string>{"light 512", python() ? "True" : "true", "513"}));
    EXPECT_EQ(readings["A0"], 512);
    EXPECT_EQ(readings["2"], 1);
}

TEST_P(Script, DrivesPwmToneAndServo) {
    const std::string code = python() ? "analogWrite(9, 300)\ntone(8, 440, 200)\nnoTone(8)\nservoWrite(10, 90)\n"
                                      : "analogWrite(9, 300); tone(8, 440, 200); noTone(8); servoWrite(10, 90);\n";
    const auto error = run(code);
    ASSERT_FALSE(error) << error->message;
    EXPECT_EQ(pins.log, (std::vector<std::string>{"M9O", "P9=255", "M8O", "T8=440/200", "T8=0/0", "S10=90"}));
}

TEST_P(Script, ExplainsMistakesWithTheirLine) {
    auto error = run(python() ? "pinMode(13, OUTPUT)\n\ndigitalWrite(led, HIGH)\n" : "pinMode(13, OUTPUT);\n\ndigitalWrite(led, HIGH);\n",
                     Language::French);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->line, 3);
    EXPECT_NE(error->message.find("\"led\" est inconnu"), std::string::npos) << error->message;
    EXPECT_NE(emboite::script::describe(*error, Language::French).find("Ligne 3"), std::string::npos);

    error = run(python() ? "x = 1\ndigitalWrite(99, HIGH)\n" : "let x = 1;\ndigitalWrite(99, HIGH);\n");
    ASSERT_TRUE(error);
    EXPECT_EQ(error->line, 2);
    EXPECT_EQ(error->message, "Pin 99 does not exist on the Arduino Uno board.");

    error = run(python() ? "analogRead(13)\n" : "analogRead(13);\n");
    ASSERT_TRUE(error);
    EXPECT_NE(error->message.find("analog pin"), std::string::npos) << error->message;
}

TEST_P(Script, ChecksTheSyntaxWithoutRunning) {
    EXPECT_FALSE(emboite::script::check(GetParam(), blink(GetParam()), Language::English));
    const std::string broken = python() ? "x = 1\nif x == 1\n    print(x)\n" : "let x = 1;\nif (x == 1 {\n}\n";
    const auto error = emboite::script::check(GetParam(), broken, Language::English);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->line, 2) << error->details;
    EXPECT_FALSE(error->message.empty());
    EXPECT_TRUE(pins.log.empty());
}

TEST_P(Script, StopsAnEndlessLoopWithoutDelay) {
    host.sleep = nullptr; // real time
    // Stopped once the program has really started (it printed), not after a fixed delay (#202).
    std::atomic<bool> looping{false};
    host.print = [&looping](const std::string& /*line*/) { looping = true; };
    std::thread stopper([this, &looping] {
        (void)waitUntil([&looping] { return looping.load(); });
        stop = true;
    });
    const auto started = std::chrono::steady_clock::now();
    const auto error = run(python() ? "print('looping')\nx = 0\nwhile True:\n    x = x + 1\n"
                                    : "print('looping');\nlet x = 0;\nwhile (true) { x++; }\n");
    stopper.join();
    EXPECT_FALSE(error) << error->message;
    EXPECT_TRUE(looping); // it ran, and was stopped inside the loop
    EXPECT_LT(std::chrono::steady_clock::now() - started, 10s);
}

// Audit 2026-11-24 (#183): only delay() noticed a lost board, so a loop without delay spun
// a CPU core at 100% with the board unplugged, and the panel kept saying "Running".
TEST_P(Script, StopsALoopWithoutDelayWhenTheBoardIsLost) {
    host.sleep = nullptr;
    int calls = 0;
    host.lost = [&calls] { return ++calls > 5; };
    const auto started = std::chrono::steady_clock::now();
    EXPECT_FALSE(run(python() ? "while True:\n    digitalWrite(13, 1)\n" : "while (true) { digitalWrite(13, 1); }\n"));
    EXPECT_LT(std::chrono::steady_clock::now() - started, 5s);
    EXPECT_LE(pins.log.size(), 10U);
}

// Audit 2026-11-24 (#182): Check waited on the Python interpreter for as long as a Python
// program ran in Live mode (hours). It now answers within a few seconds.
TEST_P(Script, ChecksWhileAProgramRuns) {
    host.sleep = nullptr;
    std::atomic<bool> running{false};
    host.print = [&running](const std::string& /*line*/) { running = true; };
    std::thread program([this] {
        (void)run(python() ? "print('running')\nwhile True:\n    delay(10)\n"
                           : "print('running');\nwhile (true) { delay(10); }\n");
    });
    // Checked once the program holds its interpreter (it printed), not after a fixed delay (#202).
    EXPECT_TRUE(waitUntil([&running] { return running.load(); })) << "the program did not start";
    const auto started = std::chrono::steady_clock::now();
    const auto checked = emboite::script::check(GetParam(), python() ? "x = (\n" : "let x = (;\n", Language::English);
    const auto waited = std::chrono::steady_clock::now() - started;
    stop = true;
    program.join();
    ASSERT_TRUE(checked.has_value());
    EXPECT_FALSE(checked->message.empty());
    EXPECT_LT(waited, 5s);
}

/// Runs `body` on a thread with a small stack, as the Live session thread on macOS (512 KB) or
/// Windows (1 MB): the limits must hold there too.
void onSmallStack(const std::function<void()>& body) {
#if defined(_WIN32)
    std::thread program(body); // 1 MB of stack, as the Live session thread
    program.join();
#else
    struct Call {
        const std::function<void()>* run;
    } call{&body};
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, std::size_t{512} * 1024);
    pthread_t thread{};
    ASSERT_EQ(pthread_create(&thread, &attributes, [](void* data) -> void* {
                  (*static_cast<Call*>(data)->run)();
                  return nullptr;
              }, &call), 0);
    pthread_attr_destroy(&attributes);
    pthread_join(thread, nullptr);
#endif
}

// Audit 2026-11-24 (#178): endless recursion must give a friendly error, not overflow the
// stack of the program's thread and crash the application.
TEST_P(Script, ReportsEndlessRecursion) {
    std::optional<emboite::script::ScriptError> error;
    onSmallStack([this, &error] {
        error = run(python() ? "def f(n):\n    return f(n + 1)\nf(0)\n" : "function f(n) { return f(n + 1); }\nf(0);\n");
    });
    ASSERT_TRUE(error.has_value());
    EXPECT_FALSE(error->message.empty());
}

// Audit 2026-11-24 (#178): printing or comparing data nested very deeply recursed in pocketpy's C
// code until the application crashed.
TEST_P(Script, ReportsDataNestedTooDeeply) {
    std::optional<emboite::script::ScriptError> printing;
    std::optional<emboite::script::ScriptError> comparing;
    onSmallStack([&] {
        printing = run(python() ? "x = []\nfor i in range(200000):\n    x = [x]\nprint(len(str(x)))\n"
                                : "let x = [];\nfor (let i = 0; i < 200000; i++) { x = [x]; }\nprint(String(x).length);\n");
        comparing = run(python() ? "x = []\ny = []\nfor i in range(200000):\n    x = [x]\n    y = [y]\nprint(x == y)\n"
                                 : "let x = {};\nfor (let i = 0; i < 200000; i++) { x = {a: x}; }\nprint(JSON.stringify(x).length);\n");
    });
    ASSERT_TRUE(printing.has_value());
    EXPECT_FALSE(printing->message.empty());
    ASSERT_TRUE(comparing.has_value());
    EXPECT_FALSE(comparing->message.empty());
}

// Audit 2026-11-24 (#178): code nested thousands of times crashed the compiler.
TEST_P(Script, ReportsCodeNestedTooDeeply) {
    const std::string deep = "x = " + std::string(20000, '[') + std::string(20000, ']') + "\n";
    std::optional<emboite::script::ScriptError> checked;
    std::optional<emboite::script::ScriptError> ran;
    onSmallStack([&] {
        checked = emboite::script::check(GetParam(), deep, Language::English);
        ran = run(deep);
    });
    ASSERT_TRUE(checked.has_value());
    EXPECT_FALSE(checked->message.empty());
    ASSERT_TRUE(ran.has_value());
}

TEST_P(Script, StopsALongDelay) {
    host.sleep = nullptr;
    // Stopped once the program reached the delay (it printed), not after a fixed delay (#202).
    std::atomic<int> lines{0};
    host.print = [&lines](const std::string& /*line*/) { ++lines; };
    std::thread stopper([this, &lines] {
        (void)waitUntil([&lines] { return lines > 0; });
        stop = true;
    });
    const auto started = std::chrono::steady_clock::now();
    EXPECT_FALSE(run(python() ? "print('waiting')\ndelay(60000)\nprint('too late')\n"
                              : "print('waiting'); delay(60000); print('too late');\n"));
    stopper.join();
    EXPECT_EQ(lines, 1); // "waiting", not "too late"
    EXPECT_LT(std::chrono::steady_clock::now() - started, 5s);
}

// A tone lets the pin go (the firmware sets it back to input): a later write sets the mode again,
// as the blocks do (audit #288).
TEST(PythonScript, SetsThePinModeAgainAfterATone) {
    FakePins pins;
    std::atomic<bool> stop{false};
    emboite::script::Host host;
    host.pins = &pins;
    host.board = emboite::BoardDatabase::builtin().find("uno");
    host.stop = &stop;
    host.sleep = [](std::chrono::milliseconds) { return true; };
    const auto error = emboite::script::run(ProgramLanguage::Python,
                                        "pinMode(9, OUTPUT)\ntone(9, 440, 500)\ndigitalWrite(9, HIGH)\n", host,
                                        Language::English);
    ASSERT_FALSE(error) << error->message << "\n" << error->details;
    EXPECT_EQ(pins.log, (std::vector<std::string>{"M9O", "T9=440/500", "M9O", "D9=1"}));
}

TEST(PythonScript, TimeSleepWaitsLikeDelay) {
    FakePins pins;
    std::atomic<bool> stop{false};
    std::vector<long long> waits;
    emboite::script::Host host;
    host.pins = &pins;
    host.board = emboite::BoardDatabase::builtin().find("uno");
    host.stop = &stop;
    host.sleep = [&waits](std::chrono::milliseconds duration) {
        waits.push_back(duration.count());
        return true;
    };
    const auto error = emboite::script::run(ProgramLanguage::Python, "import time\ntime.sleep(0.5)\n", host, Language::English);
    ASSERT_FALSE(error) << error->message << "\n" << error->details;
    EXPECT_EQ(waits, std::vector<long long>{500});
}

TEST_P(Script, LoadsMyCodeForTheBlocks) {
    const std::string code = python() ? "print('ready')\nspeed = 3\n\ndef flash(times):\n    for _ in range(int(times)):\n"
                                        "        digitalWrite(13, HIGH)\n\ndef half(x):\n    return x / 2\n"
                                        "\ndef broken():\n    return missing + 1\n"
                                      : "print('ready');\nlet speed = 3;\n\nfunction flash(times) {\n"
                                        "  for (let i = 0; i < times; i++) digitalWrite(13, HIGH);\n}\n"
                                        "function half(x) {\n  return x / 2;\n}\n\nfunction broken() {\n  return missing + 1;\n}\n";
    std::optional<emboite::script::ScriptError> error;
    auto module = emboite::script::Module::load(GetParam(), code, host, Language::English, error);
    ASSERT_TRUE(module) << (error ? error->message + "\n" + error->details : std::string("no error given"));
    EXPECT_EQ(printed, std::vector<std::string>{"ready"});
    EXPECT_EQ(module->get("speed"), 3);
    module->set("speed", 7);
    EXPECT_EQ(module->get("speed"), 7);
    EXPECT_EQ(module->call("half", {5}), 2.5);
    module->call("flash", {2});
    EXPECT_EQ(pins.log, (std::vector<std::string>{"M13O", "D13=1", "D13=1"}));
    EXPECT_FALSE(module->failed());
    EXPECT_EQ(module->call("broken", {}), 0);
    ASSERT_TRUE(module->failed());
    const auto failure = module->takeError();
    ASSERT_TRUE(failure);
    EXPECT_EQ(failure->line, 12) << failure->details;
    EXPECT_NE(failure->message.find("missing"), std::string::npos);
    EXPECT_TRUE(module->failed()); // still failed: the blocks stop calling it
    EXPECT_FALSE(module->takeError());
}

TEST_P(Script, ReportsMyCodeThatFailsAtLoad) {
    std::optional<emboite::script::ScriptError> error;
    auto module = emboite::script::Module::load(GetParam(), python() ? "x = 1\ny = nothing\n" : "let x = 1;\nlet y = nothing;\n",
                                            host, Language::English, error);
    EXPECT_FALSE(module);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->line, 2);
}

TEST_P(Script, RunsAgainAfterAStop) {
    budget = 1000ms;
    EXPECT_FALSE(run(blink(GetParam())));
    stop = false;
    clock = 0ms;
    pins.log.clear();
    EXPECT_FALSE(run(python() ? "print('again')\n" : "print('again');\n"));
    EXPECT_EQ(printed, std::vector<std::string>{"again"});
}

// Audit #291: QuickJS never runs promise jobs by itself, so async code did nothing.
TEST_P(Script, RunsAsyncCodeToTheEnd) {
    if (python()) {
        GTEST_SKIP() << "JavaScript only";
    }
    EXPECT_FALSE(run("async function main() { print('A'); await null; print('B'); }\n"
                     "main(); print('C');\n"));
    EXPECT_EQ(printed, (std::vector<std::string>{"A", "C", "B"}));
}

TEST_P(Script, ReportsAnErrorThrownInAPromiseJob) {
    if (python()) {
        GTEST_SKIP() << "JavaScript only";
    }
    const auto error = run("async function main() { await null; throw new Error('late'); }\nmain();\n");
    ASSERT_TRUE(error.has_value());
    EXPECT_NE(error->message.find("late"), std::string::npos) << error->message;
}

TEST_P(Script, DoesNotReportARejectionThatIsHandled) {
    if (python()) {
        GTEST_SKIP() << "JavaScript only";
    }
    EXPECT_FALSE(run("async function f() { throw new Error('x'); }\n"
                     "async function main() { try { await f(); } catch (e) { print('caught'); } }\n"
                     "main();\n"
                     "const p = Promise.reject(new Error('y')); p.catch(() => print('handled'));\n"));
    EXPECT_EQ(printed, (std::vector<std::string>{"caught", "handled"}));
}

TEST_P(Script, PrintsASymbolWithoutLeavingAnExceptionPending) {
    if (python()) {
        GTEST_SKIP() << "JavaScript only";
    }
    EXPECT_FALSE(run("print(Symbol('x')); print('after');\n"));
    EXPECT_EQ(printed, (std::vector<std::string>{"[?]", "after"}));
}

// Audit #291: casting NaN or a huge double to an integer is undefined behaviour.
TEST_P(Script, SurvivesNumbersThatDoNotFitAnInteger) {
    // A mode that is no mode is refused, as any wrong number is: nothing is cast out of range.
    EXPECT_TRUE(run(python() ? "pinMode(13, 1e30)\n" : "pinMode(13, 1e30);\n").has_value());
    const std::string badPin = python() ? "digitalWrite(float('nan'), 1)\n" : "digitalWrite(NaN, 1);\n";
    EXPECT_TRUE(run(badPin).has_value()); // a pin that does not exist is refused, nothing crashes
}

INSTANTIATE_TEST_SUITE_P(Languages, Script, ::testing::Values(ProgramLanguage::Python, ProgramLanguage::JavaScript),
                         [](const auto& test) { return test.param == ProgramLanguage::Python ? "Python" : "JavaScript"; });

// Audit 2026-11-24 (#178): pocketpy had no memory limit and ended the application when the
// memory ran out.
TEST(PythonScript, StopsAProgramThatUsesTooMuchMemory) {
    FakePins pins;
    std::atomic<bool> stop{false};
    emboite::script::Host host;
    host.pins = &pins;
    host.board = emboite::BoardDatabase::builtin().find("uno");
    host.stop = &stop;
    const auto error = emboite::script::run(ProgramLanguage::Python, "x = []\nwhile True:\n    x.append([0] * 100000)\n",
                                        host, Language::English);
    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->message, emboite::tr("text.python_memory", Language::English)) << error->details;

    // The next program starts with the whole memory again.
    const auto next = emboite::script::run(ProgramLanguage::Python, "print(1)\n", host, Language::English);
    EXPECT_FALSE(next) << next->message;
}

// "except" used to catch the stop once: pocketpy disarmed its watchdog when it fired, and the loop
// then ran on past the memory limit (review of #178).
TEST(PythonScript, StopsAProgramThatCatchesTheMemoryStop) {
    FakePins pins;
    std::atomic<bool> stop{false};
    emboite::script::Host host;
    host.pins = &pins;
    host.board = emboite::BoardDatabase::builtin().find("uno");
    host.stop = &stop;
    const auto error = emboite::script::run(
        ProgramLanguage::Python, "x = []\nwhile True:\n    try:\n        x.append([0] * 100000)\n    except:\n        pass\n",
        host, Language::English);
    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->message, emboite::tr("text.python_memory", Language::English)) << error->details;
}

TEST(PythonScript, StopsAProgramThatCatchesTheStop) {
    FakePins pins;
    std::atomic<bool> stop{false};
    emboite::script::Host host;
    host.pins = &pins;
    host.board = emboite::BoardDatabase::builtin().find("uno");
    host.stop = &stop;
    // Stop pressed once the program runs (it printed), not after a fixed delay (#202).
    std::atomic<bool> running{false};
    host.print = [&running](const std::string& /*line*/) { running = true; };
    std::thread pressStop([&stop, &running] {
        (void)waitUntil([&running] { return running.load(); });
        stop = true;
    });
    const auto error = emboite::script::run(ProgramLanguage::Python,
                                        "print('running')\nwhile True:\n    try:\n        while True:\n"
                                        "            pass\n    except:\n        pass\n",
                                        host, Language::English);
    pressStop.join();
    EXPECT_FALSE(error) << error->message; // stopped, as Stop always is: without an error
}

// One huge list or text was allocated in one go, and a failed malloc ends the application.
TEST(PythonScript, StopsAHugeRepetitionBeforeMakingIt) {
    FakePins pins;
    std::atomic<bool> stop{false};
    emboite::script::Host host;
    host.pins = &pins;
    host.board = emboite::BoardDatabase::builtin().find("uno");
    host.stop = &stop;
    for (const char* code : {"x = [0] * (10 ** 9)\n", "x = 'a' * (10 ** 10)\n", "x = (10 ** 9) * [0, 1]\n",
                             "x = '' * (2 ** 40)\n", "x = [] * (2 ** 31 - 1)\n", "x = 'a'.ljust(10 ** 10)\n",
                             "x = 'a'.rjust(10 ** 10, '-')\n", "x = '1'.zfill(10 ** 10)\n",
                             "x = list(range(10 ** 9))\n", "x = list(range(10 ** 10, 0, -3))\n"}) {
        const auto error = emboite::script::run(ProgramLanguage::Python, code, host, Language::English);
        ASSERT_TRUE(error.has_value()) << code;
        EXPECT_EQ(error->message, emboite::tr("text.python_memory", Language::English)) << code << error->details;
    }
    const auto small = emboite::script::run(ProgramLanguage::Python, "x = [0] * 1000\ny = 'ab' * 1000 + 'a'.ljust(9) + '1'.zfill(3)\nz = list(range(100))\n", host,
                                        Language::English);
    EXPECT_FALSE(small) << small->message;
}

// json and pickle recurse in C over nested data with no limit; pkpy.watchdog_end() turned Stop off.
TEST(PythonScript, RefusesJsonAndPickle) {
    FakePins pins;
    std::atomic<bool> stop{false};
    emboite::script::Host host;
    host.pins = &pins;
    host.board = emboite::BoardDatabase::builtin().find("uno");
    host.stop = &stop;
    for (const char* code : {"import json\nx = []\nfor i in range(200000):\n    x = [x]\njson.dumps(x)\n",
                             "import pickle\npickle.dumps([1])\n", "import json\njson.loads('[]')\n",
                             "import pkpy\npkpy.watchdog_end()\nwhile True:\n    pass\n"}) {
        const auto error = emboite::script::run(ProgramLanguage::Python, code, host, Language::English);
        ASSERT_TRUE(error.has_value()) << code;
        EXPECT_NE(error->message.find(emboite::tr("text.python_unavailable", Language::English)), std::string::npos)
            << error->message;
    }
}

// Big lists thrown away in a loop are collected before the memory limit (the collector of pocketpy
// counts objects, not bytes).
TEST(PythonScript, CollectsBigGarbageBeforeTheMemoryLimit) {
    FakePins pins;
    std::atomic<bool> stop{false};
    emboite::script::Host host;
    host.pins = &pins;
    host.board = emboite::BoardDatabase::builtin().find("uno");
    host.stop = &stop;
    // 1 000 lists of 1.6 MB: three times the limit, if they were never collected.
    const auto error = emboite::script::run(ProgramLanguage::Python,
                                        "def touch():\n    pass\nfor i in range(1000):\n    x = [0] * 100000\n    touch()\n",
                                        host, Language::English);
    EXPECT_FALSE(error) << error->message << "\n" << error->details;
}

TEST(PythonNesting, FindsTheLineNestedTooDeeply) {
    using emboite::script::detail::pythonTooNestedLine;
    EXPECT_EQ(pythonTooNestedLine("x = 1\ny = " + std::string(500, '(') + "1" + std::string(500, ')') + "\n"), 2);
    std::string chain = "a = 1";
    for (int i = 0; i < 500; ++i) {
        chain += " + 1";
    }
    EXPECT_EQ(pythonTooNestedLine("\n\n" + chain + "\n"), 3);
    EXPECT_EQ(pythonTooNestedLine("x = " + std::string(500, '-') + "1\n"), 1);
    // Each bracket counts once: 400 levels pass, 401 do not.
    EXPECT_EQ(pythonTooNestedLine("x = " + std::string(399, '(') + "1" + std::string(399, ')') + "\n"), 0);
    EXPECT_EQ(pythonTooNestedLine("x = " + std::string(401, '(') + "1" + std::string(401, ')') + "\n"), 1);
    // A backslash continuation written with Windows line ends goes on too.
    std::string crlf = "a = 1";
    for (int i = 0; i < 500; ++i) {
        crlf += " + \\\r\n1";
    }
    EXPECT_NE(pythonTooNestedLine(crlf + "\r\n"), 0);
}

// A forgotten ")" is a syntax error for the compiler, not code nested too deeply.
TEST(PythonNesting, LeavesAForgottenBracketToTheCompiler) {
    using emboite::script::detail::pythonTooNestedLine;
    std::string code = "y = (1 + 2\n";
    for (int i = 0; i < 200; ++i) {
        code += "def f" + std::to_string(i) + "():\n    return (1 + 2) * 3 - 4 + 5\n";
    }
    EXPECT_EQ(pythonTooNestedLine(code), 0);
    EXPECT_EQ(pythonTooNestedLine("s = f'((('\nt = 'it\\'s ((('\n"), 0);
}

TEST(PythonNesting, AcceptsLongFlatData) {
    using emboite::script::detail::pythonTooNestedLine;
    // An OLED picture: 1 024 numbers in one list, some negative.
    std::string bitmap = "picture = [";
    for (int i = 0; i < 1024; ++i) {
        bitmap += (i % 2 == 0 ? "0x1F, " : "-1, ");
    }
    bitmap += "]\n";
    EXPECT_EQ(pythonTooNestedLine(bitmap), 0);
    // Brackets inside texts and comments do not count; statements are counted one by one.
    EXPECT_EQ(pythonTooNestedLine("s = '" + std::string(1000, '(') + "'\n# " + std::string(1000, '[') + "\n"), 0);
    std::string many;
    for (int i = 0; i < 300; ++i) {
        many += "x = (1 + 2) * 3\n";
    }
    EXPECT_EQ(pythonTooNestedLine(many), 0);
    EXPECT_EQ(pythonTooNestedLine("s = \"\"\"\n" + std::string(1000, '(') + "\n\"\"\"\nx = 1\n"), 0);
}

TEST(ScriptLanguages, OnlyPythonAndJavaScriptAreScripts) {
    EXPECT_TRUE(emboite::script::isScript(ProgramLanguage::Python));
    EXPECT_TRUE(emboite::script::isScript(ProgramLanguage::JavaScript));
    EXPECT_FALSE(emboite::script::isScript(ProgramLanguage::Cpp));
    EXPECT_FALSE(emboite::script::isScript(ProgramLanguage::Blocks));
}

} // namespace
