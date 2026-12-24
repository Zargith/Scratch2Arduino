#include "emboite/arduino_cli.hpp"
#include "emboite/codegen.hpp"

#include <gtest/gtest.h>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace emboite::project;
using emboite::codegen::generate;

Block block(std::string id, std::string type) {
    Block result;
    result.id = std::move(id);
    result.type = std::move(type);
    return result;
}

Block wait(std::string id, std::string seconds) {
    Block result = block(std::move(id), "control_wait");
    result.inputs["SECONDS"].value = std::move(seconds);
    return result;
}

Block led(std::string id, std::string state) {
    Block result = block(std::move(id), "pins_builtin_led");
    result.fields["STATE"] = std::move(state);
    return result;
}

Project withScript(Stack blocks, std::string boardId = "uno") {
    Project project;
    project.name = "Test";
    project.boardId = std::move(boardId);
    project.scripts.push_back({0, 0, std::move(blocks)});
    return project;
}

Project blink() {
    Block forever = block("loop", "control_forever");
    forever.statements["SUBSTACK"] = {led("on", "ON"), wait("w1", "0,5"), led("off", "OFF"),
                                      wait("w2", "0.5")};
    return withScript({block("hat", "events_when_program_starts"), forever});
}

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> result;
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);) {
        result.push_back(line);
    }
    return result;
}

TEST(Codegen, GeneratesBlinkAsSetupAndLoop) {
    const auto sketch = generate(blink());
    EXPECT_EQ(sketch.source, "// Emboîte: Test\n"
                             "// Arduino Uno\n"
                             "\n"
                             "void emb_wait(double seconds) {\n"
                             "  if (seconds > 0) {\n"
                             "    delay((unsigned long)(seconds * 1000.0));\n"
                             "  }\n"
                             "}\n"
                             "\n"
                             "void setup() {\n"
                             "  pinMode(LED_BUILTIN, OUTPUT);\n"
                             "}\n"
                             "\n"
                             "void loop() {\n"
                             "  digitalWrite(LED_BUILTIN, HIGH);\n"
                             "  emb_wait(0.5);\n"
                             "  digitalWrite(LED_BUILTIN, LOW);\n"
                             "  emb_wait(0.5);\n"
                             "}\n");
}

TEST(Codegen, MapsBlocksToLines) {
    const auto sketch = generate(blink());
    const auto source = lines(sketch.source);
    for (const char* id : {"on", "w1", "off", "w2"}) {
        ASSERT_EQ(sketch.blockLines.count(id), 1U) << id;
    }
    EXPECT_EQ(source.at(sketch.blockLines.at("on") - 1), "  digitalWrite(LED_BUILTIN, HIGH);");
    EXPECT_EQ(source.at(sketch.blockLines.at("w2") - 1), "  emb_wait(0.5);");
}

TEST(Codegen, IgnoresScriptsWithoutHat) {
    Project project = blink();
    project.scripts.push_back({10, 10, {led("loose", "ON")}});
    const auto sketch = generate(project);
    EXPECT_EQ(sketch.blockLines.count("loose"), 0U);
}

TEST(Codegen, KeepsForeverInsideSetupWhenNotLast) {
    Block forever = block("f", "control_forever");
    forever.statements["SUBSTACK"] = {led("on", "ON")};
    const auto sketch =
        generate(withScript({block("hat", "events_when_program_starts"), forever, led("after", "OFF")}));
    EXPECT_NE(sketch.source.find("  for (;;) {\n    digitalWrite(LED_BUILTIN, HIGH);\n    yield();\n  }\n"),
              std::string::npos)
        << sketch.source;
}

TEST(Codegen, DeclaresPinModesFromUsage) {
    Block write = block("w", "pins_digital_write");
    write.fields = {{"PIN", "7"}, {"STATE", "HIGH"}};
    Block read = block("r", "pins_digital_read");
    read.fields["PIN"] = "2";
    Block condition = block("if", "control_if");
    condition.inputs["CONDITION"].block = read;
    condition.statements["SUBSTACK"] = {write};
    const auto sketch = generate(withScript({block("hat", "events_when_program_starts"), condition}));
    EXPECT_NE(sketch.source.find("pinMode(2, INPUT);"), std::string::npos);
    EXPECT_NE(sketch.source.find("pinMode(7, OUTPUT);"), std::string::npos);
    EXPECT_NE(sketch.source.find("  if (digitalRead(2) == HIGH) {\n    digitalWrite(7, HIGH);\n  }"),
              std::string::npos)
        << sketch.source;
}

TEST(Codegen, ReadsTheChosenStateWithThePinMode) {
    Block mode = block("m", "pins_set_mode");
    mode.fields = {{"PIN", "2"}, {"MODE", "INPUT_PULLUP"}};
    Block write = block("w", "pins_digital_write");
    write.fields = {{"PIN", "7"}, {"STATE", "HIGH"}};
    Block read = block("r", "pins_digital_read");
    read.fields = {{"PIN", "2"}, {"STATE", "LOW"}};
    Block condition = block("if", "control_if");
    condition.inputs["CONDITION"].block = read;
    condition.statements["SUBSTACK"] = {write};
    const auto sketch = generate(withScript({block("hat", "events_when_program_starts"), mode, condition}));
    // Declared in setup() (before any read) and where the block is.
    EXPECT_NE(sketch.source.find("void setup() {\n  pinMode(2, INPUT_PULLUP);"), std::string::npos) << sketch.source;
    EXPECT_EQ(sketch.source.find("pinMode(2, INPUT);"), std::string::npos) << sketch.source;
    EXPECT_NE(sketch.source.find("  if (digitalRead(2) == LOW) {"), std::string::npos) << sketch.source;
}

TEST(Codegen, ReadsHighWhenTheStateIsMissing) {
    Block read = block("r", "pins_digital_read"); // projects saved before the state menu existed
    read.fields["PIN"] = "4";
    Block condition = block("if", "control_if");
    condition.inputs["CONDITION"].block = read;
    const auto sketch = generate(withScript({block("hat", "events_when_program_starts"), condition}));
    EXPECT_NE(sketch.source.find("if (digitalRead(4) == HIGH) {"), std::string::npos) << sketch.source;
    EXPECT_NE(sketch.source.find("pinMode(4, INPUT);"), std::string::npos) << sketch.source;
}

TEST(Codegen, WritesToTheSerialMonitor) {
    Block text = block("t", "serial_print");
    text.inputs["VALUE"].value = "Il a dit \"salut\" \\ ok";
    Block analog = block("a", "pins_analog_read");
    analog.fields["PIN"] = "A0";
    Block value = block("v", "serial_print");
    value.inputs["VALUE"].block = analog;
    const auto sketch = generate(withScript({block("hat", "events_when_program_starts"), text, value}));
    EXPECT_NE(sketch.source.find("void setup() {\n  Serial.begin(9600);"), std::string::npos) << sketch.source;
    // Outside the macro: MSVC's traditional preprocessor misreads a raw string with \" in a macro argument.
    const std::string printed = R"(Serial.println(F("Il a dit \"salut\" \\ ok"));)";
    EXPECT_NE(sketch.source.find(printed), std::string::npos) << sketch.source;
    EXPECT_NE(sketch.source.find("emb_print(analogRead(A0));"), std::string::npos) << sketch.source;
    EXPECT_NE(sketch.source.find("void emb_print(double value) {"), std::string::npos);
}

// Audit 2026-11-24 (#165): an int is 16 bits on AVR boards, so "analog value * 100" wrapped
// to a negative number on an Uno. Add, subtract and multiply compute in double, like divide.
TEST(Codegen, ComputesArithmeticInDoubleSoAvrIntsDoNotOverflow) {
    Block analog = block("a", "pins_analog_read");
    analog.fields["PIN"] = "A0";
    Block times = block("times", "operators_multiply");
    times.inputs["NUM1"].block = analog;
    times.inputs["NUM2"].value = "100";
    Block print = block("p", "serial_print");
    print.inputs["VALUE"].block = times;
    Block minutes = block("m", "operators_multiply");
    minutes.inputs["NUM1"].value = "1000";
    minutes.inputs["NUM2"].value = "60";
    Block plus = block("plus", "operators_add");
    plus.inputs["NUM1"].value = "30000";
    plus.inputs["NUM2"].block = minutes;
    Block minus = block("minus", "operators_subtract");
    minus.inputs["NUM1"].value = "-30000";
    minus.inputs["NUM2"].value = "10000";
    Block wait = block("w", "control_wait");
    wait.inputs["SECONDS"].block = plus;
    Block wait2 = block("w2", "control_wait");
    wait2.inputs["SECONDS"].block = minus;
    const auto sketch = generate(withScript({block("hat", "events_when_program_starts"), print, wait, wait2}));
    for (const char* expected : {"emb_print(((double)analogRead(A0) * 100));", "emb_wait(((double)30000 + ((double)1000 * 60)));",
                                 "emb_wait(((double)-30000 - 10000));"}) {
        EXPECT_NE(sketch.source.find(expected), std::string::npos) << expected << "\n" << sketch.source;
    }
}

TEST(Codegen, OpensTheSerialPortOnlyWhenUsed) {
    const auto sketch = generate(withScript({block("hat", "events_when_program_starts")}));
    EXPECT_EQ(sketch.source.find("Serial"), std::string::npos) << sketch.source;
}

TEST(Codegen, EscapesStringLiterals) {
    const std::string escaped = R"("a\"b\\c\nd\tef")"; // outside the macro, for MSVC (see above)
    EXPECT_EQ(emboite::codegen::stringLiteral("a\"b\\c\nd\te\rf\x01"), escaped);
    EXPECT_EQ(emboite::codegen::stringLiteral("été"), "\"été\"");
}

TEST(Codegen, UsesSafeDefaultsForMissingOrInvalidInputs) {
    Block write = block("w", "pins_analog_write");
    write.fields["PIN"] = "7; system()"; // not a pin: falls back to the default pin
    write.inputs["VALUE"].value = "beaucoup";
    Block condition = block("if", "control_if"); // no condition plugged in
    const auto sketch =
        generate(withScript({block("hat", "events_when_program_starts"), write, condition}));
    EXPECT_EQ(sketch.source.find("system"), std::string::npos);
    EXPECT_NE(sketch.source.find("constrain((int)(0), 0, 255)"), std::string::npos) << sketch.source;
    EXPECT_NE(sketch.source.find("if (false) {"), std::string::npos);
}

TEST(Codegen, GeneratesExpressionsAndVariables) {
    Project project;
    project.name = "Calcul";
    project.variables = {{"v1", "vitesse max", 2.5}, {"v2", "vitesse-max", 0}};
    Block sum = block("sum", "operators_add");
    sum.inputs["NUM1"].value = "1";
    Block get = block("get", "variables_get");
    get.fields["VARIABLE"] = "v1";
    sum.inputs["NUM2"].block = get;
    Block set = block("set", "variables_set");
    set.fields["VARIABLE"] = "v2";
    set.inputs["VALUE"].block = sum;
    Block repeat = block("rep", "control_repeat");
    repeat.inputs["TIMES"].value = "3";
    repeat.statements["SUBSTACK"] = {set};
    project.scripts.push_back({0, 0, {block("hat", "events_when_program_starts"), repeat}});

    const auto sketch = generate(project);
    EXPECT_NE(sketch.source.find("double var_vitesse_max = 2.5; // vitesse max"), std::string::npos);
    EXPECT_NE(sketch.source.find("double var_vitesse_max_2 = 0; // vitesse-max"), std::string::npos);
    EXPECT_NE(sketch.source.find("  for (long i1 = 0; i1 < (long)(3); ++i1) {\n"
                                 "    var_vitesse_max_2 = ((double)1 + var_vitesse_max);\n  }"),
              std::string::npos)
        << sketch.source;
}

// The line of an OLED screen follows the same rule as the live mode: a number cut to a whole one and
// kept between 1 and 8, and 1 when it is not a number (audit #288).
TEST(Codegen, ChoosesTheOledLineLikeTheLiveMode) {
    for (const auto& [text, line] : std::vector<std::pair<std::string, std::string>>{
             {"3", "3"}, {"9", "8"}, {"12", "8"}, {"0", "1"}, {"2.7", "2"}, {"abc", "1"}, {"", "1"}}) {
        Block oled = block("oled", "display_oled_print");
        oled.fields["LINE"] = text;
        oled.inputs["TEXT"].value = "x";
        const auto sketch = generate(withScript({block("hat", "events_when_program_starts"), oled}));
        EXPECT_NE(sketch.source.find("emb_oled_line(" + line + ", "), std::string::npos) << text << "\n" << sketch.source;
    }
}

TEST(Codegen, DividesLikeScratch) {
    Block divide = block("d", "operators_divide");
    divide.inputs["NUM1"].value = "1";
    divide.inputs["NUM2"].value = "2";
    Block wait = block("w", "control_wait");
    wait.inputs["SECONDS"].block = divide;
    const auto sketch = generate(withScript({block("hat", "events_when_program_starts"), wait}));
    EXPECT_NE(sketch.source.find("emb_wait(emb_div(1, 2));"), std::string::npos) << sketch.source;
    // 1 / 0 gives 0 as in the live mode, not inf (audit #288)
    EXPECT_NE(sketch.source.find("double emb_div(double a, double b) {\n  return b == 0 ? 0 : a / b;"), std::string::npos)
        << sketch.source;
}

TEST(Codegen, AddsHelpersOnlyWhenUsed) {
    EXPECT_EQ(generate(blink()).source.find("emb_random"), std::string::npos);
    Block random = block("r", "operators_random");
    random.inputs["FROM"].value = "1";
    random.inputs["TO"].value = "6";
    Block write = block("w", "pins_analog_write");
    write.fields["PIN"] = "9";
    write.inputs["VALUE"].block = random;
    const auto sketch = generate(withScript({block("hat", "events_when_program_starts"), write}));
    EXPECT_NE(sketch.source.find("long emb_random("), std::string::npos);
    EXPECT_NE(sketch.source.find("randomSeed(micros());"), std::string::npos);
}

TEST(Codegen, DrivesComponents) {
    Block rgb = block("rgb", "lights_rgb_color");
    rgb.fields = {{"RED_PIN", "9"}, {"GREEN_PIN", "10"}, {"BLUE_PIN", "11"}, {"COLOR", "CYAN"}};
    Block servo = block("servo", "motors_servo_write");
    servo.fields["PIN"] = "3";
    servo.inputs["ANGLE"].value = "45";
    Block note = block("note", "sound_note");
    note.fields["NOTE"] = "392";
    Block play = block("play", "sound_play_tone");
    play.fields["PIN"] = "8";
    play.inputs["FREQUENCY"].block = note;
    play.inputs["SECONDS"].value = "0,25";
    Block motor = block("motor", "motors_dc_run");
    motor.fields = {{"EN_PIN", "6"}, {"IN1_PIN", "7"}, {"IN2_PIN", "4"}, {"DIRECTION", "BACKWARD"}};
    motor.inputs["SPEED"].value = "50";
    Block stop = block("stop", "motors_dc_stop");
    const auto source =
        generate(withScript({block("hat", "events_when_program_starts"), rgb, servo, play, motor, stop})).source;
    for (const char* expected :
         {"#include <Servo.h>\n\nServo emb_servo_3;\n", "  emb_servo_3.attach(3);\n", "analogWrite(9, 0);",
          "analogWrite(10, 255);", "analogWrite(11, 255);", "emb_servo_3.write(constrain((int)(45), 0, 180));",
          "  emb_tone(8, 392);\n  emb_wait(0.25);\n  emb_quiet(8);\n", "  pinMode(pin, INPUT);\n", "void emb_tone(int pin, double frequency) {",
          "emb_motor(6, 7, 4, -1, 50);", "emb_motor(6, 7, 4, 0, 0);", "  pinMode(6, OUTPUT);"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
    EXPECT_EQ(source.find("pinMode(3,"), std::string::npos) << "attach() sets the servo pin";
    EXPECT_EQ(source.find("pinMode(8,"), std::string::npos) << "tone() sets a buzzer pin";
}

TEST(Codegen, KeepsABuzzerPinThatOtherBlocksDrive) {
    Block play = block("play", "sound_play_tone");
    play.fields["PIN"] = "8";
    Block off = block("off", "pins_digital_write");
    off.fields = {{"PIN", "8"}, {"STATE", "LOW"}};
    const auto source = generate(withScript({block("hat", "events_when_program_starts"), play, off})).source;
    EXPECT_EQ(source.find("emb_quiet"), std::string::npos) << source;
    EXPECT_NE(source.find("  noTone(8);\n  digitalWrite(8, LOW);"), std::string::npos) << source;
    EXPECT_NE(source.find("  pinMode(8, OUTPUT);"), std::string::npos) << source;
}

TEST(Codegen, ReadsSensors) {
    Block distance = block("distance", "sensors_distance");
    distance.fields = {{"TRIG_PIN", "12"}, {"ECHO_PIN", "11"}};
    Block print = block("print", "serial_print");
    print.inputs["VALUE"].block = distance;
    Block button = block("button", "sensors_button_pressed");
    button.fields["PIN"] = "2";
    Block until = block("until", "control_wait_until");
    until.inputs["CONDITION"].block = button;
    Block light = block("light", "sensors_light");
    light.fields["PIN"] = "A1";
    Block print2 = block("print2", "serial_print");
    print2.inputs["VALUE"].block = light;
    const auto source =
        generate(withScript({block("hat", "events_when_program_starts"), print, until, print2})).source;
    for (const char* expected :
         {"emb_print(emb_distance(12, 11));", "double emb_distance(int trig, int echo) {", "pinMode(12, OUTPUT);",
          "pinMode(11, INPUT);", "pinMode(2, INPUT_PULLUP);", "while (!(digitalRead(2) == LOW)) {",
          "emb_print((analogRead(A1) * 100.0 / 1023.0));"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
}

Project withBlinkFunction() {
    Block call = block("call", "functions_call");
    call.fields["FUNCTION"] = "f";
    Block forever = block("loop", "control_forever");
    forever.statements["SUBSTACK"] = {call};
    Project project = withScript({block("hat", "events_when_program_starts"), forever});
    project.functions = {{"f", "clignoter vite", {}}};
    Block define = block("define", "functions_define");
    define.fields["FUNCTION"] = "f";
    project.scripts.push_back({300, 0, {define, led("on", "ON"), wait("w", "0.1"), led("off", "OFF"), wait("w2", "0.1")}});
    return project;
}

TEST(Codegen, WritesFunctionsAsCppFunctions) {
    const auto sketch = generate(withBlinkFunction());
    for (const char* expected : {"void emb_function_clignoter_vite();\n", "void emb_function_clignoter_vite() {\n"
                                 "  digitalWrite(LED_BUILTIN, HIGH);\n  emb_wait(0.1);\n",
                                 "void loop() {\n  emb_function_clignoter_vite();\n}"}) {
        EXPECT_NE(sketch.source.find(expected), std::string::npos) << expected << "\n" << sketch.source;
    }
    EXPECT_EQ(lines(sketch.source).at(sketch.blockLines.at("on") - 1), "  digitalWrite(LED_BUILTIN, HIGH);");
}

TEST(Codegen, WritesFunctionsInsideScriptsThatRunSideBySide) {
    Project project = withBlinkFunction();
    project.scripts.push_back({600, 0, {block("hat2", "events_when_program_starts"), led("on2", "ON")}});
    const auto source = generate(project).source;
    EXPECT_EQ(source.find("void emb_function_"), std::string::npos) << source;
    EXPECT_NE(source.find("{ // clignoter vite\n      digitalWrite(LED_BUILTIN, HIGH);\n      EMB_WAIT(task, 0.1);"),
              std::string::npos)
        << source;
}

/// "biper (fois) (durée)": the function waits "durée" seconds; called with 3 and 0.5 + 0.25.
Project withInputs() {
    Block sum = block("sum", "operators_add");
    sum.inputs["NUM1"].value = "0.5";
    sum.inputs["NUM2"].value = "0.25";
    Block call = block("call", "functions_call");
    call.fields["FUNCTION"] = "f";
    call.inputs["ARG1"].value = "3";
    call.inputs["ARG2"].block = sum;
    Project project = withScript({block("hat", "events_when_program_starts"), call});
    project.functions = {{"f", "biper", {"fois", "durée"}}};
    Block define = block("define", "functions_define");
    define.fields["FUNCTION"] = "f";
    Block input = block("p", "functions_parameter");
    input.fields["NAME"] = "durée";
    Block pause = block("w", "control_wait");
    pause.inputs["SECONDS"].block = input;
    project.scripts.push_back({300, 0, {define, led("on", "ON"), pause}});
    return project;
}

TEST(Codegen, GivesTheInputsOfAFunctionAsParameters) {
    const auto source = generate(withInputs()).source;
    for (const char* expected : {"void emb_function_biper(double arg_fois, double arg_duree);\n",
                                 "void emb_function_biper(double arg_fois, double arg_duree) {\n",
                                 "  emb_wait(arg_duree);\n", "emb_function_biper(3, ((double)0.5 + 0.25));"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
}

TEST(Codegen, KeepsTheInputsOfFunctionsInGlobalsWhenScriptsRunSideBySide) {
    Project project = withInputs();
    project.scripts.push_back({600, 0, {block("hat2", "events_when_program_starts"), led("on2", "ON")}});
    const auto source = generate(project).source;
    for (const char* expected : {"double emb_arg_duree_2 = 0; // input \"durée\" of biper\n",
                                 "emb_arg_fois_1 = 3;\n", "emb_arg_duree_2 = ((double)0.5 + 0.25);\n",
                                 "EMB_WAIT(task, emb_arg_duree_2);"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
}

TEST(Codegen, ReadsTheJoystickAndTheMotionAndObstacleSensors) {
    const auto with = [](Block result, std::map<std::string, std::string> fields) {
        result.fields = std::move(fields);
        return result;
    };
    const auto lightIf = [&](const char* id, Block condition) {
        Block test = block(id, "control_if");
        test.inputs["CONDITION"].block = std::move(condition);
        test.statements["SUBSTACK"] = {led(std::string(id) + "led", "ON")};
        return test;
    };
    Block axis = with(block("x", "sensors_joystick"), {{"AXIS", "Y"}, {"X_PIN", "A0"}, {"Y_PIN", "A1"}, {"SW_PIN", "2"}});
    Block print = block("print", "serial_print");
    print.inputs["VALUE"].block = axis;
    const auto source =
        generate(withScript({block("hat", "events_when_program_starts"), print,
                             lightIf("left", with(block("l", "sensors_joystick_direction"), {{"DIRECTION", "LEFT"}})),
                             lightIf("down", with(block("d", "sensors_joystick_direction"), {{"DIRECTION", "DOWN"}})),
                             lightIf("press", block("p", "sensors_joystick_pressed")),
                             lightIf("motion", with(block("m", "sensors_motion"), {{"PIN", "3"}})),
                             lightIf("near", with(block("o", "sensors_obstacle"), {{"PIN", "4"}}))}))
            .source;
    for (const char* expected : {"(analogRead(A1) * 100.0 / 1023.0)", "if (analogRead(A0) < 256) {",
                                 "if (analogRead(A1) > 767) {", "if (digitalRead(2) == LOW) {",
                                 "if (digitalRead(3) == HIGH) {", "if (digitalRead(4) == LOW) {",
                                 "pinMode(2, INPUT_PULLUP);", "pinMode(3, INPUT);", "pinMode(4, INPUT_PULLUP);"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
}

TEST(Codegen, DrivesTheFourDigitDisplayWithoutPinMode) {
    Block show = block("show", "display_digits_show");
    show.inputs["VALUE"].value = "7";
    Block clear = block("clear", "display_digits_clear");
    const auto source = generate(withScript({block("hat", "events_when_program_starts"), show, clear})).source;
    for (const char* expected : {"void emb_tm_show(int clk, int dio, bool show, long value) {", "emb_tm_show(4, 5, true, lround(7));",
                                 "emb_tm_show(4, 5, false, 0);"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
    EXPECT_EQ(source.find("pinMode(4, OUTPUT);"), std::string::npos) << "the display sets its own pins\n" << source;
}

TEST(Codegen, TurnsAStepperMotorWithTheSameStepsAsTheFirmware) {
    Block turn = block("turn", "motors_stepper_turn");
    turn.inputs["DEGREES"].value = "360";
    const auto source = generate(withScript({block("hat", "events_when_program_starts"), turn})).source;
    for (const char* expected : {"void emb_stepper(int in1, int in2, int in3, int in4, double degrees, double rpm) {",
                                 "static const byte phases[4] = {0b1100, 0b0110, 0b0011, 0b1001};",
                                 "emb_stepper(8, 9, 10, 11, 360, 10);", "pinMode(8, OUTPUT);", "pinMode(11, OUTPUT);"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
}

TEST(Codegen, UsesComponentLibraries) {
    Block temperature = block("t", "sensors_temperature");
    temperature.fields = {{"MODEL", "DHT22"}, {"PIN", "3"}};
    Block lcd = block("lcd", "display_lcd_print");
    lcd.fields["LINE"] = "2";
    lcd.inputs["TEXT"].block = temperature;
    Block humidity = block("h", "sensors_humidity");
    humidity.fields = {{"MODEL", "DHT11"}, {"PIN", "3"}}; // the first block gives the model
    Block oled = block("oled", "display_oled_print");
    oled.inputs["TEXT"].value = "Fête \"ici\"";
    Block oled2 = block("oled2", "display_oled_print");
    oled2.fields["LINE"] = "3";
    oled2.inputs["TEXT"].block = humidity;
    Block fill = block("fill", "lights_neopixel_fill");
    fill.fields = {{"PIN", "5"}, {"COLOR", "YELLOW"}};
    fill.inputs["COUNT"].value = "12";
    Block one = block("one", "lights_neopixel_set");
    one.fields["PIN"] = "5"; // default count (8): the strip keeps the longest one
    Block show = block("show", "lights_matrix_show");
    show.fields["IMAGE"] = "HEART";
    Block dot = block("dot", "lights_matrix_dot");
    const auto source = generate(withScript({block("hat", "events_when_program_starts"), lcd, oled, oled2, fill, one,
                                             show, dot, block("clear", "display_lcd_clear")}))
                            .source;
    for (const char* expected :
         // NOLINTNEXTLINE(bugprone-suspicious-missing-comma): one line of C++ continued on purpose
         {"#include <Adafruit_NeoPixel.h>\n#include <DHT.h>\n#include <LiquidCrystal_I2C.h>\n#include <U8x8lib.h>\n"
          "#include <Wire.h>\n",
          "DHT emb_dht_3(3, DHT22);", "  emb_dht_3.begin();", "emb_lcd_line(2, emb_text(emb_dht_read(emb_dht_3, emb_dht_3_last, false)));",
          "emb_oled_line(1, F(\"Fete \\\"ici\\\"\"));", "emb_oled_line(3, emb_text(emb_dht_read(emb_dht_3, emb_dht_3_last, true)));",
          "  emb_lcd_begin();", "  emb_oled.begin();\n  emb_oled.setFont(u8x8_font_chroma48medium8_r);",
          "Adafruit_NeoPixel emb_strip_5(12, 5, NEO_GRB + NEO_KHZ800);", "  emb_strip_5.begin();",
          "emb_strip_5.fill(emb_strip_5.Color(255, 160, 0));", "emb_pixel(emb_strip_5, 1, emb_strip_5.Color(255, 0, 0));",
          "byte emb_matrix_12_11_10[8];", "  emb_matrix_settings(din, clk, cs);\n  for (byte row = 0; row < 8; row++) {", "  emb_matrix_init(12, 11, 10);",
          "static const byte image[8] = {0x00, 0x66, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C, 0x18};",
          "emb_matrix_image(12, 11, 10, emb_matrix_12_11_10, image);",
          "emb_matrix_dot(12, 11, 10, emb_matrix_12_11_10, 1, 1, true);", "emb_lcd->clear();"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
    EXPECT_EQ(source.find("DHT11"), std::string::npos);
    EXPECT_EQ(source.find("pinMode(3,"), std::string::npos) << "the DHT library sets its pin";
    EXPECT_EQ(source.find("pinMode(5,"), std::string::npos) << "the NeoPixel library sets its pin";
}

TEST(Codegen, Drives16PinLcdScreens) {
    Block print = block("print", "display_lcd16_print");
    print.fields["LINE"] = "2";
    print.inputs["TEXT"].value = "Élève";
    Block other = block("other", "display_lcd16_print");
    other.fields = {{"RS_PIN", "2"}, {"E_PIN", "3"}, {"D4_PIN", "4"}, {"D5_PIN", "5"}, {"D6_PIN", "6"}, {"D7_PIN", "A0"}};
    Block clear = block("clear", "display_lcd16_clear");
    Block led = block("led", "pins_digital_write");
    led.fields["PIN"] = "13";
    const auto sketch = generate(withScript({block("hat", "events_when_program_starts"), print, other, clear, led}));
    const std::string& source = sketch.source;
    for (const char* expected :
         {"#include <LiquidCrystal.h>\n", "LiquidCrystal emb_lcd16_12_11_10_9_8_7(12, 11, 10, 9, 8, 7);",
          "LiquidCrystal emb_lcd16_2_3_4_5_6_A0(2, 3, 4, 5, 6, A0);", "  emb_lcd16_12_11_10_9_8_7.begin(16, 2);",
          "  emb_lcd16_2_3_4_5_6_A0.begin(16, 2);", "void emb_lcd16_line(LiquidCrystal& lcd, int row, const String& text) {",
          "emb_lcd16_line(emb_lcd16_12_11_10_9_8_7, 2, F(\"Eleve\"));",
          "emb_lcd16_line(emb_lcd16_2_3_4_5_6_A0, 1, F(\"Bonjour !\"));", "emb_lcd16_12_11_10_9_8_7.clear();",
          "  pinMode(13, OUTPUT);"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
    EXPECT_EQ(source.find("pinMode(12,"), std::string::npos) << "the LiquidCrystal library sets its pins";
    EXPECT_EQ(source.find("LiquidCrystal emb_lcd16_12_11_10_9_8_7", source.find("LiquidCrystal emb_lcd16_12_11_10_9_8_7") + 1),
              std::string::npos)
        << "one object per wiring";
    EXPECT_EQ(emboite::toolchain::requiredLibraries(source), (std::vector<std::string>{"LiquidCrystal"}));
}

TEST(Codegen, AdaptsToTheEsp32) {
    Block servo = block("servo", "motors_servo_write");
    servo.fields["PIN"] = "13";
    Block knob = block("knob", "sensors_potentiometer");
    knob.fields["PIN"] = "34";
    Block print = block("print", "serial_print");
    print.inputs["VALUE"].block = knob;
    const auto source =
        generate(withScript({block("hat", "events_when_program_starts"), led("on", "ON"), servo, print}, "esp32")).source;
    for (const char* expected : {"#include <ESP32Servo.h>\n", "  pinMode(2, OUTPUT);", "digitalWrite(2, HIGH);",
                                 "  analogReadResolution(10);", "emb_servo_13.attach(13);", "analogRead(34)"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
    EXPECT_EQ(source.find("LED_BUILTIN"), std::string::npos) << source;
    EXPECT_EQ(source.find("<Servo.h>"), std::string::npos) << source;
    EXPECT_EQ(emboite::toolchain::requiredLibraries(source), (std::vector<std::string>{"ESP32Servo"}));
    // Arduino boards keep LED_BUILTIN and need no resolution change.
    const auto uno = generate(withScript({block("hat", "events_when_program_starts"), led("on", "ON")})).source;
    EXPECT_NE(uno.find("digitalWrite(LED_BUILTIN, HIGH);"), std::string::npos);
    EXPECT_EQ(uno.find("analogReadResolution"), std::string::npos);
}

TEST(Codegen, TalksToThePhoneOverBluetooth) {
    Block sent = block("sent", "phone_received");
    sent.inputs["MESSAGE"].value = "Éteins";
    Block when = block("if", "control_if");
    when.inputs["CONDITION"].block = sent;
    Block answer = block("answer", "phone_send");
    answer.inputs["VALUE"].value = "Lampe éteinte";
    Block number = block("number", "phone_number");
    Block print = block("print", "phone_send");
    print.inputs["VALUE"].block = number;
    when.statements["SUBSTACK"] = {led("off", "OFF"), answer, print};
    const auto source = generate(withScript({block("hat", "events_when_program_starts"), when}, "esp32")).source;
    for (const char* expected : {"#include <BluetoothSerial.h>\n", "BluetoothSerial emb_phone;", "  emb_phone_begin();",
                                 "if (emb_phone_received(String(\"Éteins\"))) {",
                                 "emb_phone.println(String(\"Lampe éteinte\"));",
                                 "emb_phone.println(emb_text(emb_phone_number()));", "String emb_text(double value)",
                                 "bool emb_phone_received(const String& message)"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
    EXPECT_TRUE(emboite::toolchain::requiredLibraries(source).empty()); // part of the ESP32 tools
}

TEST(Codegen, TalksToThePhoneThroughAnHc05Module) {
    Block module = block("module", "phone_module");
    module.fields = {{"RX_PIN", "10"}, {"TX_PIN", "11"}};
    Block sent = block("sent", "phone_received");
    sent.inputs["MESSAGE"].value = "allume";
    Block when = block("if", "control_if");
    when.inputs["CONDITION"].block = sent;
    Block answer = block("answer", "phone_send");
    answer.inputs["VALUE"].value = "ok";
    when.statements["SUBSTACK"] = {led("on", "ON"), answer};
    auto project = withScript({block("hat", "events_when_program_starts"), module, when}, "uno");
    auto source = generate(project).source;
    for (const char* expected : {"#include <SoftwareSerial.h>\n", "SoftwareSerial emb_phone(10, 11);",
                                 "  emb_phone.begin(9600);", "if (emb_phone_received(String(\"allume\"))) {",
                                 "emb_phone.println(String(\"ok\"));"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
    for (const char* unwanted : {"BluetoothSerial", "esp_read_mac", "pinMode(10", "pinMode(11"}) {
        EXPECT_EQ(source.find(unwanted), std::string::npos) << unwanted << "\n" << source;
    }
    // On a serial port of the Mega.
    project.boardId = "mega";
    project.scripts[0].blocks[1].fields = {{"RX_PIN", "19"}, {"TX_PIN", "18"}};
    source = generate(project).source;
    EXPECT_NE(source.find("HardwareSerial& emb_phone = Serial1;"), std::string::npos) << source;
    EXPECT_EQ(source.find("SoftwareSerial"), std::string::npos) << source;
}

TEST(Codegen, LightsTheEsp8266LedWithLow) {
    Block level = block("level", "pins_analog_write");
    level.fields["PIN"] = "D5";
    level.inputs["VALUE"].value = "128";
    const auto source = generate(withScript({block("hat", "events_when_program_starts"), led("on", "ON"),
                                             led("off", "OFF"), level},
                                            "esp8266"))
                            .source;
    for (const char* expected : {"  pinMode(2, OUTPUT);", "digitalWrite(2, LOW);\n  digitalWrite(2, HIGH);",
                                 "analogWrite(D5, "}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
    EXPECT_EQ(source.find("analogReadResolution"), std::string::npos) << source;
}

TEST(Codegen, WritesPicoPinsByNumber) {
    // "GP13" is printed on the Pico but is not a name of its Arduino core: the sketch uses 13.
    Block level = block("level", "pins_analog_write");
    level.fields["PIN"] = "GP13";
    level.inputs["VALUE"].value = "128";
    const auto source =
        generate(withScript({block("hat", "events_when_program_starts"), level}, "pico")).source;
    EXPECT_NE(source.find("analogWrite(13, "), std::string::npos) << source;
    EXPECT_EQ(source.find("GP13"), std::string::npos) << source;
}

TEST(Codegen, AsciiText) {
    EXPECT_EQ(emboite::codegen::asciiText("Élève à l'œil ½ 😀"), "Eleve a l'oeil ? ?");
    EXPECT_EQ(emboite::codegen::asciiText("a\tb\nc"), "abc");
}

TEST(Codegen, RunsSeveralScriptsSideBySide) {
    // Two "when the program starts" scripts must blink at their own pace, as in Scratch.
    Project project = blink();
    Block forever = block("loop2", "control_forever");
    Block repeat = block("repeat", "control_repeat");
    repeat.inputs["TIMES"].value = "3";
    repeat.statements["SUBSTACK"] = {wait("w3", "0.3")};
    forever.statements["SUBSTACK"] = {repeat};
    project.scripts.push_back({300, 0, {block("hat2", "events_when_program_starts"), forever}});
    const auto source = generate(project).source;
    for (const char* expected : {"void emb_script1() {", "void emb_script2() {", "  emb_script1();\n  emb_script2();\n}",
                                 "EMB_WAIT(task, 0.5);", "EMB_WAIT(task, 0.3);", "long emb_i1;",
                                 "for (emb_i1 = 0; emb_i1 < (long)(3); ++emb_i1) {", "EMB_YIELD(task);"}) {
        EXPECT_NE(source.find(expected), std::string::npos) << expected << "\n" << source;
    }
    EXPECT_EQ(source.find("delay("), std::string::npos) << "a wait must not block the other script";
    // Block lines still point at the code of each block.
    const auto sketch = generate(project);
    EXPECT_EQ(lines(sketch.source).at(sketch.blockLines.at("w3") - 1), "      EMB_WAIT(task, 0.3);");
}

TEST(Codegen, KeepsTheClassicFormForASingleScript) {
    const auto source = generate(blink()).source;
    EXPECT_EQ(source.find("EMBOITE_"), std::string::npos);
    EXPECT_NE(source.find("void loop() {\n  digitalWrite(LED_BUILTIN, HIGH);"), std::string::npos);
}

TEST(Codegen, NumberLiterals) {
    using emboite::codegen::numberLiteral;
    EXPECT_EQ(numberLiteral("12"), "12");
    EXPECT_EQ(numberLiteral(" 1,5 "), "1.5");
    EXPECT_EQ(numberLiteral("-0.25"), "-0.25");
    EXPECT_EQ(numberLiteral(""), "0");
    EXPECT_EQ(numberLiteral("abc"), "0");
    EXPECT_EQ(numberLiteral("1e999"), "0");
    EXPECT_EQ(numberLiteral("3)); evil("), "0");
}

TEST(Codegen, Identifiers) {
    using emboite::codegen::identifier;
    EXPECT_EQ(identifier("score"), "score");
    EXPECT_EQ(identifier("vitesse max"), "vitesse_max");
    EXPECT_EQ(identifier("2 joueurs"), "_2_joueurs");
    EXPECT_EQ(identifier("luminosité"), "luminosite");
    EXPECT_EQ(identifier("Ça marche"), "Ca_marche");
    EXPECT_EQ(identifier("😀"), "variable");
    EXPECT_EQ(identifier("a😀b"), "a_b");
}

} // namespace

// Reported by the user: a String variable of "My code" used by blocks.
TEST(Codegen, MyCodeStringVariablesWorkInNumberAndTextSlots) {
    const auto project = fromJson(R"json({
      "format": "scratch2arduino-project", "formatVersion": 2, "name": "str", "board": "uno", "variables": [],
      "scripts": [{"x": 0, "y": 0, "blocks": [
        {"id": "s", "type": "events_when_program_starts"},
        {"id": "set", "type": "mycode_set", "fields": {"NAME": "str"}, "inputs": {"VALUE": {"value": "5"}}},
        {"id": "print", "type": "serial_print",
         "inputs": {"VALUE": {"block": {"id": "g1", "type": "mycode_get", "fields": {"NAME": "str"}}}}},
        {"id": "wait", "type": "control_wait",
         "inputs": {"SECONDS": {"block": {"id": "g2", "type": "mycode_get", "fields": {"NAME": "str"}}}}},
        {"id": "set2", "type": "mycode_set", "fields": {"NAME": "_f"}, "inputs": {"VALUE": {"value": "1.5"}}}]}],
      "userCode": {"language": "cpp", "code": "String str = \"\";\nfloat _f;\n"}})json");
    ASSERT_TRUE(project.ok());
    const std::string code = generate(project.value()).source;
    EXPECT_NE(code.find("str = emb_text(5);"), std::string::npos) << code;
    EXPECT_NE(code.find("emb_print(str);"), std::string::npos) << code;
    EXPECT_NE(code.find("void emb_print(const String& value)"), std::string::npos) << code;
    EXPECT_NE(code.find("emb_wait(str.toFloat());"), std::string::npos) << code;
    EXPECT_NE(code.find("_f = 1.5;"), std::string::npos) << code;
}

namespace {

TEST(Codegen, PutsMyCodeBeforeTheBlocksInOneFile) {
    Project project;
    project.name = "p";
    project.boardId = "uno";
    Block hat;
    hat.id = "hat";
    hat.type = "events_when_program_starts";
    Block call;
    call.id = "call";
    call.type = "mycode_call";
    call.fields["NAME"] = "flash";
    project.scripts.push_back({0, 0, {hat, call}});
    project.userCode = UserCode{ProgramLanguage::Python, "def flash():\n    delay(10)\n"};
    const std::string single = emboite::codegen::singleFileSketch(project);
    EXPECT_EQ(single.find("my_code.h"), std::string::npos) << single;
    const auto mine = single.find("void flash(");
    ASSERT_NE(mine, std::string::npos) << single;
    EXPECT_NE(single.find("flash();", mine + 1), std::string::npos) << single;
    EXPECT_LT(single.find("// ----- My code -----"), mine);
    EXPECT_LT(mine, single.find("// ----- Blocks -----"));
    EXPECT_NE(single.find("void setup()"), std::string::npos);

    project.userCode.reset(); // no "My code": the code of the blocks only
    EXPECT_EQ(emboite::codegen::singleFileSketch(project), generate(project).source);
}

TEST(Codegen, KeepsTheBoardPasswordForTheLiveMode) {
    // Audit #175: the "board's Wi-Fi password" block and boardWifiPassword() are for the Live mode
    // only; an uploaded program compiles, and the password stays out of it.
    Project project;
    project.name = "p";
    project.boardId = "esp32";
    Block hat;
    hat.id = "hat";
    hat.type = "events_when_program_starts";
    Block password;
    password.id = "pw";
    password.type = "phone_wifi_password";
    password.fields["PASSWORD"] = "robot-de-lea";
    project.scripts.push_back({0, 0, {hat, password}});
    project.userCode = UserCode{ProgramLanguage::Python, "boardWifiPassword('robot-de-lea')\n"};
    const std::string single = emboite::codegen::singleFileSketch(project);
    EXPECT_EQ(single.find("robot-de-lea\""), single.rfind("robot-de-lea\"")) << single; // only in My code
    const auto defined = single.find("inline void boardWifiPassword(const char*) {}");
    ASSERT_NE(defined, std::string::npos) << single;
    EXPECT_LT(defined, single.find("// ----- My code -----"));

    // A C++ "My code" that defines it itself: no second definition.
    project.userCode = UserCode{ProgramLanguage::Cpp, "void boardWifiPassword(const char*) {}\n"};
    EXPECT_EQ(emboite::codegen::singleFileSketch(project).find("inline void boardWifiPassword"), std::string::npos);
}

} // namespace
