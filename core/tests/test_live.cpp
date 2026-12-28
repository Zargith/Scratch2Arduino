#include "test_directories.hpp"
#include "emboite/live.hpp"
#include "emboite/network.hpp"

#include <atomic>
#include <deque>
#include <filesystem>
#include <gtest/gtest.h>
#include <map>
#include <sstream>
#include <thread>
#include <algorithm>
#include <memory>
#include <random>
#include <system_error>

namespace {

using namespace emboite::project;
using emboite::BlockCatalog;
using emboite::live::Interpreter;
using emboite::live::PinMode;
using std::chrono::milliseconds;

/// Records what the interpreter does to the board; inputs are set by the test.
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
    int analogRead(int pin) override {
        if (!analogNoise.empty()) { // a floating input: values jumping around
            return analogNoise[noiseIndex++ % analogNoise.size()];
        }
        return analogInputs[pin];
    }
    std::vector<int> analogNoise;
    std::size_t noiseIndex = 0;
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
    double distance(int trig, int echo) override {
        log.push_back("U" + std::to_string(trig) + "/" + std::to_string(echo));
        return distanceCm;
    }
    std::optional<std::pair<double, double>> dht(int pin, int model) override {
        log.push_back("H" + std::to_string(pin) + "/" + std::to_string(model));
        return dhtValues;
    }
    void lcdLine(int row, const std::string& text) override { log.push_back("L" + std::to_string(row) + "=" + text); }
    void lcd16Line(const std::array<int, 6>& wiring, int row, const std::string& text) override {
        std::string entry = "C";
        for (const int pin : wiring) {
            entry += std::to_string(pin) + "/";
        }
        log.push_back(entry + std::to_string(row) + "=" + text);
    }
    void oledLine(int row, const std::string& text) override { log.push_back("O" + std::to_string(row) + "=" + text); }
    void pixels(int pin, int count, int index, int red, int green, int blue) override {
        log.push_back("N" + std::to_string(pin) + "/" + std::to_string(count) + "/" + std::to_string(index) + "=" +
                      std::to_string(red) + "," + std::to_string(green) + "," + std::to_string(blue));
    }
    void matrixRow(int din, int clk, int cs, int row, int bits) override {
        log.push_back("G" + std::to_string(din) + "/" + std::to_string(clk) + "/" + std::to_string(cs) + "/" +
                      std::to_string(row) + "=" + std::to_string(bits));
    }
    void reset() override { log.emplace_back("X"); }
    std::optional<std::string> phoneMessage() override {
        if (phone.empty()) {
            return std::nullopt;
        }
        std::string message = phone.front();
        phone.pop_front();
        return message;
    }
    void phoneSend(const std::string& text) override { log.push_back("Y=" + text); }
    void phoneModule(int rx, int tx) override { log.push_back("J" + std::to_string(rx) + "," + std::to_string(tx)); }
    std::deque<std::string> phone; ///< Messages the phone will send, oldest first.
    double distanceCm = 400;
    std::optional<std::pair<double, double>> dhtValues;

    std::vector<std::string> take() {
        auto result = std::move(log);
        log.clear();
        return result;
    }
};

Block block(std::string id, std::string type) {
    Block result;
    result.id = std::move(id);
    result.type = std::move(type);
    return result;
}

Block led(std::string id, const char* state) {
    Block result = block(std::move(id), "pins_builtin_led");
    result.fields["STATE"] = state;
    return result;
}

Block wait(std::string id, const char* seconds) {
    Block result = block(std::move(id), "control_wait");
    result.inputs["SECONDS"].value = seconds;
    return result;
}

Project withScript(Stack blocks) {
    Project project;
    project.boardId = "uno";
    project.scripts.push_back({0, 0, std::move(blocks)});
    return project;
}

Project blink(const char* seconds = "1") {
    Block forever = block("loop", "control_forever");
    forever.statements["SUBSTACK"] = {led("on", "ON"), wait("w1", "1"), led("off", "OFF"), wait("w2", seconds)};
    return withScript({block("hat", "events_when_program_starts"), forever});
}

const emboite::Board& uno() {
    return *emboite::BoardDatabase::builtin().find("uno");
}

TEST(Interpreter, BlinksWithoutBlockingBetweenSteps) {
    FakePins pins;
    Interpreter interpreter(blink(), BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M13O", "D13=1"}));
    EXPECT_EQ(interpreter.runningBlocks(), std::vector<std::string>{"w1"});
    interpreter.step(milliseconds(500));
    EXPECT_TRUE(pins.take().empty()); // still waiting
    interpreter.step(milliseconds(1000));
    EXPECT_EQ(pins.take(), std::vector<std::string>{"D13=0"});
    interpreter.step(milliseconds(2000)); // end of the turn: the loop gives way
    interpreter.step(milliseconds(2010));
    EXPECT_EQ(pins.take(), std::vector<std::string>{"D13=1"});
    EXPECT_FALSE(interpreter.finished());
}

TEST(Interpreter, RunsOneBlockPerStepWhenPaused) {
    FakePins pins;
    Interpreter interpreter(blink(), BlockCatalog::builtin(), uno(), pins);
    interpreter.setPaused(true);
    interpreter.step(milliseconds(0));
    EXPECT_TRUE(pins.take().empty()) << "paused: nothing runs";
    EXPECT_EQ(interpreter.runningBlocks(), std::vector<std::string>{"loop"}) << "the block that runs next";
    interpreter.step(milliseconds(5000));
    EXPECT_TRUE(pins.take().empty());

    interpreter.stepOnce(); // forever: enters the loop
    interpreter.step(milliseconds(5010));
    EXPECT_EQ(interpreter.runningBlocks(), std::vector<std::string>{"on"});
    interpreter.stepOnce();
    interpreter.step(milliseconds(5020));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M13O", "D13=1"}));
    EXPECT_EQ(interpreter.runningBlocks(), std::vector<std::string>{"w1"});
    interpreter.stepOnce(); // the wait of 1 s...
    interpreter.step(milliseconds(5030));
    interpreter.stepOnce(); // ...does not hold the next click
    interpreter.step(milliseconds(5040));
    EXPECT_EQ(pins.take(), std::vector<std::string>{"D13=0"});
    interpreter.stepOnce();
    interpreter.stepOnce(); // two clicks: second wait, then back to the top of the loop
    interpreter.step(milliseconds(5050));
    EXPECT_EQ(interpreter.runningBlocks(), std::vector<std::string>{"on"});
    EXPECT_TRUE(pins.take().empty());

    interpreter.setPaused(false); // runs freely again
    interpreter.step(milliseconds(5060));
    EXPECT_EQ(pins.take(), std::vector<std::string>{"D13=1"});
}

TEST(Interpreter, StepsTheScriptsInTurn) {
    Project project = withScript({block("hat", "events_when_program_starts"), led("a1", "ON"), led("a2", "OFF")});
    project.scripts.push_back({0, 0, {block("hat2", "events_when_program_starts"), led("b1", "ON")}});
    FakePins pins;
    Interpreter interpreter(project, BlockCatalog::builtin(), uno(), pins);
    interpreter.setPaused(true);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(interpreter.runningBlocks(), (std::vector<std::string>{"a1", "b1"}));
    interpreter.stepOnce();
    interpreter.step(milliseconds(10));
    EXPECT_EQ(interpreter.runningBlocks(), (std::vector<std::string>{"a2", "b1"}));
    interpreter.stepOnce();
    interpreter.step(milliseconds(20));
    EXPECT_EQ(interpreter.runningBlocks(), std::vector<std::string>{"a2"});
    interpreter.stepOnce();
    interpreter.step(milliseconds(30));
    EXPECT_TRUE(interpreter.finished());
}

TEST(WiringCheck, FindsInputsThatLookBadlyWired) {
    Block button = block("button", "sensors_button_pressed");
    button.fields["PIN"] = "2";
    Block light = block("light", "sensors_light");
    light.fields["PIN"] = "A0";
    Block distance = block("distance", "sensors_distance");
    distance.fields["TRIG_PIN"] = "7";
    distance.fields["ECHO_PIN"] = "8";
    Block temperature = block("temperature", "sensors_temperature");
    temperature.fields["PIN"] = "4";
    Block show = block("show", "serial_print");
    show.inputs["VALUE"].block = button;
    Block a = block("a", "serial_print");
    a.inputs["VALUE"].block = light;
    Block b = block("b", "serial_print");
    b.inputs["VALUE"].block = distance;
    Block c = block("c", "serial_print");
    c.inputs["VALUE"].block = temperature;
    Project project = withScript({block("hat", "events_when_program_starts"), show, a, b, c});
    Block loose = block("loose", "pins_digital_read"); // not attached: never checked
    loose.fields["PIN"] = "9";
    project.scripts.push_back({0, 0, {loose}});

    FakePins pins; // button input LOW (pressed), no echo, no DHT answer
    pins.analogNoise = {0, 900, 100, 1000, 50, 800};
    const auto hints = emboite::live::checkWiring(project, BlockCatalog::builtin(), uno(), pins, emboite::Language::English,
                                              milliseconds(0));
    ASSERT_EQ(hints.size(), 4U);
    EXPECT_NE(hints[0].message.find("pin 2 seems always pressed"), std::string::npos) << hints[0].message;
    EXPECT_EQ(hints[0].blockIds, std::vector<std::string>{"button"});
    EXPECT_NE(hints[1].message.find("pin A0 jump"), std::string::npos) << hints[1].message;
    EXPECT_NE(hints[2].message.find("Trig 7, Echo 8"), std::string::npos) << hints[2].message;
    EXPECT_NE(hints[3].message.find("DHT11 sensor on pin 4"), std::string::npos) << hints[3].message;
    const auto log = pins.take();
    EXPECT_NE(std::find(log.begin(), log.end(), "M2U"), log.end()) << "the button is read with its pull-up";
    EXPECT_EQ(std::find(log.begin(), log.end(), "M9I"), log.end()) << "loose blocks are not read";
}

TEST(WiringCheck, StaysQuietWhenTheValuesLookRight) {
    Block button = block("button", "sensors_button_pressed");
    button.fields["PIN"] = "2";
    Block pot = block("pot", "sensors_potentiometer");
    pot.fields["PIN"] = "A1";
    Block distance = block("distance", "sensors_distance");
    distance.fields["TRIG_PIN"] = "7";
    distance.fields["ECHO_PIN"] = "8";
    Block a = block("a", "serial_print");
    a.inputs["VALUE"].block = button;
    Block b = block("b", "serial_print");
    b.inputs["VALUE"].block = pot;
    Block c = block("c", "serial_print");
    c.inputs["VALUE"].block = distance;
    FakePins pins;
    pins.digitalInputs[2] = true; // released: HIGH through the pull-up
    pins.analogInputs[15] = 512;  // A1 on the Uno
    pins.distanceCm = 35;
    const auto hints = emboite::live::checkWiring(withScript({block("hat", "events_when_program_starts"), a, b, c}),
                                              BlockCatalog::builtin(), uno(), pins, emboite::Language::English, milliseconds(0));
    EXPECT_TRUE(hints.empty()) << hints.front().message;
}

TEST(Interpreter, PlaysATuneAndWaitsForTheEnd) {
    FakePins pins;
    Block note = block("note", "sound_note");
    note.fields["NOTE"] = "440";
    Block play = block("play", "sound_play_tone");
    play.fields["PIN"] = "8";
    play.inputs["FREQUENCY"].block = note;
    play.inputs["SECONDS"].value = "0,5";
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), play, led("off", "OFF")}),
                            BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), std::vector<std::string>{"T8=440/500"});
    interpreter.step(milliseconds(400));
    EXPECT_TRUE(pins.take().empty()); // the sound is still playing
    interpreter.step(milliseconds(500));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M13O", "D13=0"}));
}

// Audit #291: a wait of 1e20 seconds is a day at most (converting it as it was was undefined).
TEST(Interpreter, CapsAHugeWaitToADay) {
    FakePins pins;
    Interpreter interpreter(
        withScript({block("hat", "events_when_program_starts"), wait("w", "1e20"), led("on", "ON")}),
        BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    interpreter.step(std::chrono::hours(23));
    EXPECT_TRUE(pins.take().empty());
    interpreter.step(std::chrono::hours(25));
    EXPECT_FALSE(pins.take().empty());
}

TEST(Interpreter, DrivesComponents) {
    FakePins pins;
    Block rgb = block("rgb", "lights_rgb_color");
    rgb.fields = {{"RED_PIN", "9"}, {"GREEN_PIN", "10"}, {"BLUE_PIN", "11"}, {"COLOR", "YELLOW"}};
    Block servo = block("servo", "motors_servo_write");
    servo.fields["PIN"] = "3";
    servo.inputs["ANGLE"].value = "250";
    Block motor = block("motor", "motors_dc_run");
    motor.fields = {{"EN_PIN", "6"}, {"IN1_PIN", "7"}, {"IN2_PIN", "4"}, {"DIRECTION", "BACKWARD"}};
    motor.inputs["SPEED"].value = "50";
    Block stop = block("stop", "motors_dc_stop");
    stop.fields = {{"EN_PIN", "6"}, {"IN1_PIN", "7"}, {"IN2_PIN", "4"}};
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), rgb, servo, motor, stop}),
                            BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M9O", "P9=255", "M10O", "P10=160", "M11O", "P11=0", "S3=180",
                                                     "M6O", "M7O", "M4O", "D7=0", "D4=1", "P6=127", "D7=0", "D4=0",
                                                     "P6=0"}));
    EXPECT_TRUE(interpreter.finished());
}

TEST(Interpreter, ReadsSensors) {
    FakePins pins;
    pins.distanceCm = 12.5;
    pins.analogInputs[14] = 1023;
    pins.digitalInputs[2] = false; // pressed: wired to GND
    const auto setter = [](const char* id, const char* variable, Block value) {
        Block set = block(id, "variables_set");
        set.fields["VARIABLE"] = variable;
        set.inputs["VALUE"].block = std::move(value);
        return set;
    };
    Block distance = block("distance", "sensors_distance");
    distance.fields = {{"TRIG_PIN", "12"}, {"ECHO_PIN", "11"}};
    Block knob = block("knob", "sensors_potentiometer");
    knob.fields["PIN"] = "A0";
    Block button = block("button", "sensors_button_pressed");
    button.fields["PIN"] = "2";
    Project project = withScript({block("hat", "events_when_program_starts"), setter("s1", "d", distance),
                                  setter("s2", "k", knob), setter("s3", "b", button)});
    project.variables = {{"d", "d", 0}, {"k", "k", 0}, {"b", "b", 0}};
    Interpreter interpreter(project, BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"U12/11", "M14I", "M2U"}));
    EXPECT_DOUBLE_EQ(interpreter.variables().at("d"), 12.5);
    EXPECT_DOUBLE_EQ(interpreter.variables().at("k"), 100);
    EXPECT_DOUBLE_EQ(interpreter.variables().at("b"), 1);
    EXPECT_DOUBLE_EQ(interpreter.readings().at("11"), 12.5);
    EXPECT_DOUBLE_EQ(interpreter.readings().at("A0"), 100);
}

TEST(Interpreter, ReadsTheJoystickAndTheMotionAndObstacleSensors) {
    FakePins pins;
    pins.analogInputs[14] = 1023; // A0: pushed fully right
    pins.analogInputs[15] = 100;  // A1: pushed up
    pins.digitalInputs[2] = false; // SW pressed (to GND)
    pins.digitalInputs[3] = true;  // PIR: motion
    pins.digitalInputs[4] = true;  // obstacle sensor: nothing in front (HIGH)
    const auto set = [](const char* id, const char* variable, Block value) {
        Block result = block(id, "variables_set");
        result.fields["VARIABLE"] = variable;
        result.inputs["VALUE"].block = std::move(value);
        return result;
    };
    const auto joystick = [](const char* id, const char* type, std::map<std::string, std::string> fields) {
        Block result = block(id, type);
        result.fields = std::move(fields);
        result.fields.insert({{"X_PIN", "A0"}, {"Y_PIN", "A1"}, {"SW_PIN", "2"}});
        return result;
    };
    Block motion = block("m", "sensors_motion");
    motion.fields["PIN"] = "3";
    Block obstacle = block("o", "sensors_obstacle");
    obstacle.fields["PIN"] = "4";
    Project project = withScript({block("hat", "events_when_program_starts"),
                                  set("s1", "x", joystick("j1", "sensors_joystick", {{"AXIS", "X"}})),
                                  set("s2", "up", joystick("j2", "sensors_joystick_direction", {{"DIRECTION", "UP"}})),
                                  set("s3", "left", joystick("j3", "sensors_joystick_direction", {{"DIRECTION", "LEFT"}})),
                                  set("s4", "sw", joystick("j4", "sensors_joystick_pressed", {})),
                                  set("s5", "motion", motion), set("s6", "near", obstacle)});
    project.variables = {{"x", "x", 0}, {"up", "up", 0}, {"left", "left", 0}, {"sw", "sw", 0}, {"motion", "motion", 0}, {"near", "near", 0}};
    Interpreter interpreter(project, BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_DOUBLE_EQ(interpreter.variables().at("x"), 100);
    EXPECT_DOUBLE_EQ(interpreter.variables().at("up"), 1);
    EXPECT_DOUBLE_EQ(interpreter.variables().at("left"), 0);
    EXPECT_DOUBLE_EQ(interpreter.variables().at("sw"), 1);
    EXPECT_DOUBLE_EQ(interpreter.variables().at("motion"), 1);
    EXPECT_DOUBLE_EQ(interpreter.variables().at("near"), 0);
    const auto sent = pins.take();
    for (const char* mode : {"M2U", "M3I", "M4U"}) {
        EXPECT_NE(std::find(sent.begin(), sent.end(), mode), sent.end()) << mode;
    }
}

TEST(Interpreter, ShowsNumbersOnTheFourDigitDisplay) {
    FakePins pins;
    Block show = block("show", "display_digits_show");
    show.fields = {{"CLK_PIN", "6"}, {"DIO_PIN", "7"}};
    show.inputs["VALUE"].value = "41.6";
    Block clear = block("clear", "display_digits_clear");
    clear.fields = {{"CLK_PIN", "6"}, {"DIO_PIN", "7"}};
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), show, clear}), BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"F6,7=42", "F6,7=-"}));
}

// As in the sketch: "set pixel 0" lights nothing (the board's index 0 means "all", for "fill" only).
TEST(Interpreter, SetPixelZeroLightsNothingWhileFillLightsAll) {
    FakePins pins;
    Block zero = block("zero", "lights_neopixel_set");
    zero.fields = {{"PIN", "5"}, {"COLOR", "GREEN"}};
    zero.inputs["COUNT"].value = "12";
    zero.inputs["INDEX"].value = "0";
    Block fill = block("fill", "lights_neopixel_fill");
    fill.fields = {{"PIN", "5"}, {"COLOR", "BLUE"}};
    fill.inputs["COUNT"].value = "12";
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), zero, fill}), BlockCatalog::builtin(),
                            uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"N5/12/0=0,0,255"})); // only the fill
}

TEST(Interpreter, TurnsAStepperMotorByDegrees) {
    FakePins pins;
    Block turn = block("turn", "motors_stepper_turn");
    turn.fields = {{"IN1_PIN", "4"}, {"IN2_PIN", "5"}, {"IN3_PIN", "6"}, {"IN4_PIN", "7"}};
    turn.inputs["DEGREES"].value = "-180";
    turn.inputs["RPM"].value = "12";
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), turn}), BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"Q4,5,6,7=-1024@12"}));
}

// As in the sketch, a wait after a turn starts once the motor has turned (audit #200): the step's
// time was taken before the board's answer, so the wait was cut by the time of the move.
TEST(Interpreter, WaitsAfterAStepperMotorTurnHasEnded) {
    FakePins pins;
    Block turn = block("turn", "motors_stepper_turn");
    turn.fields = {{"IN1_PIN", "4"}, {"IN2_PIN", "5"}, {"IN3_PIN", "6"}, {"IN4_PIN", "7"}};
    turn.inputs["DEGREES"].value = "90"; // 512 steps at 12 turns a minute: 1250 ms
    turn.inputs["RPM"].value = "12";
    Interpreter interpreter(
        withScript({block("hat", "events_when_program_starts"), turn, wait("w", "1"), led("on", "ON")}),
        BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"Q4,5,6,7=512@12"}));
    interpreter.step(milliseconds(1250));
    interpreter.step(milliseconds(2249));
    EXPECT_TRUE(pins.take().empty());
    interpreter.step(milliseconds(2250));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M13O", "D13=1"}));
}

TEST(Interpreter, CallsFunctionsAndComesBack) {
    FakePins pins;
    Block call = block("call", "functions_call");
    call.fields["FUNCTION"] = "f";
    Project project = withScript({block("hat", "events_when_program_starts"), call, led("after", "OFF")});
    project.functions = {{"f", "blink", {}}};
    Block define = block("define", "functions_define");
    define.fields["FUNCTION"] = "f";
    project.scripts.push_back({300, 0, {define, led("on", "ON"), wait("w", "1")}});
    Interpreter interpreter(project, BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M13O", "D13=1"}));
    EXPECT_EQ(interpreter.runningBlocks(), std::vector<std::string>{"w"});
    // The function changes while it waits: the script keeps its place.
    project.scripts[1].blocks.push_back(led("added", "ON"));
    interpreter.update(project);
    interpreter.step(milliseconds(1000));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"D13=1", "D13=0"}));
    EXPECT_TRUE(interpreter.finished());
}

TEST(Interpreter, GivesEachFunctionTheNumbersOfItsCall) {
    FakePins pins;
    const auto input = [](const char* id) {
        Block result = block(id, "functions_parameter");
        result.fields["NAME"] = "n";
        return result;
    };
    const auto set = [](const char* id, const char* variable, Block value) {
        Block result = block(id, "variables_set");
        result.fields["VARIABLE"] = variable;
        result.inputs["VALUE"].block = std::move(value);
        return result;
    };
    // f(n): v = n, then g(n + 1); g(n): w = n. Each function reads its own "n".
    Block plusOne = block("plus", "operators_add");
    plusOne.inputs["NUM1"].block = input("n1");
    plusOne.inputs["NUM2"].value = "1";
    Block callG = block("callG", "functions_call");
    callG.fields["FUNCTION"] = "g";
    callG.inputs["ARG1"].block = plusOne;
    Block callF = block("callF", "functions_call");
    callF.fields["FUNCTION"] = "f";
    callF.inputs["ARG1"].value = "4";
    Project project = withScript({block("hat", "events_when_program_starts"), callF, set("after", "v2", input("n3"))});
    project.variables = {{"v", "v", 0}, {"w", "w", 0}, {"v2", "v2", -1}};
    project.functions = {{"f", "f", {"n"}}, {"g", "g", {"n"}}};
    Block defineF = block("defineF", "functions_define");
    defineF.fields["FUNCTION"] = "f";
    Block defineG = block("defineG", "functions_define");
    defineG.fields["FUNCTION"] = "g";
    project.scripts.push_back({300, 0, {defineF, set("setV", "v", input("n0")), callG}});
    project.scripts.push_back({600, 0, {defineG, set("setW", "w", input("n2"))}});
    Interpreter interpreter(project, BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_TRUE(interpreter.finished());
    EXPECT_DOUBLE_EQ(interpreter.variables().at("v"), 4);
    EXPECT_DOUBLE_EQ(interpreter.variables().at("w"), 5);
    EXPECT_DOUBLE_EQ(interpreter.variables().at("v2"), 0) << "outside a function an input is 0";
}

TEST(Interpreter, DrivesScreensStripsAndMatrices) {
    FakePins pins;
    Block knob = block("knob", "sensors_potentiometer");
    knob.fields["PIN"] = "A0";
    Block lcd = block("lcd", "display_lcd_print");
    lcd.fields["LINE"] = "2";
    lcd.inputs["TEXT"].block = knob;
    Block oled = block("oled", "display_oled_print");
    oled.fields["LINE"] = "8";
    oled.inputs["TEXT"].value = "Été";
    Block fill = block("fill", "lights_neopixel_fill");
    fill.fields = {{"PIN", "5"}, {"COLOR", "BLUE"}};
    fill.inputs["COUNT"].value = "12";
    Block one = block("one", "lights_neopixel_set");
    one.fields = {{"PIN", "5"}, {"COLOR", "GREEN"}};
    one.inputs["COUNT"].value = "12";
    one.inputs["INDEX"].value = "13"; // outside the strip: nothing happens
    Block show = block("show", "lights_matrix_show");
    show.fields["IMAGE"] = "CROSS";
    Block dot = block("dot", "lights_matrix_dot");
    dot.fields["STATE"] = "OFF";
    dot.inputs["X"].value = "1";
    dot.inputs["Y"].value = "1";
    pins.analogInputs[14] = 1023;
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), lcd, oled,
                                        block("clear", "display_lcd_clear"), fill, one, show, dot}),
                            BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    const std::vector<std::string> expected{"M14I", "L2=100", "O8=Été", "L0=", "N5/12/0=0,0,255", "M12O", "M11O",
                                            "M10O", "G12/11/10/1=129", "G12/11/10/2=66", "G12/11/10/3=36",
                                            "G12/11/10/4=24", "G12/11/10/5=24", "G12/11/10/6=36", "G12/11/10/7=66",
                                            "G12/11/10/8=129", "G12/11/10/1=1"};
    EXPECT_EQ(pins.take(), expected);
}

TEST(Interpreter, DrivesA16PinLcd) {
    FakePins pins;
    Block print = block("print", "display_lcd16_print");
    print.fields = {{"LINE", "2"}, {"RS_PIN", "2"}, {"E_PIN", "3"}, {"D4_PIN", "4"}, {"D5_PIN", "5"}, {"D6_PIN", "6"},
                    {"D7_PIN", "A0"}};
    print.inputs["TEXT"].value = "Été";
    Block clear = block("clear", "display_lcd16_clear"); // default wiring
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), print, clear}),
                            BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"C2/3/4/5/6/14/2=Été", "C12/11/10/9/8/7/0="}));
}

TEST(Interpreter, KeepsTheLastGoodDhtReading) {
    FakePins pins;
    Block temperature = block("t", "sensors_temperature");
    temperature.fields = {{"MODEL", "DHT22"}, {"PIN", "3"}};
    Block set = block("set", "variables_set");
    set.fields["VARIABLE"] = "t";
    set.inputs["VALUE"].block = temperature;
    Block forever = block("loop", "control_forever");
    forever.statements["SUBSTACK"] = {set};
    Project project = withScript({block("hat", "events_when_program_starts"), forever});
    project.variables = {{"t", "t", 0}};
    pins.dhtValues = std::pair{21.5, 40.0};
    Interpreter interpreter(project, BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_DOUBLE_EQ(interpreter.variables().at("t"), 21.5);
    pins.dhtValues.reset(); // no answer this time
    interpreter.step(milliseconds(10));
    EXPECT_DOUBLE_EQ(interpreter.variables().at("t"), 21.5);
    EXPECT_DOUBLE_EQ(interpreter.readings().at("3 (%)"), 40);
    EXPECT_EQ(pins.take().front(), "H3/22");
}

TEST(Interpreter, RepeatsAndFinishes) {
    FakePins pins;
    Block repeat = block("repeat", "control_repeat");
    repeat.inputs["TIMES"].value = "3";
    repeat.statements["SUBSTACK"] = {led("on", "ON")};
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), repeat, led("off", "OFF")}),
                            BlockCatalog::builtin(), uno(), pins);
    for (int i = 0; i < 10 && !interpreter.finished(); ++i) {
        interpreter.step(milliseconds(i));
    }
    EXPECT_TRUE(interpreter.finished());
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M13O", "D13=1", "D13=1", "D13=1", "D13=0"}));
}

TEST(Interpreter, ReadsInputsForConditions) {
    FakePins pins;
    Block read = block("read", "pins_digital_read");
    read.fields["PIN"] = "2";
    Block write = block("write", "pins_digital_write");
    write.fields = {{"PIN", "7"}, {"STATE", "HIGH"}};
    Block until = block("until", "control_wait_until");
    until.inputs["CONDITION"].block = read;
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), until, write}), BlockCatalog::builtin(),
                            uno(), pins);
    interpreter.step(milliseconds(0));
    interpreter.step(milliseconds(10));
    EXPECT_EQ(pins.take(), std::vector<std::string>{"M2I"}); // waiting for the button
    EXPECT_EQ(interpreter.runningBlocks(), std::vector<std::string>{"until"});
    pins.digitalInputs[2] = true;
    interpreter.step(milliseconds(20));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M7O", "D7=1"}));
    EXPECT_TRUE(interpreter.finished());
}

TEST(Interpreter, ReadsAButtonWithPullupAsLow) {
    FakePins pins;
    Block mode = block("mode", "pins_set_mode");
    mode.fields = {{"PIN", "2"}, {"MODE", "INPUT_PULLUP"}};
    Block read = block("read", "pins_digital_read");
    read.fields = {{"PIN", "2"}, {"STATE", "LOW"}};
    Block write = block("write", "pins_digital_write");
    write.fields = {{"PIN", "7"}, {"STATE", "HIGH"}};
    Block until = block("until", "control_wait_until");
    until.inputs["CONDITION"].block = read;
    pins.digitalInputs[2] = true; // released: the pull-up keeps the pin HIGH
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), mode, until, write}),
                            BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    interpreter.step(milliseconds(10));
    EXPECT_EQ(pins.take(), std::vector<std::string>{"M2U"}); // reading keeps the pull-up
    pins.digitalInputs[2] = false; // pressed
    interpreter.step(milliseconds(20));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M7O", "D7=1"}));
    EXPECT_TRUE(interpreter.finished());
}

TEST(Interpreter, SetsAPlainInputAfterAPullup) {
    FakePins pins;
    Block pullup = block("pullup", "pins_set_mode");
    pullup.fields = {{"PIN", "3"}, {"MODE", "INPUT_PULLUP"}};
    Block plain = block("plain", "pins_set_mode");
    plain.fields = {{"PIN", "3"}, {"MODE", "INPUT"}};
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), pullup, plain}),
                            BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M3U", "M3I"}));
}

TEST(Interpreter, WritesLinesAndRecordsReadings) {
    FakePins pins;
    pins.analogInputs[14] = 512; // A0 on an Uno
    Block text = block("text", "serial_print");
    text.inputs["VALUE"].value = "mesure";
    Block analog = block("analog", "pins_analog_read");
    analog.fields["PIN"] = "A0";
    Block value = block("value", "serial_print");
    value.inputs["VALUE"].block = analog;
    Block divide = block("divide", "operators_divide");
    divide.inputs["NUM1"].value = "1";
    divide.inputs["NUM2"].value = "3";
    Block third = block("third", "serial_print");
    third.inputs["VALUE"].block = divide;
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), text, value, third}),
                            BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(interpreter.takeOutput(), (std::vector<std::string>{"mesure", "512", "0.33"}));
    EXPECT_TRUE(interpreter.takeOutput().empty());
    EXPECT_EQ(interpreter.readings(), (std::map<std::string, double>{{"A0", 512}}));
}

TEST(Interpreter, ComputesWithVariables) {
    FakePins pins;
    Project project;
    project.boardId = "uno";
    project.variables.push_back({"v", "level", 10});
    Block get = block("get", "variables_get");
    get.fields["VARIABLE"] = "v";
    Block analog = block("analog", "pins_analog_read");
    analog.fields["PIN"] = "A0";
    Block map = block("map", "operators_map");
    map.inputs["VALUE"].block = analog;
    map.inputs["FROM_LOW"].value = "0";
    map.inputs["FROM_HIGH"].value = "1023";
    map.inputs["TO_LOW"].value = "0";
    map.inputs["TO_HIGH"].value = "255";
    Block change = block("change", "variables_change");
    change.fields["VARIABLE"] = "v";
    change.inputs["VALUE"].block = map;
    Block pwm = block("pwm", "pins_analog_write");
    pwm.fields["PIN"] = "9";
    pwm.inputs["VALUE"].block = get;
    project.scripts.push_back({0, 0, {block("hat", "events_when_program_starts"), change, pwm}});
    pins.analogInputs[14] = 1023; // A0 is pin 14 on an Uno
    Interpreter interpreter(project, BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_DOUBLE_EQ(interpreter.variables().at("v"), 265);
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M14I", "M9O", "P9=255"})); // clamped to 255
}

TEST(Interpreter, RunsScriptsSideBySide) {
    FakePins pins;
    Project project = blink();
    Block forever = block("loop2", "control_forever");
    Block write = block("write", "pins_digital_write");
    write.fields = {{"PIN", "7"}, {"STATE", "HIGH"}};
    forever.statements["SUBSTACK"] = {write, wait("w3", "0.5")};
    project.scripts.push_back({300, 0, {block("hat2", "events_when_program_starts"), forever}});
    Interpreter interpreter(project, BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M13O", "D13=1", "M7O", "D7=1"}));
    EXPECT_EQ(interpreter.runningBlocks(), (std::vector<std::string>{"w1", "w3"}));
}

TEST(Interpreter, ChangesTakeEffectWithoutRestarting) {
    FakePins pins;
    Project project = blink("1");
    project.variables.push_back({"v", "count", 0});
    Interpreter interpreter(project, BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0)); // LED on, waiting in w1
    (void)pins.take();

    // The child changes the second wait to 0.2 s while the board runs.
    Project edited = blink("0.2");
    edited.variables = project.variables;
    interpreter.update(edited);
    EXPECT_EQ(interpreter.runningBlocks(), std::vector<std::string>{"w1"}); // same place
    interpreter.step(milliseconds(1000)); // the wait started before the change ends as planned
    EXPECT_EQ(pins.take(), std::vector<std::string>{"D13=0"});
    interpreter.step(milliseconds(1200)); // the new duration of w2 is used
    interpreter.step(milliseconds(1210));
    EXPECT_EQ(pins.take(), std::vector<std::string>{"D13=1"});
}

// A variable the blocks no longer declare leaves the Live panel (audit #292).
TEST(Interpreter, DropsTheVariablesTheNewBlocksNoLongerDeclare) {
    FakePins pins;
    Project project = blink("1");
    project.variables.push_back({"v", "count", 5});
    project.variables.push_back({"w", "gone", 7});
    Interpreter interpreter(project, BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    Project edited = blink("1");
    edited.variables = {project.variables[0]};
    interpreter.update(edited);
    EXPECT_EQ(interpreter.variables().count("w"), 0u);
    EXPECT_EQ(interpreter.variables().at("v"), 5);
}

// A sensor that stops answering during the session is told once, as a wiring hint (audit #292).
TEST(Interpreter, TellsADhtThatStopsAnswering) {
    FakePins pins;
    pins.dhtValues = std::pair{21.0, 40.0};
    Block temperature = block("temperature", "sensors_temperature");
    temperature.fields["PIN"] = "4";
    Block show = block("show", "serial_print");
    show.inputs["VALUE"].block = temperature;
    Block forever = block("forever", "control_forever");
    forever.statements["SUBSTACK"] = {show};
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), forever}), BlockCatalog::builtin(),
                            uno(), pins);
    for (int i = 0; i < 3; ++i) {
        interpreter.step(milliseconds(i));
    }
    EXPECT_TRUE(interpreter.takeDeadSensors().empty());
    pins.dhtValues.reset(); // the wire comes loose
    for (int i = 3; i < 12; ++i) {
        interpreter.step(milliseconds(i));
    }
    const auto dead = interpreter.takeDeadSensors();
    ASSERT_EQ(dead.size(), 1u);
    EXPECT_TRUE(dead[0].dht);
    EXPECT_EQ(dead[0].pin, 4);
    EXPECT_TRUE(interpreter.takeDeadSensors().empty());
}

TEST(Interpreter, RestartsAScriptWhoseBlocksDisappeared) {
    FakePins pins;
    Interpreter interpreter(blink(), BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    (void)pins.take();
    Project other = withScript({block("hat", "events_when_program_starts"), led("solo", "OFF")});
    interpreter.update(other);
    interpreter.step(milliseconds(10));
    EXPECT_EQ(pins.take(), std::vector<std::string>{"D13=0"});
    EXPECT_TRUE(interpreter.finished());
}

/// Answers like the EMB live firmware.
struct FakeFirmware final : emboite::serial::LineTransport {
    std::deque<std::string> pending{std::string(emboite::live::kHello)};
    std::vector<std::string> received;
    bool silent = false;
    std::string greeting{emboite::live::kHello}; ///< Answer to "?".
    std::string joined; ///< Address on the home network ("" while not joined).
    std::string phoneSays; ///< Next message of the phone ("" for none).
    std::string module = "-"; ///< HC-05 / HC-06 module settings: "<rx> <tx> <baud>", "-" for none.
    std::string boardPassword{emboite::live::kDefaultBoardPassword}; ///< Of its own Wi-Fi network (V, Z).
    bool unlocked = false; ///< A Bluetooth link (not usb) refuses every command but ? and Z until the right Z.
    bool usb = true; ///< False: reached over Bluetooth or Wi-Fi, where the firmware refuses V.
    int refusedPin = -1; ///< The firmware refuses "D <this pin> ..." (a pin the board does not have).

    emboite::Status writeLine(std::string_view line) override {
        received.emplace_back(line);
        if (silent) {
            return emboite::success();
        }
        std::istringstream words{std::string(line)};
        std::string command;
        int pin = 0;
        words >> command >> pin;
        if (!usb && !unlocked && command != "?" && command != "Z") {
            pending.emplace_back("! locked"); // as bluetoothAccepted() in the firmware
        } else if (command == "?") {
            pending.push_back(greeting);
        } else if (command == "D" && pin == refusedPin) {
            pending.push_back("! " + std::string(line));
        } else if (command == "R") {
            pending.push_back("r " + std::to_string(pin) + " 1");
        } else if (command == "A") {
            pending.push_back("a " + std::to_string(pin) + " 512");
        } else if (command == "H") {
            pending.push_back("h " + std::to_string(pin) + " 215 -9999");
        } else if (command == "U") {
            pending.push_back("u " + std::to_string(pin) + " 1234");
        } else if (command == "B") {
            pending.emplace_back(phoneSays.empty() ? "b" : "b " + phoneSays);
            phoneSays.clear();
        } else if (command == "K") {
            pending.push_back("k " + module);
        } else if (command == "J") {
            module = line.size() > 2 ? std::string(line.substr(2)) : "-";
            pending.emplace_back("ok");
        } else if (command == "Z") {
            unlocked = line == "Z " + boardPassword;
            pending.emplace_back(unlocked ? "ok" : "! password");
        } else if (command == "V" && !usb) {
            pending.emplace_back("! usb");
        } else if (command == "V") {
            boardPassword = line.size() > 2 ? std::string(line.substr(2)) : std::string(emboite::live::kDefaultBoardPassword);
            pending.emplace_back("ok");
        } else if (command == "I") {
            pending.push_back(joined.empty() ? "i Emboite-1A2B 192.168.4.1 -" : "i Emboite-1A2B 192.168.4.1 " + joined);
        } else {
            pending.emplace_back("ok");
        }
        return emboite::success();
    }

    emboite::Result<std::optional<std::string>> readLine(milliseconds /*timeout*/) override {
        if (pending.empty()) {
            return std::optional<std::string>();
        }
        std::string line = pending.front();
        pending.pop_front();
        return std::optional<std::string>(line);
    }
};

// A long move is sent in pieces of half a second, so Stop is felt between two (audit #287).
TEST(LiveLink, SendsALongStepperMoveInPiecesAndStopsBetweenThem) {
    FakeFirmware firmware;
    std::atomic<bool> stop{false};
    emboite::live::LiveLink link(firmware);
    link.setStop(&stop);
    ASSERT_TRUE(link.handshake().ok());
    link.stepper({8, 9, 10, 11}, -20480, 15); // 15 rpm: 512 steps a second, pieces of 256
    long total = 0;
    int pieces = 0;
    for (const std::string& line : firmware.received) {
        if (line.rfind("Q ", 0) == 0) {
            ++pieces;
            total += std::stol(line.substr(line.find_last_of(' ', line.size() - 4) + 1)); // the steps field
        }
    }
    EXPECT_GE(pieces, 80);
    EXPECT_EQ(total, -20480);

    firmware.received.clear();
    stop = true; // Stop raised: nothing more is sent
    link.stepper({8, 9, 10, 11}, 20480, 15);
    EXPECT_TRUE(firmware.received.empty());
    EXPECT_FALSE(link.hasError());
}

TEST(LiveLink, SendsOnlyOnePieceOfAStepperMoveTheBoardRefuses) {
    FakeFirmware firmware;
    firmware.refusedPin = -1;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    firmware.pending.emplace_back("! Q 8 9 10 11 256 15"); // the refusal answers the first piece
    link.stepper({8, 9, 10, 11}, 20480, 15);
    int pieces = 0;
    for (const std::string& line : firmware.received) {
        pieces += line.rfind("Q ", 0) == 0 ? 1 : 0;
    }
    EXPECT_EQ(pieces, 1);
}

TEST(LiveLink, StopEndsTheWaitForAnAnswerWithoutABoardError) {
    FakeFirmware firmware;
    std::atomic<bool> stop{false};
    emboite::live::LiveLink link(firmware);
    link.setStop(&stop);
    ASSERT_TRUE(link.handshake().ok());
    firmware.silent = true;
    stop = true;
    EXPECT_FALSE(link.digitalRead(2));
    EXPECT_FALSE(link.hasError()) << "Stop is not a board that does not answer";
}

TEST(WiringCheck, StopsAtOnceWhenStopIsAsked) {
    Block button = block("button", "pins_digital_read");
    button.fields["PIN"] = "2";
    Block show = block("show", "serial_print");
    show.inputs["VALUE"].block = button;
    const Project project = withScript({block("hat", "events_when_program_starts"), show});
    FakePins pins;
    std::atomic<bool> stop{true};
    const auto hints = emboite::live::checkWiring(project, BlockCatalog::builtin(), uno(), pins, emboite::Language::English,
                                              milliseconds(0), &stop);
    EXPECT_TRUE(hints.empty());
}

TEST(LiveLink, SetsUpTheWifiOfAnEsp32) {
    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    auto state = link.networkState();
    ASSERT_TRUE(state.ok());
    EXPECT_EQ(state.value().accessPoint, "Emboite-1A2B");
    EXPECT_EQ(state.value().accessPointAddress, "192.168.4.1");
    EXPECT_EQ(state.value().address, "");
    // Line breaks and tabs cannot be sent: they would cut the command.
    ASSERT_TRUE(link.joinNetwork("Box de\tla maison", "mot\nde passe").ok());
    EXPECT_EQ(firmware.received.back(), "W Box dela maison\tmotde passe");
    firmware.joined = "192.168.1.42";
    EXPECT_EQ(link.networkState().value().address, "192.168.1.42");
}

TEST(LiveLink, SetsAndGivesThePasswordOfTheBoardsNetwork) {
    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    ASSERT_TRUE(link.setBoardPassword("robot-de-lea").ok());
    EXPECT_EQ(firmware.received.back(), "V robot-de-lea");
    ASSERT_TRUE(link.setBoardPassword("").ok()); // back to the default one
    EXPECT_EQ(firmware.received.back(), "V");
    EXPECT_FALSE(link.setBoardPassword("court").ok()); // never sent: the board would refuse it
    firmware.usb = false;
    const auto refused = link.setBoardPassword("robot-de-lea"); // a Bluetooth serial port: not USB
    ASSERT_TRUE(refused.ok());
    EXPECT_FALSE(refused.value());
    EXPECT_EQ(firmware.received.back(), "V robot-de-lea");

    EXPECT_TRUE(link.unlock("emboite-live").ok());
    const auto wrong = link.unlock("autre-mot-de-passe");
    ASSERT_FALSE(wrong.ok());
    EXPECT_EQ(wrong.error().code, emboite::ErrorCode::WrongBoardPassword);
}

TEST(LiveLink, KnowsWhatABoardPasswordCanBe) {
    using emboite::live::isBoardPassword;
    EXPECT_TRUE(isBoardPassword("emboite-live"));
    EXPECT_TRUE(isBoardPassword("12345678"));
    EXPECT_TRUE(isBoardPassword("mot de passe !"));
    EXPECT_TRUE(isBoardPassword(std::string(63, 'a')));
    EXPECT_FALSE(isBoardPassword("1234567"));           // WPA2: 8 at least
    EXPECT_FALSE(isBoardPassword(std::string(64, 'a'))); // 63 at most
    EXPECT_FALSE(isBoardPassword("éléphant-rose"));     // printable ASCII only
    EXPECT_FALSE(isBoardPassword("tab\there!"));
}

TEST(LiveLink, SavesTheBluetoothModuleOnTheBoard) {
    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    EXPECT_EQ(link.bluetoothModule().value(), std::nullopt);
    ASSERT_TRUE(link.setBluetoothModule(emboite::live::BluetoothModule{10, 11, 9600}).ok());
    EXPECT_EQ(firmware.received.back(), "J 10 11 9600");
    EXPECT_EQ(link.bluetoothModule().value(), std::optional(emboite::live::BluetoothModule{10, 11, 9600}));
    ASSERT_TRUE(link.setBluetoothModule(std::nullopt).ok());
    EXPECT_EQ(firmware.received.back(), "J");
    EXPECT_EQ(link.bluetoothModule().value(), std::nullopt);
    // An ESP32 has no module: its firmware does not know the command.
    firmware.pending.clear();
    firmware.silent = true;
    firmware.pending.emplace_back("! K");
    EXPECT_EQ(link.bluetoothModule().value(), std::nullopt);
}

TEST(LiveLink, ChecksThePinsOfTheBluetoothModule) {
    using emboite::live::BluetoothModule;
    using emboite::live::bluetoothModuleProblem;
    const auto& boards = emboite::BoardDatabase::builtin();
    const emboite::Board& nano = *boards.find("nano");
    const emboite::Board& mega = *boards.find("mega");
    EXPECT_EQ(bluetoothModuleProblem(uno(), BluetoothModule{}), "");
    EXPECT_EQ(bluetoothModuleProblem(uno(), BluetoothModule{2, 3, 38400}), "");
    EXPECT_EQ(bluetoothModuleProblem(uno(), BluetoothModule{0, 1, 9600}), "pins_usb");
    EXPECT_EQ(bluetoothModuleProblem(uno(), BluetoothModule{10, 10, 9600}), "pins_same");
    EXPECT_EQ(bluetoothModuleProblem(uno(), BluetoothModule{10, 20, 9600}), "pin_missing");
    EXPECT_EQ(bluetoothModuleProblem(uno(), BluetoothModule{10, 11, 4800}), "speed");
    EXPECT_EQ(bluetoothModuleProblem(nano, BluetoothModule{10, 21, 9600}), "pin_missing"); // A7: analog only
    EXPECT_EQ(bluetoothModuleProblem(mega, BluetoothModule{10, 11, 9600}), "");
    EXPECT_EQ(bluetoothModuleProblem(mega, BluetoothModule{19, 18, 9600}), ""); // its serial port 1
    EXPECT_EQ(bluetoothModuleProblem(mega, BluetoothModule{2, 3, 9600}), "pin_receive");
    EXPECT_EQ(bluetoothModuleProblem(*boards.find("esp32"), BluetoothModule{}), "no_module");
}

TEST(Session, OpensWifiPortsAsNetworkConnections) {
    EXPECT_EQ(emboite::network::wifiAddress("wifi:192.168.4.1"), std::optional<std::string>("192.168.4.1"));
    EXPECT_EQ(emboite::network::wifiAddress("wifi:emboite-1a2b.local"), std::optional<std::string>("emboite-1a2b.local"));
    EXPECT_FALSE(emboite::network::wifiAddress("wifi:").has_value());
    EXPECT_FALSE(emboite::network::wifiAddress("/dev/ttyUSB0").has_value());
    EXPECT_FALSE(emboite::network::wifiAddress("COM3").has_value());
    // Nobody listens on this port of this machine: a clear network error, quickly.
    const auto opened = emboite::live::Session::opener()("wifi:127.0.0.1");
    ASSERT_FALSE(opened.ok());
    EXPECT_EQ(opened.error().code, emboite::ErrorCode::NetworkFailed);
}

TEST(LiveLink, SpeaksTheFirmwareProtocol) {
    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    link.setMode(13, PinMode::Output);
    link.digitalWrite(13, true);
    link.analogWrite(9, 300);
    EXPECT_TRUE(link.digitalRead(2));
    EXPECT_EQ(link.analogRead(14), 512);
    link.reset();
    EXPECT_EQ(firmware.received, (std::vector<std::string>{"?", "M 13 O", "D 13 1", "P 9 255", "R 2", "A 14", "X"}));
    EXPECT_FALSE(link.takeError().has_value());
}

/// A board reset by the opening of the port: an old greeting is still in the port, and the
/// bootloader swallows what is sent until the firmware greets again.
struct RestartingFirmware final : emboite::serial::LineTransport {
    std::deque<std::string> pending{std::string(emboite::live::kHello)}; // left over from before the reset
    std::vector<std::string> received;
    int swallowed = 0;
    int silentReads = 3; ///< Reads before the firmware starts and greets.

    emboite::Status writeLine(std::string_view line) override {
        received.emplace_back(line);
        if (silentReads > 0) {
            ++swallowed; // the bootloader runs
        } else {
            pending.emplace_back(line == "?" ? std::string(emboite::live::kHello) : std::string("ok"));
        }
        return emboite::success();
    }

    emboite::Result<std::optional<std::string>> readLine(milliseconds /*timeout*/) override {
        if (!pending.empty()) {
            std::string line = pending.front();
            pending.pop_front();
            return std::optional<std::string>(line);
        }
        const bool lastSilentRead = silentReads == 1;
        if (silentReads > 0) {
            --silentReads;
        }
        if (lastSilentRead) {
            return std::optional<std::string>(std::string(emboite::live::kHello)); // the firmware starts
        }
        return std::optional<std::string>();
    }
};

TEST(LiveLink, WaitsForABoardThatRestartsWhenThePortOpens) {
    RestartingFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    EXPECT_GE(firmware.swallowed, 1); // the old greeting was not trusted
    link.setMode(6, PinMode::Input);
    EXPECT_FALSE(link.takeError().has_value()) << "the first command must reach the started firmware";
    EXPECT_EQ(firmware.received.back(), "M 6 I");
}

// Audit #184: a late answer (to a command that timed out) must not be taken for the answer of the
// next command, which would shift every answer after it.
TEST(LiveLink, SkipsLateAnswersOfEarlierCommands) {
    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    firmware.pending.emplace_back("ok");      // late answer of a write
    firmware.pending.emplace_back("a 2 300"); // late answer of a read of another pin
    EXPECT_TRUE(link.digitalRead(13));        // "r 13 1", not "ok"
    firmware.pending.emplace_back("r 13 1");  // late answer of a read
    EXPECT_EQ(link.analogRead(0), 512);       // "a 0 512", not "r 13 1"
    firmware.pending.emplace_back("a 0 512");
    link.digitalWrite(13, true); // skips the late read answer, then takes its own "ok"
    EXPECT_TRUE(firmware.pending.empty());
    EXPECT_FALSE(link.takeError().has_value());
}

TEST(LiveLink, AnErrorAnswersTheCommandInProgress) {
    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    firmware.silent = true;
    firmware.pending.emplace_back("! R 13");
    EXPECT_FALSE(link.digitalRead(13)); // refused by the board: no value, and no shift
    firmware.silent = false;
    firmware.pending.emplace_back("! A 0");  // late refusal of an earlier analog read
    EXPECT_TRUE(link.digitalRead(13));       // not taken for this read's answer
    firmware.pending.emplace_back("! locked");
    firmware.silent = true;
    EXPECT_FALSE(link.digitalRead(13));      // a general error answers the command in progress
    firmware.silent = false;
    firmware.pending.clear();
    EXPECT_EQ(link.analogRead(0), 512);
    EXPECT_FALSE(link.takeError().has_value());
}

TEST(LiveLink, GivesUpOnABoardThatOnlySendsOtherAnswers) {
    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    firmware.silent = true;
    for (int i = 0; i < 100; ++i) {
        firmware.pending.emplace_back("ok");
    }
    EXPECT_FALSE(link.digitalRead(13));
    EXPECT_TRUE(link.takeError().has_value()) << "no endless wait on a board that answers something else";
}

TEST(LiveLink, DrivesComponents) {
    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    link.tone(8, 440, 500);
    link.tone(8, 0, 0);
    link.servoWrite(9, 200);
    EXPECT_DOUBLE_EQ(link.distance(12, 11), 123.4);
    EXPECT_FALSE(link.dht(3, 11).has_value()); // no humidity: the sensor did not answer
    link.lcdLine(1, "Température : 21 °C");
    link.oledLine(0, "");
    link.lcd16Line({7, 8, 9, 10, 11, 12}, 2, "Bonjour !");
    link.pixels(5, 8, 0, 255, 300, 0);
    link.matrixRow(12, 11, 10, 3, 0x1FF);
    EXPECT_EQ(firmware.received,
              (std::vector<std::string>{"?", "T 8 440 500", "T 8 0 0", "S 9 180", "U 12 11", "H 3 11",
                                        "L 1 Temperature : 21", "O 0 ", "C 7 8 9 10 11 12 2 Bonjour !",
                                        "N 5 8 0 255 255 0", "G 12 11 10 3 255"}));
    EXPECT_FALSE(link.takeError().has_value());
}

TEST(LiveLink, ReportsABoardThatDoesNotAnswer) {
    FakeFirmware firmware;
    firmware.pending.clear();
    firmware.silent = true;
    emboite::live::LiveLink link(firmware);
    EXPECT_FALSE(link.handshake(milliseconds(50)).ok());
    link.digitalWrite(13, true);
    const auto error = link.takeError();
    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->code, emboite::ErrorCode::BoardNotResponding);
}

// Audit 2026-11-24 (#166): the first "?" was computed from time_point::min() (overflow, found
// by UBSan), so a board whose greeting the bootloader swallowed was never asked.
TEST(LiveLink, AsksASilentBoardAtOnce) {
    FakeFirmware firmware;
    firmware.pending.clear(); // greeting lost: the board only answers a "?"
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake(milliseconds(500)).ok());
    ASSERT_FALSE(firmware.received.empty());
    EXPECT_EQ(firmware.received.front(), "?");
}

/// A FakeFirmware owned by the session, whose received lines stay readable by the test.
struct SharedFirmware final : emboite::serial::LineTransport {
    std::shared_ptr<FakeFirmware> firmware;
    explicit SharedFirmware(std::shared_ptr<FakeFirmware> shared) : firmware(std::move(shared)) {}
    emboite::Status writeLine(std::string_view line) override { return firmware->writeLine(line); }
    emboite::Result<std::optional<std::string>> readLine(milliseconds timeout) override { return firmware->readLine(timeout); }
};

template <typename Predicate> bool waitFor(Predicate predicate, int tenthsOfSeconds = 30) {
    for (int i = 0; i < tenthsOfSeconds * 10; ++i) {
        if (predicate()) {
            return true;
        }
        std::this_thread::sleep_for(milliseconds(10));
    }
    return false;
}

using emboite::live::Session;

TEST(Session, RunsUpdatesAndStops) {
    auto firmware = std::make_shared<FakeFirmware>();
    int flashes = 0;
    {
        Session session(
            blink(), uno(), "COM1", emboite::Language::English,
            [firmware](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
                return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SharedFirmware>(firmware));
            },
            [&flashes](std::string&, const emboite::process::Canceller&) {
                ++flashes;
                return emboite::success();
            });
        ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Running; }));
        ASSERT_TRUE(waitFor([&] { return !session.snapshot().runningBlocks.empty(); }));
        EXPECT_EQ(session.snapshot().runningBlocks, std::vector<std::string>{"w1"});
        EXPECT_FALSE(session.update(withScript({block("hat", "events_when_program_starts"), led("solo", "OFF")})).has_value());
        ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Finished; }));
        EXPECT_TRUE(session.active() == false);
    }
    EXPECT_EQ(flashes, 0);
    const auto& received = firmware->received;
    EXPECT_NE(std::find(received.begin(), received.end(), "D 13 0"), received.end());
    EXPECT_EQ(received.back(), "X"); // outputs switched off when Live mode ends
}

TEST(Session, TellsWhenTheBoardRefusesACommandInsteadOfSayingNothing) {
    auto firmware = std::make_shared<FakeFirmware>();
    firmware->refusedPin = 13; // the built-in LED pin
    Session session(
        blink(), uno(), "COM1", emboite::Language::English,
        [firmware](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SharedFirmware>(firmware));
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().message.find("refused a command") != std::string::npos; }));
    EXPECT_EQ(session.snapshot().state, Session::State::Running); // the blocks go on
}

TEST(Session, RefusesEditedBlocksThatFailTheValidationAndKeepsTheOldOnes) {
    auto firmware = std::make_shared<FakeFirmware>();
    Session session(
        blink(), uno(), "COM1", emboite::Language::English,
        [firmware](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SharedFirmware>(firmware));
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return !session.snapshot().runningBlocks.empty(); }));
    // No start block: the program of the board stays, and the editor is told why (audit #285).
    const auto refused = session.update(withScript({led("solo", "OFF")}));
    ASSERT_TRUE(refused.has_value());
    EXPECT_NE(refused->message.find("when the program starts"), std::string::npos);
    EXPECT_TRUE(refused->blocks.empty()); // a missing start block belongs to no block
    // An empty slot is at fault in one block: the editor shows it, once, with no empty id.
    const auto empty = session.update(withScript({block("hat", "events_when_program_starts"), wait("w2", "")}));
    ASSERT_TRUE(empty.has_value());
    EXPECT_EQ(empty->blocks, std::vector<std::string>{"w2"});
    std::this_thread::sleep_for(milliseconds(300));
    EXPECT_EQ(session.snapshot().state, Session::State::Running);
    EXPECT_EQ(session.snapshot().runningBlocks, std::vector<std::string>{"w1"});
}

TEST(Session, RefusesAnEditThatTheStartWouldRefuseToo) {
    auto firmware = std::make_shared<FakeFirmware>();
    Session session(
        blink(), uno(), "COM1", emboite::Language::English,
        [firmware](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SharedFirmware>(firmware));
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return !session.snapshot().runningBlocks.empty(); }));
    // A whole C++ program cannot run in Live mode: refused on an edit as at the start (audit #285).
    auto typed = blink();
    typed.language = emboite::project::ProgramLanguage::Cpp;
    EXPECT_TRUE(session.update(typed).has_value());
    EXPECT_EQ(session.snapshot().state, Session::State::Running);
}

namespace {
const emboite::Board& esp32() {
    return *emboite::BoardDatabase::builtin().find("esp32");
}

Project withBoardPassword(Project project, const std::string& password) {
    Block setting = block("pw", "phone_wifi_password");
    setting.fields["PASSWORD"] = password;
    project.scripts.front().blocks.insert(project.scripts.front().blocks.begin() + 1, setting);
    project.boardId = "esp32";
    return project;
}

/// Runs a Live session of `project` on `port` against `firmware` until it runs or fails.
Session::State startOn(const Project& project, const std::string& port, const std::shared_ptr<FakeFirmware>& firmware,
                       std::string* message = nullptr, bool mayChangeBoardPassword = false) {
    Session session(
        project, esp32(), port, emboite::Language::English,
        [firmware](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SharedFirmware>(firmware));
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); }, false, mayChangeBoardPassword);
    waitFor([&] {
        const auto state = session.snapshot().state;
        return state == Session::State::Running || state == Session::State::Failed ||
               state == Session::State::NeedsPasswordConfirm;
    });
    if (message != nullptr) {
        *message = session.snapshot().message;
    }
    return session.snapshot().state;
}
} // namespace

TEST(Session, SavesThePasswordOfTheProjectOnTheBoardOnlyOnceTheUserAgreed) {
    // Audit #175, then SEC-01: the board's own network takes the project's password over USB, but
    // only after the user agreed to it.
    auto firmware = std::make_shared<FakeFirmware>();
    std::string message;
    EXPECT_EQ(startOn(withBoardPassword(blink(), "robot-de-lea"), "/dev/ttyUSB0", firmware, &message),
              Session::State::NeedsPasswordConfirm);
    EXPECT_NE(message.find("password"), std::string::npos) << message;
    EXPECT_EQ(firmware->boardPassword, "emboite-live"); // nothing was sent
    EXPECT_EQ(std::count(firmware->received.begin(), firmware->received.end(), "V robot-de-lea"), 0);

    EXPECT_EQ(startOn(withBoardPassword(blink(), "robot-de-lea"), "/dev/ttyUSB0", firmware, nullptr, true),
              Session::State::Running);
    EXPECT_EQ(firmware->boardPassword, "robot-de-lea");
    EXPECT_EQ(std::count(firmware->received.begin(), firmware->received.end(), "Z robot-de-lea"), 0);
}

TEST(Session, NeverResetsThePasswordOfTheBoardWithoutTheBlock) {
    auto firmware = std::make_shared<FakeFirmware>();
    firmware->boardPassword = "robot-de-lea"; // chosen by the owner of the board
    EXPECT_EQ(startOn(blink(), "/dev/ttyUSB0", firmware), Session::State::Running);
    EXPECT_EQ(firmware->boardPassword, "robot-de-lea");
    for (const std::string& line : firmware->received) {
        EXPECT_NE(line.rfind('V', 0), 0U) << line; // no V at all
    }
}

TEST(Session, GivesThePasswordBeforeDrivingTheBoardOverWifi) {
    auto firmware = std::make_shared<FakeFirmware>();
    firmware->boardPassword = "robot-de-lea";
    EXPECT_EQ(startOn(withBoardPassword(blink(), "robot-de-lea"), "wifi:192.168.4.1", firmware), Session::State::Running);
    const auto& received = firmware->received;
    const auto unlocked = std::find(received.begin(), received.end(), "Z robot-de-lea");
    ASSERT_NE(unlocked, received.end());
    EXPECT_EQ(std::count(received.begin(), received.end(), "V robot-de-lea"), 0); // never changed over Wi-Fi
    EXPECT_EQ(std::find_if(received.begin(), unlocked, [](const std::string& line) { return line.rfind("D ", 0) == 0; }),
              unlocked); // nothing driven before the password

    // Another password on the board: a clear message instead of a board that does not answer.
    auto other = std::make_shared<FakeFirmware>();
    other->boardPassword = "autre-mot-de-passe";
    std::string message;
    EXPECT_EQ(startOn(blink(), "wifi:192.168.4.1", other, &message), Session::State::Failed);
    EXPECT_NE(message.find("another Wi-Fi password"), std::string::npos) << message;
}

TEST(Session, GivesThePasswordOverBluetoothToo) {
    // The ESP32's Bluetooth link asks for the password as well; a Bluetooth serial port that looks
    // like a USB one answers "! locked": the password is given with Z, nothing is saved (no V) and
    // nothing is asked.
    for (const char* port : {"bt:24:6F:28:AA:BB:CC", "/dev/ttyUSB0"}) {
        auto firmware = std::make_shared<FakeFirmware>();
        firmware->usb = false;
        firmware->boardPassword = "robot-de-lea";
        std::string message;
        EXPECT_EQ(startOn(withBoardPassword(blink(), "robot-de-lea"), port, firmware, &message), Session::State::Running)
            << port << ": " << message;
        EXPECT_EQ(std::count(firmware->received.begin(), firmware->received.end(), "Z robot-de-lea"), 1) << port;
        EXPECT_EQ(std::count(firmware->received.begin(), firmware->received.end(), "V robot-de-lea"), 0) << port;
    }
}

TEST(Session, UnlocksABluetoothLinkWithTheDefaultPasswordWhenTheProjectHasNone) {
    auto firmware = std::make_shared<FakeFirmware>(); // default password
    firmware->usb = false;
    EXPECT_EQ(startOn(blink(), "/dev/ttyUSB0", firmware), Session::State::Running);
    EXPECT_EQ(std::count(firmware->received.begin(), firmware->received.end(), "Z emboite-live"), 1);

    // The owner chose another password: a clear failure, and the board's password is left alone.
    auto owned = std::make_shared<FakeFirmware>();
    owned->usb = false;
    owned->boardPassword = "robot-de-lea";
    EXPECT_EQ(startOn(blink(), "/dev/ttyUSB0", owned), Session::State::Failed);
    EXPECT_EQ(owned->boardPassword, "robot-de-lea");
    for (const std::string& line : owned->received) {
        EXPECT_NE(line.rfind('V', 0), 0U) << line;
    }
}

TEST(Session, DrivesNothingWhenThePasswordIsWrong) {
    auto firmware = std::make_shared<FakeFirmware>();
    firmware->boardPassword = "autre-mot-de-passe";
    EXPECT_EQ(startOn(blink(), "wifi:192.168.4.1", firmware), Session::State::Failed);
    for (const std::string& line : firmware->received) {
        EXPECT_TRUE(line == "?" || line.rfind("Z ", 0) == 0 || line == "X") << line;
    }
}

TEST(Session, ChecksAPasswordTypedInTheCode) {
    auto firmware = std::make_shared<FakeFirmware>();
    Project project = blink();
    project.boardId = "esp32";
    project.userCode = emboite::project::UserCode{emboite::project::ProgramLanguage::JavaScript, "boardWifiPassword(\"abc\");\n"};
    std::string message;
    EXPECT_EQ(startOn(project, "/dev/ttyUSB0", firmware, &message), Session::State::Failed);
    EXPECT_NE(message.find("boardWifiPassword"), std::string::npos) << message;
    EXPECT_TRUE(firmware->received.empty()); // checked before the board is even opened

    // A call in a comment does not count.
    project.userCode->code = "// boardWifiPassword(\"abc\");\nboardWifiPassword('robot-de-lea');\n";
    EXPECT_EQ(startOn(project, "/dev/ttyUSB0", firmware), Session::State::NeedsPasswordConfirm);
    EXPECT_EQ(startOn(project, "/dev/ttyUSB0", firmware, nullptr, true), Session::State::Running);
    EXPECT_EQ(firmware->boardPassword, "robot-de-lea");
}

TEST(Session, ReadsTheBoardPasswordOfAPythonProgram) {
    auto firmware = std::make_shared<FakeFirmware>();
    Project project = blink();
    project.boardId = "esp32";
    project.language = emboite::project::ProgramLanguage::Python;
    project.code = "boardWifiPassword( 'robot-de-lea' )\nwhile True:\n    delay(100)\n";
    startOn(project, "/dev/ttyUSB0", firmware, nullptr, true);
    EXPECT_EQ(firmware->boardPassword, "robot-de-lea");
}

// Audit #286: an exception on the session thread (a regex limit, no memory) would end the whole
// program; the session fails with the generic message instead.
TEST(Session, FailsInsteadOfClosingTheProgramWhenSomethingThrows) {
    Session session(
        blink(), uno(), "COM1", emboite::Language::English,
        [](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            throw std::length_error("too long");
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }));
    EXPECT_EQ(session.snapshot().details, "too long");
    EXPECT_FALSE(session.snapshot().message.empty());
}

TEST(Session, PausesAndRunsOneBlockAtATime) {
    auto firmware = std::make_shared<FakeFirmware>();
    Session session(
        blink(), uno(), "COM1", emboite::Language::English,
        [firmware](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SharedFirmware>(firmware));
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().runningBlocks == std::vector<std::string>{"w1"}; }));
    session.pause(true);
    ASSERT_TRUE(waitFor([&] { return session.snapshot().paused; }));
    // Paused during the wait: the wait is over, the next block is shown.
    EXPECT_EQ(session.snapshot().runningBlocks, std::vector<std::string>{"off"});
    session.stepOnce();
    ASSERT_TRUE(waitFor([&] { return session.snapshot().runningBlocks == std::vector<std::string>{"w2"}; }));
    session.pause(false);
    ASSERT_TRUE(waitFor([&] { return !session.snapshot().paused; }));
}

TEST(Session, UploadsTheFirmwareWhenTheBoardDoesNotAnswer) {
    auto silent = std::make_shared<FakeFirmware>();
    silent->pending.clear();
    silent->silent = true;
    auto ready = std::make_shared<FakeFirmware>();
    int opened = 0;
    int flashes = 0;
    Session session(
        blink(), uno(), "/dev/ttyACM0", emboite::Language::French,
        [&](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(
                std::make_unique<SharedFirmware>(opened++ == 0 ? silent : ready));
        },
        [&flashes](std::string&, const emboite::process::Canceller&) {
            ++flashes;
            return emboite::success();
        },
        /*mayUploadFirmware=*/true);
    // The silent board is probed for a few seconds before the firmware is uploaded.
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Running; }, 140));
    EXPECT_EQ(flashes, 1);
    EXPECT_EQ(opened, 2);
}

// Audit 2026-11-24 (#181): Stop during the firmware upload ends the compile instead of waiting
// minutes for it, and the session says it stopped rather than failed.
TEST(Session, StopCancelsTheFirmwareUpload) {
    auto silent = std::make_shared<FakeFirmware>();
    silent->pending.clear();
    silent->silent = true;
    std::atomic<bool> flashing{false};
    std::atomic<bool> sawCancel{false};
    Session session(
        blink(), uno(), "/dev/ttyACM0", emboite::Language::English,
        [&](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SharedFirmware>(silent));
        },
        [&](std::string&, const emboite::process::Canceller& canceller) -> emboite::Status {
            flashing = true;
            const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds(20);
            while (!canceller.cancelled() && std::chrono::steady_clock::now() < giveUp) { // a long compile
                std::this_thread::sleep_for(milliseconds(10));
            }
            sawCancel = canceller.cancelled();
            return emboite::Error{emboite::ErrorCode::ProcessFailed, "the live firmware does not compile"};
        },
        /*mayUploadFirmware=*/true);
    ASSERT_TRUE(waitFor([&] { return flashing.load(); }, 140));
    session.stop();
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Stopped; }, 50));
    EXPECT_TRUE(sawCancel);
}

/// A board whose bootloader keeps it silent for a while, then answers normally.
struct SlowFirmware final : emboite::serial::LineTransport {
    std::shared_ptr<FakeFirmware> firmware = std::make_shared<FakeFirmware>();
    std::chrono::steady_clock::time_point awake = std::chrono::steady_clock::now() + std::chrono::milliseconds(4500);
    SlowFirmware() { firmware->pending.clear(); }
    emboite::Status writeLine(std::string_view line) override {
        return std::chrono::steady_clock::now() < awake ? emboite::success() : firmware->writeLine(line);
    }
    emboite::Result<std::optional<std::string>> readLine(milliseconds timeout) override {
        if (std::chrono::steady_clock::now() < awake) {
            std::this_thread::sleep_for(std::min(timeout, milliseconds(50)));
            return std::optional<std::string>();
        }
        return firmware->readLine(timeout);
    }
};

// Audit 2026-11-24 (#181): a slow bootloader gets a second chance before the firmware is
// considered missing.
TEST(Session, WaitsForASlowBoardBeforeAskingForTheFirmware) {
    int flashes = 0;
    Session session(
        blink(), uno(), "/dev/ttyACM0", emboite::Language::English,
        [](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SlowFirmware>());
        },
        [&flashes](std::string&, const emboite::process::Canceller&) {
            ++flashes;
            return emboite::success();
        });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Running; }, 140));
    EXPECT_EQ(flashes, 0);
}

/// A link that breaks (the cable is pulled out) during the greeting.
struct BrokenLink final : emboite::serial::LineTransport {
    emboite::Status writeLine(std::string_view /*line*/) override { return emboite::success(); }
    emboite::Result<std::optional<std::string>> readLine(milliseconds /*timeout*/) override {
        return emboite::Error{emboite::ErrorCode::PortFailed, "the board was unplugged"};
    }
};

TEST(Session, ReportsABrokenLinkInsteadOfAskingForTheFirmware) {
    Session session(
        blink(), uno(), "/dev/ttyACM0", emboite::Language::English,
        [](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<BrokenLink>());
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }, 50));
}

// Audit 2026-11-24 (#181): the program uploaded by the child was replaced by the Live firmware
// without asking. Without the user's agreement, the session stops and says the firmware is needed.
TEST(Session, AsksBeforeUploadingTheFirmware) {
    auto silent = std::make_shared<FakeFirmware>();
    silent->pending.clear();
    silent->silent = true;
    int flashes = 0;
    Session session(
        blink(), uno(), "/dev/ttyACM0", emboite::Language::English,
        [&](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SharedFirmware>(silent));
        },
        [&flashes](std::string&, const emboite::process::Canceller&) {
            ++flashes;
            return emboite::success();
        });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::NeedsFirmware; }, 140));
    EXPECT_EQ(flashes, 0);
    EXPECT_NE(session.snapshot().message.find("Uno"), std::string::npos) << session.snapshot().message;
}

// A board flashed by 1.5.0 greets with the old name: it is not taken for the current firmware.
TEST(Session, AsksBeforeReplacingTheFirmwareOfTheOldName) {
    auto old = std::make_shared<FakeFirmware>();
    old->greeting = "S2A 11"; // as 1.5.0's firmware answers
    old->pending.assign({old->greeting});
    int flashes = 0;
    Session session(
        blink(), uno(), "/dev/ttyACM0", emboite::Language::English,
        [&](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SharedFirmware>(old));
        },
        [&flashes](std::string&, const emboite::process::Canceller&) {
            ++flashes;
            return emboite::success();
        });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::NeedsFirmware; }, 140));
    EXPECT_EQ(flashes, 0);
}

TEST(Session, RefusesBlocksWithMistakes) {
    Block condition = block("if", "control_if");
    bool opened = false;
    Session session(
        withScript({block("hat", "events_when_program_starts"), condition}), uno(), "COM1", emboite::Language::English,
        [&opened](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            opened = true;
            return emboite::Error{emboite::ErrorCode::PortFailed, "unused"};
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }));
    EXPECT_EQ(session.snapshot().problemBlocks, std::vector<std::string>{"if"});
    EXPECT_FALSE(opened);
}

std::vector<std::string> texts(const std::vector<Session::OutputLine>& lines) {
    std::vector<std::string> result;
    result.reserve(lines.size());
    for (const auto& line : lines) {
        result.push_back((line.error ? "! " : "") + line.text);
    }
    return result;
}

Session::Opener sharedOpener(const std::shared_ptr<FakeFirmware>& firmware) {
    return [firmware](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
        return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<SharedFirmware>(firmware));
    };
}

TEST(Session, KeepsTheBlocksOffThePinsOfTheBluetoothModule) {
    auto firmware = std::make_shared<FakeFirmware>();
    firmware->module = "13 12 9600"; // the LED of Blink is on pin 13
    Session session(blink(), uno(), "COM1", emboite::Language::English, sharedOpener(firmware),
                    [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }));
    EXPECT_NE(session.snapshot().message.find("13"), std::string::npos);
    EXPECT_FALSE(session.snapshot().problemBlocks.empty());
    const auto& received = firmware->received;
    EXPECT_EQ(std::find(received.begin(), received.end(), "D 13 1"), received.end());

    // On other pins, the blocks run.
    auto elsewhere = std::make_shared<FakeFirmware>();
    elsewhere->module = "10 11 9600";
    Session running(blink(), uno(), "COM1", emboite::Language::English, sharedOpener(elsewhere),
                    [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return running.snapshot().state == Session::State::Running; }));
}

TEST(Session, ShowsTheErrorOutputOfAProgram) {
    for (const auto& [language, code] :
         std::vector<std::pair<emboite::project::ProgramLanguage, std::string>>{
             {emboite::project::ProgramLanguage::Python, "print('a')\nprintError('b', 2)\nundefined_name()\n"},
             {emboite::project::ProgramLanguage::JavaScript, "print('a');\nconsole.error('b', 2);\nundefinedName();\n"}}) {
        auto firmware = std::make_shared<FakeFirmware>();
        emboite::project::Project project = blink();
        project.language = language;
        project.code = code;
        Session session(project, uno(), "COM1", emboite::Language::English, sharedOpener(firmware),
                        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
        ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; })) << code;
        const auto output = texts(session.snapshot().output);
        ASSERT_GE(output.size(), 3U) << code;
        EXPECT_EQ(output[0], "a");
        EXPECT_EQ(output[1], "! b 2");
        // The error that stopped the program, with its line, stays on the error output.
        EXPECT_EQ(output[2].rfind("! ", 0), 0U) << output[2];
        EXPECT_NE(output[2].find('3'), std::string::npos) << output[2];
    }
}

TEST(Session, RunsAPythonProgramUntilStopped) {
    auto firmware = std::make_shared<FakeFirmware>();
    emboite::project::Project project = blink();
    project.language = emboite::project::ProgramLanguage::Python;
    project.code = "print('hello', analogRead(A0))\nwhile True:\n    digitalWrite(13, HIGH)\n    delay(20)\n";
    {
        Session session(project, uno(), "COM1", emboite::Language::English, sharedOpener(firmware),
                        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
        ASSERT_TRUE(waitFor([&] { return session.snapshot().outputCount == 1; }));
        const auto snapshot = session.snapshot();
        EXPECT_EQ(snapshot.state, Session::State::Running);
        EXPECT_EQ(texts(snapshot.output), std::vector<std::string>{"hello 512"});
        EXPECT_EQ(snapshot.readings.at("A0"), 512);
        session.stop();
        ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Stopped; }));
    }
    const auto& received = firmware->received;
    EXPECT_NE(std::find(received.begin(), received.end(), "D 13 1"), received.end());
    EXPECT_EQ(received.back(), "X");
}

TEST(Session, ReportsTheLineOfAJavaScriptError) {
    auto firmware = std::make_shared<FakeFirmware>();
    emboite::project::Project project = blink();
    project.language = emboite::project::ProgramLanguage::JavaScript;
    project.code = "digitalWrite(13, HIGH);\ndigitalWrite(led, LOW);\n";
    Session session(project, uno(), "COM1", emboite::Language::English, sharedOpener(firmware),
                    [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }));
    EXPECT_EQ(session.snapshot().errorLine, 2);
    EXPECT_NE(session.snapshot().message.find("Line 2"), std::string::npos) << session.snapshot().message;
}

TEST(Session, SendsCppProjectsToUpload) {
    emboite::project::Project project = blink();
    project.language = emboite::project::ProgramLanguage::Cpp;
    project.code = "void setup() {}\nvoid loop() {}\n";
    bool opened = false;
    Session session(
        project, uno(), "COM1", emboite::Language::English,
        [&opened](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            opened = true;
            return emboite::Error{emboite::ErrorCode::PortFailed, "unused"};
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }));
    EXPECT_NE(session.snapshot().message.find("Upload"), std::string::npos);
    EXPECT_FALSE(opened);
}

TEST(Session, BlocksCallMyPythonCode) {
    auto firmware = std::make_shared<FakeFirmware>();
    emboite::project::Project project = withScript({block("hat", "events_when_program_starts")});
    Block call = block("call", "mycode_call");
    call.fields["NAME"] = "light";
    call.inputs["ARG1"].value = "13";
    project.scripts[0].blocks.push_back(call);
    project.userCode = emboite::project::UserCode{emboite::project::ProgramLanguage::Python,
                                              "def light(pin):\n    digitalWrite(pin, HIGH)\n    print('on', pin)\n"};
    {
        Session session(project, uno(), "COM1", emboite::Language::English, sharedOpener(firmware),
                        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
        ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Finished; }))
            << session.snapshot().message;
        EXPECT_EQ(texts(session.snapshot().output), std::vector<std::string>{"on 13"});
    }
    const auto& received = firmware->received;
    EXPECT_NE(std::find(received.begin(), received.end(), "D 13 1"), received.end());
}

// An edit of "My code" while Live runs loads the module again (audit #290): a new function can be
// called, a changed body runs.
TEST(Session, AppliesAnEditOfMyPythonCodeWhileLiveRuns) {
    auto firmware = std::make_shared<FakeFirmware>();
    emboite::project::Project project = withScript({block("hat", "events_when_program_starts")});
    Block call = block("call", "mycode_call");
    call.fields["NAME"] = "hello";
    project.scripts[0].blocks.push_back(call);
    project.userCode = emboite::project::UserCode{emboite::project::ProgramLanguage::Python, "def hello():\n    print('one')\n"};
    Session session(project, uno(), "COM1", emboite::Language::English, sharedOpener(firmware),
                    [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return texts(session.snapshot().output) == std::vector<std::string>{"one"}; }))
        << session.snapshot().message;

    // The body changes, and a function that did not exist is called by the blocks.
    project.userCode->code = "def hello():\n    print('two')\n\ndef bye():\n    print('bye')\n";
    Block second = block("call2", "mycode_call");
    second.fields["NAME"] = "bye";
    project.scripts[0].blocks.push_back(second);
    ASSERT_FALSE(session.update(project).has_value());
    ASSERT_TRUE(waitFor([&] {
        const auto lines = texts(session.snapshot().output);
        return std::find(lines.begin(), lines.end(), "bye") != lines.end();
    })) << session.snapshot().message;
    const auto lines = texts(session.snapshot().output);
    EXPECT_NE(std::find(lines.begin(), lines.end(), "two"), lines.end());
    EXPECT_NE(session.snapshot().state, Session::State::Failed) << session.snapshot().message;
}

TEST(Session, RefusesAnEditOfATypedProgramWhichWouldNeverRun) {
    auto firmware = std::make_shared<FakeFirmware>();
    emboite::project::Project project;
    project.boardId = "uno";
    project.language = emboite::project::ProgramLanguage::Python;
    project.code = "delay(100000)\n";
    Session session(project, uno(), "COM1", emboite::Language::English, sharedOpener(firmware),
                    [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Running; }));
    project.code = "delay(5)\n";
    const auto refused = session.update(project);
    ASSERT_TRUE(refused.has_value());
    EXPECT_NE(refused->message.find("start it again"), std::string::npos) << refused->message;
}

TEST(Session, ReportsTheLineOfAnErrorInMyCode) {
    auto firmware = std::make_shared<FakeFirmware>();
    emboite::project::Project project = withScript({block("hat", "events_when_program_starts")});
    Block call = block("call", "mycode_call");
    call.fields["NAME"] = "oops";
    project.scripts[0].blocks.push_back(call);
    project.userCode = emboite::project::UserCode{emboite::project::ProgramLanguage::JavaScript,
                                              "function oops() {\n  return nothing;\n}\n"};
    Session session(project, uno(), "COM1", emboite::Language::English, sharedOpener(firmware),
                    [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }));
    EXPECT_EQ(session.snapshot().errorLine, 2);
    EXPECT_EQ(session.snapshot().errorFile, "user");
    EXPECT_NE(session.snapshot().message.find("My code"), std::string::npos) << session.snapshot().message;
}

TEST(Session, SendsBlocksUsingCppCodeToUpload) {
    emboite::project::Project project = withScript({block("hat", "events_when_program_starts")});
    Block call = block("call", "mycode_call");
    call.fields["NAME"] = "f";
    project.scripts[0].blocks.push_back(call);
    project.userCode = emboite::project::UserCode{emboite::project::ProgramLanguage::Cpp, "void f() {}\n"};
    Session session(project, uno(), "COM1", emboite::Language::English, sharedOpener(std::make_shared<FakeFirmware>()),
                    [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }));
    EXPECT_NE(session.snapshot().message.find("Upload"), std::string::npos);
}

TEST(LiveLink, EmbedsTheFirmware) {
    const auto source = emboite::live::firmwareSource();
    EXPECT_NE(source.find(std::string("\"") + std::string(emboite::live::kHello) + "\""), std::string_view::npos);
    EXPECT_NE(source.find("void loop()"), std::string_view::npos);
}

} // namespace

namespace {

TEST(Phone, ComparesMessagesWithoutCapitalsNorAccents) {
    EXPECT_EQ(emboite::live::simpleText("  Éteins "), "eteins");
    EXPECT_EQ(emboite::live::simpleText("ALLUMÉ"), "allume");
    EXPECT_EQ(emboite::live::simpleText("Ça va à l'école ?"), "ca va a l'ecole ?");
    EXPECT_EQ(emboite::live::simpleText(""), "");
    EXPECT_EQ(emboite::live::simpleText("   "), "");
}

TEST(Phone, BlocksReactOnceToEachMessage) {
    // forever: if the phone sent "allume" -> LED on 25, answer the phone; the number goes to PWM 26.
    Block sent = block("sent", "phone_received");
    sent.inputs["MESSAGE"].value = "allume";
    Block when = block("if", "control_if");
    when.inputs["CONDITION"].block = sent;
    Block on = block("on", "pins_digital_write");
    on.fields = {{"PIN", "25"}, {"STATE", "HIGH"}};
    Block answer = block("answer", "phone_send");
    answer.inputs["VALUE"].value = "Lampe allumée";
    when.statements["SUBSTACK"] = {on, answer};
    Block level = block("level", "pins_analog_write");
    level.fields["PIN"] = "26";
    level.inputs["VALUE"].block = block("number", "phone_number");
    Block forever = block("loop", "control_forever");
    forever.statements["SUBSTACK"] = {when, level, wait("pause", "1")};
    Project project = withScript({block("hat", "events_when_program_starts"), forever});
    project.boardId = "esp32";

    FakePins pins;
    Interpreter interpreter(project, BlockCatalog::builtin(), *emboite::BoardDatabase::builtin().find("esp32"), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M26O", "P26=0"})); // nothing sent yet
    pins.phone = {" ALLUMÉ "};
    interpreter.step(milliseconds(1000));
    interpreter.step(milliseconds(1001));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"M25O", "D25=1", "Y=Lampe allumée", "P26=0"}));
    pins.phone = {"120"};
    interpreter.step(milliseconds(2001));
    interpreter.step(milliseconds(2002));
    EXPECT_EQ(pins.take(), std::vector<std::string>{"P26=120"}); // a number is not "allume", and only once
}

TEST(Phone, MovesTheLinkToTheBluetoothModuleOfTheBlock) {
    Block module = block("module", "phone_module");
    module.fields = {{"RX_PIN", "A0"}, {"TX_PIN", "12"}};
    Block answer = block("answer", "phone_send");
    answer.inputs["VALUE"].value = "Bonjour";
    FakePins pins;
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), module, answer}), BlockCatalog::builtin(),
                            uno(), pins);
    interpreter.step(milliseconds(0));
    EXPECT_EQ(pins.take(), (std::vector<std::string>{"J14,12", "Y=Bonjour"}));

    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    link.phoneModule(14, 12);
    EXPECT_EQ(firmware.received.back(), "J 14 12 9600");
}

TEST(Session, LetsTheBluetoothModuleBlockUseItsPins) {
    // The board kept the module on 10/11, the block moves it to 2/3: the LED of 10 is free.
    auto firmware = std::make_shared<FakeFirmware>();
    firmware->module = "10 11 9600";
    Block module = block("module", "phone_module");
    module.fields = {{"RX_PIN", "2"}, {"TX_PIN", "3"}};
    Block on = block("on", "pins_digital_write");
    on.fields = {{"PIN", "10"}, {"STATE", "HIGH"}};
    {
        Session session(withScript({block("hat", "events_when_program_starts"), module, on}), uno(), "COM1",
                        emboite::Language::English, sharedOpener(firmware), [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
        ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Finished; }));
    }
    const auto& received = firmware->received;
    EXPECT_NE(std::find(received.begin(), received.end(), "J 2 3 9600"), received.end());
    EXPECT_NE(std::find(received.begin(), received.end(), "D 10 1"), received.end());
}

TEST(LiveLink, PassesThePhoneMessages) {
    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    EXPECT_FALSE(link.phoneMessage().has_value());
    firmware.phoneSays = "Bonjour à toi";
    EXPECT_EQ(link.phoneMessage(), std::optional<std::string>("Bonjour à toi"));
    EXPECT_FALSE(link.phoneMessage().has_value());
    link.phoneSend("Ligne\nsuivante");
    EXPECT_EQ(firmware.received.back(), "Y Ligne suivante");
    link.phoneSend(std::string(99, 'a') + "é"); // cut at 100 bytes, not inside the "é"
    EXPECT_EQ(firmware.received.back(), "Y " + std::string(99, 'a'));
    EXPECT_FALSE(link.takeError().has_value());
}

// --- Failures in the middle of a session (audit #200) ----------------------------------------

/// The firmware, with noise on the line before each answer (a loose cable, another program
/// writing to the port), as long as `noise` is set.
struct NoisyFirmware final : emboite::serial::LineTransport {
    FakeFirmware firmware;
    int noise = 0; ///< Garbled lines before each answer.
    int queued = 0;
    emboite::Status writeLine(std::string_view line) override {
        queued = noise;
        return firmware.writeLine(line);
    }
    emboite::Result<std::optional<std::string>> readLine(milliseconds timeout) override {
        if (queued > 0) {
            --queued;
            return std::optional<std::string>(std::string("\x01\xff#r 2 garbage") + std::to_string(queued));
        }
        return firmware.readLine(timeout);
    }
};

TEST(LiveLink, SkipsGarbledLinesBeforeTheAnswer) {
    NoisyFirmware noisy;
    emboite::live::LiveLink link(noisy);
    ASSERT_TRUE(link.handshake().ok());
    noisy.noise = 3;
    EXPECT_EQ(link.analogRead(14), 512);
    EXPECT_TRUE(link.digitalRead(2));
    EXPECT_FALSE(link.takeError().has_value());
}

TEST(LiveLink, GivesUpWhenOnlyNoiseArrives) {
    NoisyFirmware noisy;
    emboite::live::LiveLink link(noisy);
    ASSERT_TRUE(link.handshake().ok());
    noisy.noise = 1000;
    EXPECT_EQ(link.analogRead(14), 0);
    const auto error = link.takeError();
    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->code, emboite::ErrorCode::BoardNotResponding);
    // Further commands are not sent while the error is not taken: the session stops on it.
    noisy.noise = 0;
    EXPECT_EQ(link.analogRead(14), 512);
}

TEST(LiveLink, ReadsCutAnswersAsZero) {
    FakeFirmware firmware;
    emboite::live::LiveLink link(firmware);
    ASSERT_TRUE(link.handshake().ok());
    firmware.silent = true;
    for (const char* answer : {"a 14", "a 14 ", "a 14 abc", "a 14 99999999999999999999"}) {
        firmware.pending.emplace_back(answer);
        const int value = link.analogRead(14);
        EXPECT_GE(value, 0) << answer;
        EXPECT_LE(value, 4095) << answer;
        (void)link.takeError();
    }
}

// Numbers far beyond what an int holds (typed by a child, or the result of a division by zero)
// are clamped, not converted with undefined behaviour (audit #200).
TEST(Interpreter, ClampsHugeNumbersOfTheBlocks) {
    Block stepper = block("st", "motors_stepper_turn");
    stepper.fields = {{"IN1_PIN", "8"}, {"IN2_PIN", "9"}, {"IN3_PIN", "10"}, {"IN4_PIN", "11"}};
    stepper.inputs["DEGREES"].value = "1e300";
    stepper.inputs["RPM"].value = "1e30";
    Block digits = block("dg", "display_digits_show");
    digits.fields = {{"CLK_PIN", "4"}, {"DIO_PIN", "5"}};
    digits.inputs["VALUE"].value = "-1e300";
    Block pixel = block("px", "lights_neopixel_set");
    pixel.fields = {{"PIN", "6"}};
    pixel.inputs["INDEX"].value = "1e30";
    Block dot = block("mx", "display_matrix_set");
    dot.fields = {{"DIN_PIN", "12"}, {"CLK_PIN", "11"}, {"CS_PIN", "10"}, {"STATE", "ON"}};
    dot.inputs["X"].value = "1e30";
    dot.inputs["Y"].value = "-1e30";
    FakePins pins;
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), stepper, digits, pixel, dot}),
                            BlockCatalog::builtin(), uno(), pins);
    interpreter.step(milliseconds(0));
    interpreter.step(std::chrono::hours(1)); // the script waits for the motor, a move of an hour at most
    EXPECT_TRUE(interpreter.finished());
    const auto log = pins.take();
    EXPECT_NE(std::find(log.begin(), log.end(), "Q8,9,10,11=2000000000@2147483647"), log.end()) << ::testing::PrintToString(log);
    EXPECT_NE(std::find(log.begin(), log.end(), "F4,5=-2000000000"), log.end()) << ::testing::PrintToString(log);
}

// Infinity minus infinity is not a number: a servo, a repeat and a random fed with it stay
// within bounds (audit #200).
TEST(Interpreter, SurvivesNotANumber) {
    const auto product = [] {
        Block times = block("", "operators_multiply");
        times.inputs["NUM1"].value = "1e300";
        times.inputs["NUM2"].value = "1e300";
        return times;
    };
    const auto notANumber = [&](const char* id) {
        Block difference = block(id, "operators_subtract");
        difference.inputs["NUM1"].block = product();
        difference.inputs["NUM2"].block = product();
        return difference;
    };
    Block servo = block("sv", "motors_servo_write");
    servo.fields = {{"PIN", "9"}};
    servo.inputs["ANGLE"].block = notANumber("nan1");
    Block repeat = block("rp", "control_repeat");
    repeat.inputs["TIMES"].block = notANumber("nan2");
    Block random = block("rn", "operators_random");
    random.inputs["FROM"].block = notANumber("nan3");
    random.inputs["TO"].value = "3";
    Block servo2 = block("sv2", "motors_servo_write");
    servo2.fields = {{"PIN", "10"}};
    servo2.inputs["ANGLE"].block = random;
    FakePins pins;
    Interpreter interpreter(withScript({block("hat", "events_when_program_starts"), servo, repeat, servo2}),
                            BlockCatalog::builtin(), uno(), pins);
    for (int i = 0; i < 20 && !interpreter.finished(); ++i) {
        interpreter.step(milliseconds(10 * i));
    }
    EXPECT_TRUE(interpreter.finished());
    const auto log = pins.take();
    EXPECT_NE(std::find(log.begin(), log.end(), "S9=0"), log.end()) << ::testing::PrintToString(log);
}

/// The firmware until the cable is pulled out: then the port fails, as a real one does.
struct UnpluggableFirmware final : emboite::serial::LineTransport {
    std::shared_ptr<FakeFirmware> firmware;
    std::shared_ptr<std::atomic<bool>> unplugged;
    UnpluggableFirmware(std::shared_ptr<FakeFirmware> shared, std::shared_ptr<std::atomic<bool>> flag)
        : firmware(std::move(shared)), unplugged(std::move(flag)) {}
    emboite::Status writeLine(std::string_view line) override {
        if (*unplugged) {
            return emboite::Error{emboite::ErrorCode::PortFailed, "the board was unplugged"};
        }
        return firmware->writeLine(line);
    }
    emboite::Result<std::optional<std::string>> readLine(milliseconds timeout) override {
        if (*unplugged) {
            return emboite::Error{emboite::ErrorCode::PortFailed, "the board was unplugged"};
        }
        return firmware->readLine(timeout);
    }
};

TEST(Session, StopsWithAMessageWhenTheBoardIsUnpluggedWhileRunning) {
    auto firmware = std::make_shared<FakeFirmware>();
    auto unplugged = std::make_shared<std::atomic<bool>>(false);
    Session session(
        blink("0.05"), uno(), "COM1", emboite::Language::English,
        [&](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<UnpluggableFirmware>(firmware, unplugged));
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Running; }));
    ASSERT_TRUE(waitFor([&] { return !session.snapshot().runningBlocks.empty(); }));
    *unplugged = true;
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }, 50));
    EXPECT_FALSE(session.snapshot().message.empty());
    EXPECT_FALSE(session.active());
}

// Audit #292: a finished program does not hide a pulled cable until the next edit.
TEST(Session, NoticesAnUnpluggedBoardAfterTheBlocksFinished) {
    auto firmware = std::make_shared<FakeFirmware>();
    auto unplugged = std::make_shared<std::atomic<bool>>(false);
    Session session(
        withScript({block("hat", "events_when_program_starts"), led("solo", "OFF")}), uno(), "COM1",
        emboite::Language::English,
        [&](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
            return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<UnpluggableFirmware>(firmware, unplugged));
        },
        [](std::string&, const emboite::process::Canceller&) { return emboite::success(); });
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Finished; }));
    *unplugged = true;
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }, 150));
    EXPECT_FALSE(session.snapshot().message.empty());
}

TEST(Session, RunsAgainOnceTheBoardIsPluggedBackIn) {
    auto firmware = std::make_shared<FakeFirmware>();
    auto unplugged = std::make_shared<std::atomic<bool>>(false);
    const auto opener = [&](const std::string&) -> emboite::Result<std::unique_ptr<emboite::serial::LineTransport>> {
        if (*unplugged) {
            return emboite::Error{emboite::ErrorCode::PortFailed, "no such port"};
        }
        return std::unique_ptr<emboite::serial::LineTransport>(std::make_unique<UnpluggableFirmware>(firmware, unplugged));
    };
    const auto noFlash = [](std::string&, const emboite::process::Canceller&) { return emboite::success(); };
    {
        *unplugged = true; // started while the board is still out
        Session session(blink("0.05"), uno(), "COM1", emboite::Language::English, opener, noFlash);
        ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Failed; }, 50));
    }
    *unplugged = false;
    firmware->pending.assign({std::string(emboite::live::kHello)}); // the board greets again when plugged in
    Session session(blink("0.05"), uno(), "COM1", emboite::Language::English, opener, noFlash);
    ASSERT_TRUE(waitFor([&] { return session.snapshot().state == Session::State::Running; }));
    ASSERT_TRUE(waitFor([&] { return !session.snapshot().runningBlocks.empty(); }));
}

// arduino-cli replies by command: platform installed, no library, the firmware compiles, and the
// upload finds the port held by another program (#298).
emboite::Result<emboite::process::Output> busyPortCli(const emboite::process::Command& command) {
    const auto has = [&command](const char* word) {
        return std::find(command.args.begin(), command.args.end(), word) != command.args.end();
    };
    emboite::process::Output output;
    output.exitCode = 0;
    if (has("upload")) {
        output.err = "Cannot perform port reset: 1200-bps touch: opening port at 1200bps: Serial port busy\n";
        output.exitCode = 1;
    } else if (has("compile")) {
        output.out = R"j({"compiler_out": "", "compiler_err": "", "builder_result": {}, "success": true})j";
    } else if (has("core")) {
        output.out = R"j({"platforms": [{"id": "arduino:avr", "installed_version": "1.8.8"}]})j";
    } else if (has("lib") && has("list")) {
        output.out = R"j({"installed_libraries": []})j";
    } else {
        output.out = "{}"; // library install, index update
    }
    return output;
}

/// A folder of its own under the temporary directory (several test runs may share the machine),
/// removed even when an assertion fails.
class FirmwareWorkDir {
public:
    FirmwareWorkDir()
        : path_(std::filesystem::temp_directory_path() /
                ("emb-firmware-" + std::to_string(std::random_device{}()) + "-" + std::to_string(counter_++))) {}
    FirmwareWorkDir(const FirmwareWorkDir&) = delete;
    FirmwareWorkDir& operator=(const FirmwareWorkDir&) = delete;
    ~FirmwareWorkDir() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    static inline std::atomic<int> counter_{0};
    std::filesystem::path path_;
};

TEST(UploadFirmware, ReportsABusyPort) {
    const FirmwareWorkDir work;
    const emboite::toolchain::ArduinoCli cli("arduino-cli", testDirectories(), busyPortCli);
    std::string details;
    const auto uploaded = emboite::live::uploadFirmware(cli, *emboite::BoardDatabase::builtin().find("uno"),
                                                    "/dev/ttyACM0", work.path(), details);
    ASSERT_FALSE(uploaded.ok());
    EXPECT_EQ(uploaded.error().code, emboite::ErrorCode::PortBusy) << uploaded.error().detail;
    EXPECT_NE(details.find("Serial port busy"), std::string::npos);
}

// Audit #293: the board tools of the Live firmware cannot be downloaded (no network): the error
// names the install and keeps the cause, instead of going on to a compile that must fail.
emboite::Result<emboite::process::Output> offlineCli(const emboite::process::Command& command) {
    const auto has = [&command](const char* word) {
        return std::find(command.args.begin(), command.args.end(), word) != command.args.end();
    };
    emboite::process::Output output;
    output.exitCode = 0;
    if (has("core") && has("list")) {
        output.out = R"j({"platforms": [{"id": "arduino:avr", "installed_version": "1.8.8"}]})j";
    } else if (has("core") && has("install")) {
        output.err = "Error during install: Get \"https://downloads.arduino.cc\": dial tcp: no such host\n";
        output.exitCode = 1;
    } else {
        output.out = "{}";
    }
    return output;
}

TEST(UploadFirmware, SaysWhenTheBoardToolsCannotBeDownloaded) {
    const FirmwareWorkDir work;
    const emboite::toolchain::ArduinoCli cli("arduino-cli", testDirectories(), offlineCli);
    std::string details;
    const auto uploaded = emboite::live::uploadFirmware(cli, *emboite::BoardDatabase::builtin().find("esp32"),
                                                    "/dev/ttyUSB0", work.path(), details);
    ASSERT_FALSE(uploaded.ok());
    EXPECT_EQ(uploaded.error().code, emboite::ErrorCode::ProcessFailed);
    EXPECT_NE(uploaded.error().detail.find("cannot be installed"), std::string::npos) << uploaded.error().detail;
    EXPECT_NE(details.find("no such host"), std::string::npos) << details;
    // The translated diagnosis comes first, the raw output after a blank line.
    const std::string cause = details.substr(0, details.find("\n\n"));
    EXPECT_EQ(cause.find("no such host"), std::string::npos) << cause;
    EXPECT_FALSE(cause.empty());
}

TEST(UploadFirmware, TellsTheCauseInTheLanguageOfTheUser) {
    const FirmwareWorkDir work;
    const emboite::toolchain::ArduinoCli cli("arduino-cli", testDirectories(), busyPortCli);
    std::string english;
    std::string french;
    const auto board = *emboite::BoardDatabase::builtin().find("uno");
    (void)emboite::live::uploadFirmware(cli, board, "/dev/ttyACM0", work.path(), english, emboite::Language::English);
    (void)emboite::live::uploadFirmware(cli, board, "/dev/ttyACM0", work.path(), french, emboite::Language::French);
    EXPECT_NE(english.substr(0, english.find("\n\n")), french.substr(0, french.find("\n\n")));
}

} // namespace
