// Parity of the two ways a project runs (audit #200): the Live interpreter (Interpreter against a
// recording Pins) and the generated sketch (built with the fake Arduino core of fake_arduino/,
// one program per example, see CMakeLists.txt). Both read the same inputs (parity_inputs.hpp);
// the outputs of each pin must change the same way at about the same time.
#include "parity_inputs.hpp"
#include "emboite/blocks.hpp"
#include "emboite/boards.hpp"
#include "emboite/live.hpp"
#include "emboite/process.hpp"
#include "emboite/project.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using std::chrono::milliseconds;

constexpr long long kDurationMs = 8000;
/// Changes after this are not compared: one side may stop just before the other.
constexpr long long kComparedMs = kDurationMs - 500;

struct Change {
    long long ms = 0;
    std::string value;
};
using Trace = std::map<std::string, std::vector<Change>>; ///< channel -> its changes, in time order

void add(Trace& trace, long long ms, const std::string& channel, const std::string& value, bool always = false) {
    auto& changes = trace[channel];
    if (!always && !changes.empty() && changes.back().value == value) {
        return;
    }
    changes.push_back({ms, value});
}

/// A buzzer stop is written when the tone starts, at its future time: later changes come before it.
void sortByTime(Trace& trace) {
    for (auto& [channel, changes] : trace) {
        std::stable_sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.ms < b.ms; });
    }
}

/// The board as the Live interpreter drives it, with the inputs of parity_inputs.hpp.
struct RecordingPins final : emboite::live::Pins {
    Trace trace;
    long long now = 0;
    long long busyMs = 0; ///< Time taken by the last call, as a board that answers once done.

    void setMode(int /*pin*/, emboite::live::PinMode /*mode*/) override {}
    void digitalWrite(int pin, bool high) override { add(trace, now, "pin" + std::to_string(pin), high ? "255" : "0"); }
    void analogWrite(int pin, int value) override {
        add(trace, now, "pin" + std::to_string(pin), std::to_string(std::clamp(value, 0, 255)));
    }
    bool digitalRead(int pin) override { return emboite::parity::digitalInput(pin, now); }
    int analogRead(int pin) override { return emboite::parity::analogInput(pin, now); }
    void tone(int pin, int frequency, int ms) override {
        add(trace, now, "tone" + std::to_string(pin), std::to_string(std::max(frequency, 0)));
        if (ms > 0) {
            add(trace, now + ms, "tone" + std::to_string(pin), "0");
        }
    }
    void servoWrite(int pin, int angle) override {
        add(trace, now, "servo" + std::to_string(pin), std::to_string(std::clamp(angle, 0, 180)));
    }
    /// The firmware answers once the motor has turned (LiveLink::stepper waits as long).
    void stepper(const std::array<int, 4>& /*pins*/, long steps, int rpm) override {
        busyMs = std::llabs(static_cast<long long>(steps)) * 60000LL /
                 (static_cast<long long>(std::clamp(rpm, 1, 15)) * emboite::live::kStepsPerTurn);
    }
    void digits(int /*clk*/, int /*dio*/, std::optional<long> /*number*/) override {}
    double distance(int /*trig*/, int /*echo*/) override { return emboite::parity::distanceInput(now); }
    std::optional<std::pair<double, double>> dht(int /*pin*/, int /*model*/) override { return std::nullopt; }
    void lcdLine(int /*row*/, const std::string& /*text*/) override {}
    void lcd16Line(const std::array<int, 6>& /*pins*/, int /*row*/, const std::string& /*text*/) override {}
    void oledLine(int /*row*/, const std::string& /*text*/) override {}
    void pixels(int /*pin*/, int /*count*/, int /*index*/, int /*red*/, int /*green*/, int /*blue*/) override {}
    void matrixRow(int /*din*/, int /*clk*/, int /*cs*/, int /*row*/, int /*bits*/) override {}
    void reset() override {}
};

Trace liveTrace(const emboite::project::Project& project) {
    const emboite::Board& board = *emboite::BoardDatabase::builtin().find(project.boardId);
    RecordingPins pins;
    emboite::live::Interpreter interpreter(project, emboite::BlockCatalog::builtin(), board, pins);
    for (long long ms = 0; ms <= kDurationMs && !interpreter.finished(); ms += 1 + pins.busyMs) {
        pins.now = ms;
        pins.busyMs = 0;
        interpreter.step(milliseconds(ms));
        for (const std::string& line : interpreter.takeOutput()) {
            add(pins.trace, ms, "serial", line, true);
        }
    }
    sortByTime(pins.trace);
    return pins.trace;
}

Trace sketchTrace(const std::string& example) {
    emboite::process::Command command;
    command.program = fs::path(EMBOITE_PARITY_DIR) / ("emb_parity_" + example + EMBOITE_EXE_SUFFIX);
    command.args = {std::to_string(kDurationMs)};
    command.timeout = milliseconds(60000);
    const auto output = emboite::process::run(command);
    EXPECT_TRUE(output.ok() && output.value().succeeded()) << example << ": the sketch did not run";
    Trace trace;
    if (!output.ok()) {
        return trace;
    }
    std::istringstream lines(output.value().out);
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        long long ms = 0;
        std::string channel;
        words >> ms >> channel;
        std::string value;
        std::getline(words >> std::ws, value);
        if (!value.empty() && value.back() == '\r') {
            value.pop_back();
        }
        add(trace, ms, channel, value, channel == "serial");
    }
    sortByTime(trace);
    return trace;
}

std::string describe(const std::vector<Change>& changes) {
    std::string text;
    for (const Change& change : changes) {
        text += " " + std::to_string(change.ms) + ":" + change.value;
    }
    return text;
}

/// Same changes, each at about the same time: the interpreter checks waits every millisecond and
/// a turn of loop() takes one, so the two sides drift a little over a long run.
void expectSame(const std::string& example, const std::set<std::string>& ignored) {
    const auto project = emboite::project::load(fs::path(EMBOITE_EXAMPLES_DIR) / example / "project.json");
    ASSERT_TRUE(project.ok()) << example;
    const Trace live = liveTrace(project.value());
    const Trace sketch = sketchTrace(example);
    std::set<std::string> channels;
    for (const Trace* trace : {&live, &sketch}) {
        for (const auto& [channel, changes] : *trace) {
            channels.insert(channel);
        }
    }
    for (const std::string& channel : channels) {
        if (ignored.count(channel) != 0) {
            continue;
        }
        const auto compared = [&](const Trace& trace) {
            std::vector<Change> kept;
            if (const auto found = trace.find(channel); found != trace.end()) {
                std::copy_if(found->second.begin(), found->second.end(), std::back_inserter(kept),
                             [](const Change& change) { return change.ms < kComparedMs; });
            }
            return kept;
        };
        const auto a = compared(live);
        const auto b = compared(sketch);
        std::string where = example;
        where.append(" ").append(channel).append("\n  live:  ").append(describe(a));
        where.append("\n  sketch:").append(describe(b));
        ASSERT_EQ(a.size(), b.size()) << where;
        for (std::size_t i = 0; i < a.size(); ++i) {
            EXPECT_EQ(a[i].value, b[i].value) << where;
            EXPECT_LE(std::llabs(a[i].ms - b[i].ms), 5 + a[i].ms / 100) << where;
        }
    }
}

TEST(Parity, Blink) { expectSame("blink", {}); }
TEST(Parity, TrafficLight) { expectSame("traffic-light", {}); }
TEST(Parity, ButtonLed) { expectSame("button-led", {}); }
TEST(Parity, JoystickLeds) { expectSame("joystick-leds", {}); }
TEST(Parity, MotionAlarm) { expectSame("motion-alarm", {}); }
TEST(Parity, ObstacleAlarm) { expectSame("obstacle-alarm", {}); }
// The sketch drives the stepper coils itself; the interpreter asks the firmware to turn it.
TEST(Parity, ParkingBarrier) { expectSame("parking-barrier", {"pin8", "pin9", "pin10", "pin11"}); }
// The sketch pulses the Trig pin itself; the interpreter asks the firmware for the distance.
TEST(Parity, DistanceAlarm) { expectSame("distance-alarm", {"pin12"}); }
TEST(Parity, ServoPotentiometer) { expectSame("servo-potentiometer", {}); }

} // namespace
