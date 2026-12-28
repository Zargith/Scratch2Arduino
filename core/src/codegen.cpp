#include "emboite/codegen.hpp"
#include "emboite/convert.hpp"
#include "emboite/resources.hpp"

#include "emboite/usercode.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <string_view>
#include <vector>

namespace emboite::codegen {

namespace {

using project::Block;
using project::Project;
using project::Stack;

constexpr std::string_view kIndent = "  ";

/// Arduino helpers written into the sketch when its blocks need them, in this order
/// (resources/sketch-helpers/<name>.inc; "tasks" is written apart, before the scripts).
constexpr std::array<const char*, 20> kHelperOrder = {
    "print", "wait",  "tone", "quiet", "distance", "motor", "digits", "stepper", "text", "phone_esp32",
    "phone", "dht",   "lcd",  "lcd16", "oled",     "pixel", "matrix", "random",  "map",  "div"};

enum class PinMode { Input, InputPullup, Output };

/// The line of an OLED screen (1 to 8) a "LINE" field means. The same rule as the live mode (a number,
/// cut to a whole one, kept between 1 and 8; 1 when it is not a number), so that both do the same.
int oledLineNumber(const std::string& text) {
    std::string trimmed;
    for (const char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            trimmed += c == ',' ? '.' : c;
        }
    }
    std::istringstream stream(trimmed);
    stream.imbue(std::locale::classic());
    double value = 0;
    stream >> value;
    if (trimmed.empty() || stream.fail() || !stream.eof() || !std::isfinite(value)) {
        return 1;
    }
    return static_cast<int>(std::clamp(value, 1.0, 8.0));
}

std::string formatNumber(double value) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(15) << value;
    return stream.str();
}

std::string oneLine(std::string text) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::replace(text.begin(), text.end(), '\r', ' ');
    return text;
}

/// Lines of one function body, with the index of the first line of each block.
struct Body {
    std::vector<std::string> lines;
    std::map<std::string, int> blockLines;
    std::set<std::string> wrappers; ///< Hats and "forever": they share the line of their first block.

    void add(int depth, const std::string& text) {
        std::string line;
        for (int i = 0; i < depth; ++i) {
            line += kIndent;
        }
        lines.push_back(line + text);
    }

    void mark(const std::string& blockId) {
        if (!blockId.empty()) {
            blockLines.emplace(blockId, static_cast<int>(lines.size()));
        }
    }

    void markWrapper(const std::string& blockId) {
        mark(blockId);
        if (!blockId.empty()) {
            wrappers.insert(blockId);
        }
    }
};

class Generator {
public:
    Generator(const Project& project, const BlockCatalog& catalog, const Board* board)
        : project_(project), catalog_(catalog), board_(board) {
        std::set<std::string> used;
        for (const project::Variable& variable : project.variables) {
            const std::string base = "var_" + identifier(variable.name);
            std::string name = base;
            for (int suffix = 2; used.count(name) != 0; ++suffix) {
                name = base + "_" + std::to_string(suffix);
            }
            used.insert(name);
            variables_[variable.id] = name;
        }
        for (const project::Function& function : project.functions) {
            const std::string base = "emb_function_" + identifier(function.name);
            std::string name = base;
            for (int suffix = 2; used.count(name) != 0; ++suffix) {
                name = base + "_" + std::to_string(suffix);
            }
            used.insert(name);
            functions_[function.id] = name;
            // Its inputs: C++ parameters "arg_<name>", unique within the function.
            std::set<std::string> taken;
            auto& parameters = parameters_[function.id];
            for (std::size_t i = 0; i < function.parameters.size() && i < project::kMaxFunctionParameters; ++i) {
                const std::string stem = "arg_" + identifier(function.parameters[i]);
                std::string parameter = stem;
                for (int suffix = 2; taken.count(parameter) != 0; ++suffix) {
                    parameter = stem + "_" + std::to_string(suffix);
                }
                taken.insert(parameter);
                parameters.emplace_back(function.parameters[i], parameter);
            }
        }
        for (const project::Script& script : project.scripts) {
            if (!script.blocks.empty() && script.blocks.front().type == kDefine) {
                definitions_.emplace(field(script.blocks.front(), "FUNCTION"), &script);
            }
            for (const Block& block : script.blocks) {
                findSharedPins(block);
            }
        }
    }

    Sketch run() {
        std::size_t runnable = 0;
        for (const project::Script& script : project_.scripts) {
            runnable += !script.blocks.empty() && isStart(script.blocks.front()) ? 1 : 0;
        }
        // Several scripts must run side by side, as in Scratch: each becomes a task that gives
        // way at every wait and every loop turn. A single script keeps the classic Arduino form.
        tasks_ = runnable > 1;
        for (const project::Script& script : project_.scripts) {
            if (!script.blocks.empty() && script.blocks.front().type == kDefine && !tasks_) {
                function(script);
                continue;
            }
            if (script.blocks.empty() || !isStart(script.blocks.front())) {
                continue; // Scratch rule: loose blocks do not run; functions run when called.
            }
            if (tasks_) {
                Body task;
                task.markWrapper(script.blocks.front().id);
                for (std::size_t i = 1; i < script.blocks.size(); ++i) {
                    statement(task, script.blocks[i], 1);
                }
                tasks_bodies_.push_back(std::move(task));
                continue;
            }
            setup_.markWrapper(script.blocks.front().id);
            const std::size_t last = script.blocks.size() - 1;
            for (std::size_t i = 1; i < script.blocks.size(); ++i) {
                const Block& block = script.blocks[i];
                if (i == last && block.type == "control_forever") {
                    loop_.markWrapper(block.id);
                    statements(loop_, block, "SUBSTACK", 1);
                } else {
                    statement(setup_, block, 1);
                }
            }
        }
        return assemble();
    }

    static HandledBlocks handledBlocks() {
        HandledBlocks handled;
        for (const auto& [type, handler] : statementHandlers()) {
            handled.statements.emplace(type);
        }
        for (const auto& [type, handler] : valueHandlers()) {
            handled.values.emplace(type);
        }
        return handled;
    }

private:
    static constexpr std::string_view kDefine = "functions_define";

    /// A hat that starts a script when the program starts (not a function definition).
    bool isStart(const Block& block) const {
        const BlockDefinition* definition = catalog_.find(block.type);
        return definition != nullptr && definition->shape == BlockShape::Hat && block.type != kDefine;
    }

    /// A "define" script as a C++ function (single-script programs).
    void function(const project::Script& script) {
        const auto name = functions_.find(field(script.blocks.front(), "FUNCTION"));
        if (name == functions_.end() || generatedFunctions_.count(name->second) != 0) {
            return; // the validator reports a missing or duplicated function
        }
        generatedFunctions_.insert(name->second);
        const std::string id = field(script.blocks.front(), "FUNCTION");
        std::string signature = "void " + name->second + "(";
        Scope scope;
        for (const auto& [input, parameter] : parameters_[id]) {
            signature += (scope.empty() ? "double " : ", double ") + parameter;
            scope.emplace(input, parameter);
        }
        signature += ')';
        scopes_.push_back(std::move(scope));
        Body body;
        body.markWrapper(script.blocks.front().id);
        for (std::size_t i = 1; i < script.blocks.size(); ++i) {
            statement(body, script.blocks[i], 1);
        }
        scopes_.pop_back();
        functionBodies_.emplace_back(signature, std::move(body));
    }

    // --- arguments -------------------------------------------------------------------

    std::string defaultValue(const Block& block, std::string_view name) const {
        const BlockDefinition* definition = catalog_.find(block.type);
        const BlockArg* arg = definition != nullptr ? definition->findArg(name) : nullptr;
        return arg != nullptr ? arg->defaultValue : std::string{};
    }

    std::string field(const Block& block, const std::string& name) const {
        auto found = block.fields.find(name);
        if (found != block.fields.end() && !found->second.empty()) {
            return found->second;
        }
        return defaultValue(block, name);
    }

    std::string number(const Block& block, const std::string& name) {
        auto found = block.inputs.find(name);
        if (found == block.inputs.end()) {
            return numberLiteral(defaultValue(block, name));
        }
        if (found->second.block) {
            // A String of "My code" in a number slot: its number ("12.5" -> 12.5).
            return expression(*found->second.block) + (isUserText(*found->second.block) ? ".toFloat()" : "");
        }
        return numberLiteral(found->second.value);
    }

    /// A "My code" block giving an Arduino String (a String variable, or a function returning one).
    bool isUserText(const Block& block) const {
        const bool get = block.type == usercode::kGetBlock;
        if (!get && block.type != usercode::kValueBlock) {
            return false;
        }
        const auto* found =
            userDeclaration(block, get ? usercode::Declaration::Kind::Variable : usercode::Declaration::Kind::Function);
        return found != nullptr && found->text;
    }

    std::string condition(const Block& block, const std::string& name) {
        auto found = block.inputs.find(name);
        if (found != block.inputs.end() && found->second.block) {
            return expression(*found->second.block);
        }
        return "false";
    }

    /// Pin chosen in a menu, as written in the sketch ("13", "A0"); the default when invalid.
    std::string pinLabel(const Block& block, const std::string& name) const {
        std::string label = field(block, name);
        if (const Pin* found = board_ != nullptr ? board_->findPin(label) : nullptr) {
            label = board_->sketchPinNames ? found->label : std::to_string(found->number);
        }
        const bool valid = !label.empty() && std::all_of(label.begin(), label.end(), [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) != 0;
        });
        if (!valid) {
            label = defaultValue(block, name);
            if (label.empty()) {
                label = "13";
            }
        }
        return label;
    }

    std::string pin(const Block& block, const std::string& name, PinMode mode) {
        const std::string label = pinLabel(block, name);
        // A pin used as an output anywhere stays an output; a pin set as an input with
        // pull-up keeps it when it is read.
        auto [it, inserted] = pinModes_.emplace(label, mode);
        if (!inserted && mode != PinMode::Input && it->second != PinMode::Output) {
            it->second = mode;
        }
        return label;
    }

    std::string variable(const Block& block) const {
        auto found = variables_.find(field(block, "VARIABLE"));
        return found != variables_.end() ? found->second : std::string{};
    }

    // --- expressions -----------------------------------------------------------------

    std::string binary(const Block& block, const char* op) {
        return "(" + number(block, "NUM1") + " " + op + " " + number(block, "NUM2") + ")";
    }

    /// Add, subtract, multiply: in double, as in Scratch. An int is 16 bits on AVR boards, so
    /// "analog value * 100" would wrap to a negative number on an Uno.
    std::string arithmetic(const Block& block, const char* op) {
        return "((double)" + number(block, "NUM1") + " " + op + " " + number(block, "NUM2") + ")";
    }

    std::string logic(const Block& block, const char* op) {
        return "(" + condition(block, "OPERAND1") + " " + op + " " + condition(block, "OPERAND2") + ")";
    }

    using ValueHandler = std::string (Generator::*)(const Block&);

    /// The handler of each reporter and boolean block type.
    static const std::map<std::string_view, ValueHandler, std::less<>>& valueHandlers() {
        static const std::map<std::string_view, ValueHandler, std::less<>> kHandlers = {
            {"operators_add", &Generator::valueOperatorsAdd},
            {"operators_subtract", &Generator::valueOperatorsSubtract},
            {"operators_multiply", &Generator::valueOperatorsMultiply},
            {"operators_divide", &Generator::valueOperatorsDivide},
            {"operators_lt", &Generator::valueOperatorsLt},
            {"operators_gt", &Generator::valueOperatorsGt},
            {"operators_equals", &Generator::valueOperatorsEquals},
            {"operators_and", &Generator::valueOperatorsAnd},
            {"operators_or", &Generator::valueOperatorsOr},
            {"operators_not", &Generator::valueOperatorsNot},
            {"operators_random", &Generator::valueOperatorsRandom},
            {"operators_map", &Generator::valueOperatorsMap},
            {"pins_digital_read", &Generator::valuePinsDigitalRead},
            {"pins_analog_read", &Generator::valuePinsAnalogRead},
            {"sensors_button_pressed", &Generator::valueSensorsButtonPressed},
            {"sensors_potentiometer", &Generator::valuePercentSensor},
            {"sensors_light", &Generator::valuePercentSensor},
            {"sensors_joystick", &Generator::valueSensorsJoystick},
            {"sensors_joystick_direction", &Generator::valueSensorsJoystickDirection},
            {"sensors_joystick_pressed", &Generator::valueSensorsJoystickPressed},
            {"sensors_motion", &Generator::valueSensorsMotion},
            {"sensors_obstacle", &Generator::valueSensorsObstacle},
            {"sensors_distance", &Generator::valueSensorsDistance},
            {"sound_note", &Generator::valueSoundNote},
            {"phone_received", &Generator::valuePhoneReceived},
            {"phone_number", &Generator::valuePhoneNumber},
            {"sensors_temperature", &Generator::valueDht},
            {"sensors_humidity", &Generator::valueDht},
            {"variables_get", &Generator::valueVariablesGet},
            {"functions_parameter", &Generator::valueFunctionsParameter},
            {usercode::kValueBlock, &Generator::valueMyCodeCall},
            {usercode::kGetBlock, &Generator::valueMyCodeGet},
        };
        return kHandlers;
    }

    /// The C++ expression of a reporter or boolean block.
    std::string expression(const Block& block) {
        const auto& handlers = valueHandlers();
        if (const auto found = handlers.find(block.type); found != handlers.end()) {
            return (this->*found->second)(block);
        }
        const BlockDefinition* definition = catalog_.find(block.type);
        return definition != nullptr && definition->shape == BlockShape::Boolean ? "false" : "0";
    }

    std::string valueOperatorsAdd(const Block& block) {
        return arithmetic(block, "+");
    }

    std::string valueOperatorsSubtract(const Block& block) {
        return arithmetic(block, "-");
    }

    std::string valueOperatorsMultiply(const Block& block) {
        return arithmetic(block, "*");
    }

    std::string valueOperatorsDivide(const Block& block) { // 1 / 2 is 0.5, as in Scratch, not 0
        helpers_.insert("div"); // a division by zero gives 0, as in Live (not inf or NaN)
        return "emb_div(" + number(block, "NUM1") + ", " + number(block, "NUM2") + ")";
    }

    std::string valueOperatorsLt(const Block& block) {
        return binary(block, "<");
    }

    std::string valueOperatorsGt(const Block& block) {
        return binary(block, ">");
    }

    std::string valueOperatorsEquals(const Block& block) {
        return binary(block, "==");
    }

    std::string valueOperatorsAnd(const Block& block) {
        return logic(block, "&&");
    }

    std::string valueOperatorsOr(const Block& block) {
        return logic(block, "||");
    }

    std::string valueOperatorsNot(const Block& block) {
        return "(!" + condition(block, "OPERAND") + ")";
    }

    std::string valueOperatorsRandom(const Block& block) {
        helpers_.insert("random");
        return "emb_random(" + number(block, "FROM") + ", " + number(block, "TO") + ")";
    }

    std::string valueOperatorsMap(const Block& block) {
        helpers_.insert("map");
        return "emb_map(" + number(block, "VALUE") + ", " + number(block, "FROM_LOW") + ", " +
               number(block, "FROM_HIGH") + ", " + number(block, "TO_LOW") + ", " +
               number(block, "TO_HIGH") + ")";
    }

    std::string valuePinsDigitalRead(const Block& block) {
        return "(digitalRead(" + pin(block, "PIN", PinMode::Input) + ") == " +
               (field(block, "STATE") == "LOW" ? "LOW" : "HIGH") + ")";
    }

    std::string valuePinsAnalogRead(const Block& block) {
        return "analogRead(" + pin(block, "PIN", PinMode::Input) + ")";
    }

    std::string valueSensorsButtonPressed(const Block& block) {
        return "(digitalRead(" + pin(block, "PIN", PinMode::InputPullup) + ") == LOW)";
    }

    std::string valuePercentSensor(const Block& block) {
        return "(analogRead(" + pin(block, "PIN", PinMode::Input) + ") * 100.0 / 1023.0)";
    }

    std::string valueSensorsJoystick(const Block& block) {
        const std::string axis = field(block, "AXIS") == "Y" ? "Y_PIN" : "X_PIN";
        return "(analogRead(" + pin(block, axis, PinMode::Input) + ") * 100.0 / 1023.0)";
    }

    std::string valueSensorsJoystickDirection(const Block& block) {
        // Pushed far: below a quarter or above three quarters of the way.
        const std::string direction = field(block, "DIRECTION");
        const bool horizontal = direction == "LEFT" || direction == "RIGHT";
        const std::string read = "analogRead(" + pin(block, horizontal ? "X_PIN" : "Y_PIN", PinMode::Input) + ")";
        return "(" + read + (direction == "LEFT" || direction == "UP" ? " < 256)" : " > 767)");
    }

    std::string valueSensorsJoystickPressed(const Block& block) {
        return "(digitalRead(" + pin(block, "SW_PIN", PinMode::InputPullup) + ") == LOW)";
    }

    std::string valueSensorsMotion(const Block& block) {
        return "(digitalRead(" + pin(block, "PIN", PinMode::Input) + ") == HIGH)";
    }

    std::string valueSensorsObstacle(const Block& block) {
        // The sensor pulls its output LOW when something is in front of it.
        return "(digitalRead(" + pin(block, "PIN", PinMode::InputPullup) + ") == LOW)";
    }

    std::string valueSensorsDistance(const Block& block) {
        helpers_.insert("distance");
        const std::string trig = pin(block, "TRIG_PIN", PinMode::Output);
        return "emb_distance(" + trig + ", " + pin(block, "ECHO_PIN", PinMode::Input) + ")";
    }

    std::string valueSoundNote(const Block& block) {
        return numberLiteral(field(block, "NOTE"));
    }

    std::string valuePhoneReceived(const Block& block) {
        phone();
        return "emb_phone_received(" + phoneText(block, "MESSAGE") + ")";
    }

    std::string valuePhoneNumber(const Block& /*block*/) {
        phone();
        return "emb_phone_number()";
    }

    std::string valueDht(const Block& block) {
        const std::string& type = block.type;
        const std::string label = pinLabel(block, "PIN");
        const std::string sensor = "emb_dht_" + label;
        const std::string model = field(block, "MODEL") == "DHT22" ? "DHT22" : "DHT11";
        if (dhtSensors_.insert(label).second) { // the first block gives the model of a pin
            use("DHT.h", "DHT " + sensor + "(" + label + ", " + model + ");", sensor + ".begin();", label);
            globals_.push_back("double " + sensor + "_last[2]; // last good temperature and humidity");
        }
        helpers_.insert("dht");
        return "emb_dht_read(" + sensor + ", " + sensor + "_last, " +
               (type == "sensors_humidity" ? "true" : "false") + ")";
    }

    std::string valueVariablesGet(const Block& block) {
        const std::string name = variable(block);
        return name.empty() ? "0" : name;
    }

    std::string valueFunctionsParameter(const Block& block) {
        // The number given by "call"; outside its function (reported by the validator): 0.
        if (!scopes_.empty()) {
            if (const auto found = scopes_.back().find(field(block, "NAME")); found != scopes_.back().end()) {
                return found->second;
            }
        }
        return "0";
    }

    std::string valueMyCodeCall(const Block& block) {
        const std::string call = userCall(block, true);
        return call.empty() ? "0" : call;
    }

    std::string valueMyCodeGet(const Block& block) {
        const auto* found = userDeclaration(block, usercode::Declaration::Kind::Variable);
        return found != nullptr ? found->name : "0";
    }

    // --- "My code" (C++ only: Python and JavaScript run in Live mode) ---------------

    const usercode::Declaration* userDeclaration(const Block& block, usercode::Declaration::Kind kind) const {
        if (!project_.userCode || project_.userCode->language != project::ProgramLanguage::Cpp) {
            return nullptr;
        }
        return usercode::find(userDeclarations_, field(block, std::string(usercode::kNameField)), kind);
    }

    /// "blink(3, 200)", or "" when the function is not in the code (reported by the validator).
    std::string userCall(const Block& block, bool value) {
        const auto* found = userDeclaration(block, usercode::Declaration::Kind::Function);
        if (found == nullptr || (value && !found->returnsValue)) {
            return {};
        }
        std::string call = found->name + "(";
        for (std::size_t i = 0; i < found->parameters.size(); ++i) {
            call += (i > 0 ? ", " : "") + number(block, "ARG" + std::to_string(i + 1));
        }
        return call + ")";
    }

    std::string functionName(const std::string& id) const {
        for (const project::Function& function : project_.functions) {
            if (function.id == id) {
                return function.name;
            }
        }
        return id;
    }

    // --- libraries -------------------------------------------------------------------

    /// Declares a library object once: its header, global declaration, set-up line and pin.
    void use(const std::string& header, const std::string& global, const std::string& init,
             const std::string& pin = {}) {
        includes_.insert(header);
        if (std::find(globals_.begin(), globals_.end(), global) == globals_.end()) {
            globals_.push_back(global);
            if (!init.empty()) {
                inits_.push_back(init);
            }
        }
        if (!pin.empty()) {
            ownedPins_.insert(pin);
        }
    }

    /// The Bluetooth serial link to the phone, set up in setup(): the ESP32's own Bluetooth, or an
    /// HC-05 / HC-06 module on an Arduino board (the pins of its "Bluetooth module" block).
    void phone() {
        helpers_.insert("phone");
        helpers_.insert("text");
        if (board_ != nullptr && board_->bluetoothModule) {
            std::string rx = "10";
            std::string tx = "11";
            if (const Block* module = moduleBlock()) {
                rx = pinLabel(*module, "RX_PIN");
                tx = pinLabel(*module, "TX_PIN");
            }
            const Pin* rxPin = board_->findPin(rx);
            const Pin* txPin = board_->findPin(tx);
            const int port = rxPin != nullptr && txPin != nullptr ? moduleSerialPort(*board_, rxPin->number, txPin->number) : 0;
            if (port > 0) { // a serial port of the Mega
                use("Arduino.h", "HardwareSerial& emb_phone = Serial" + std::to_string(port) + ";", "emb_phone.begin(9600);");
            } else {
                use("SoftwareSerial.h", "SoftwareSerial emb_phone(" + rx + ", " + tx + ");", "emb_phone.begin(9600);");
            }
            ownedPins_.insert(rx);
            ownedPins_.insert(tx);
            return;
        }
        use("BluetoothSerial.h", "BluetoothSerial emb_phone;", "emb_phone_begin();");
        includes_.insert("esp_mac.h"); // esp_read_mac, for the name of the board
        helpers_.insert("phone_esp32");
    }

    /// The first "Bluetooth module" block of the scripts that run (the validator checks the others agree).
    const Block* moduleBlock() const {
        const Block* found = nullptr;
        for (const project::Script& script : project_.scripts) {
            const BlockDefinition* first = script.blocks.empty() ? nullptr : catalog_.find(script.blocks.front().type);
            if (first == nullptr || first->shape != BlockShape::Hat) {
                continue;
            }
            project::forEachBlock(script.blocks, [&found](const Block& block) {
                if (found == nullptr && block.type == "phone_module") {
                    found = &block;
                }
            });
        }
        return found;
    }

    /// A text slot as a String expression, accents kept (the phone shows them).
    std::string phoneText(const Block& block, const std::string& name) {
        const auto input = block.inputs.find(name);
        if (input != block.inputs.end() && input->second.block) {
            return "emb_text(" + expression(*input->second.block) + ")";
        }
        const std::string text = input != block.inputs.end() ? input->second.value : defaultValue(block, name);
        return "String(" + stringLiteral(text) + ")";
    }

    /// A text slot as a String expression: typed text (accents removed, for screens) or the
    /// value of a reporter written like the serial monitor does.
    std::string displayText(const Block& block, const std::string& name) {
        const auto input = block.inputs.find(name);
        if (input != block.inputs.end() && input->second.block) {
            helpers_.insert("text");
            return "emb_text(" + expression(*input->second.block) + ")";
        }
        const std::string text = input != block.inputs.end() ? input->second.value : defaultValue(block, name);
        return "F(" + stringLiteral(asciiText(text)) + ")";
    }

    /// Value typed in a number slot (no reporter), for sizes fixed when the program starts.
    std::optional<double> literal(const Block& block, const std::string& name) const {
        const auto input = block.inputs.find(name);
        if (input != block.inputs.end() && input->second.block) {
            return std::nullopt;
        }
        std::istringstream stream(
            numberLiteral(input != block.inputs.end() ? input->second.value : defaultValue(block, name)));
        stream.imbue(std::locale::classic());
        double value = 0;
        stream >> value;
        return value;
    }

    std::string strip(const Block& block) {
        const std::string label = pinLabel(block, "PIN");
        const std::string name = "emb_strip_" + label;
        const auto count = literal(block, "COUNT");
        const int pixels = count ? std::clamp(static_cast<int>(*count), 1, 100) : 8;
        auto& known = stripLengths_[label];
        known = std::max(known, pixels);
        includes_.insert("Adafruit_NeoPixel.h");
        ownedPins_.insert(label);
        return name;
    }

    std::string matrix(const Block& block) {
        const std::string din = pin(block, "DIN_PIN", PinMode::Output);
        const std::string clk = pin(block, "CLK_PIN", PinMode::Output);
        const std::string cs = pin(block, "CS_PIN", PinMode::Output);
        const std::string rows = "emb_matrix_" + din + "_" + clk + "_" + cs;
        helpers_.insert("matrix");
        if (std::find(matrices_.begin(), matrices_.end(), rows) == matrices_.end()) {
            matrices_.push_back(rows);
            matrixInits_.push_back("emb_matrix_init(" + din + ", " + clk + ", " + cs + ");");
        }
        return din + ", " + clk + ", " + cs + ", " + rows;
    }

    /// Pins used by other blocks than the buzzer ones: a buzzer pin is only released when
    /// nothing else drives it.
    void findSharedPins(const Block& block) {
        if (block.type.rfind("sound_", 0) != 0) {
            if (const BlockDefinition* definition = catalog_.find(block.type)) {
                for (const BlockArg& arg : definition->args) {
                    if (arg.kind == ArgKind::Pin) {
                        sharedPins_.insert(pinLabel(block, arg.name));
                    }
                }
            }
        }
        for (const auto& [name, input] : block.inputs) {
            if (input.block) {
                findSharedPins(*input.block);
            }
        }
        for (const auto& [name, stack] : block.statements) {
            for (const Block& inner : stack) {
                findSharedPins(inner);
            }
        }
    }

    /// Pin of a buzzer block. A pin only used by buzzers is left alone until a sound starts
    /// (tone() sets it) and released when it stops (see emb_quiet).
    std::string buzzerPin(const Block& block) {
        const std::string label = pinLabel(block, "PIN");
        return sharedPins_.count(label) != 0 ? pin(block, "PIN", PinMode::Output) : label;
    }

    std::string silence(const std::string& target) {
        if (sharedPins_.count(target) != 0) {
            return "noTone(" + target + ");";
        }
        helpers_.insert("quiet");
        return "emb_quiet(" + target + ");";
    }

    [[nodiscard]] bool esp32() const { return board_ != nullptr && board_->architecture == "esp32"; }

    /// The on-board LED: LED_BUILTIN on Arduino boards, its GPIO number on the others (not every
    /// ESP32 board defines LED_BUILTIN).
    [[nodiscard]] std::string builtinLed() const {
        return board_ != nullptr && board_->architecture != "avr" && board_->builtinLed >= 0
                   ? std::to_string(board_->builtinLed)
                   : std::string("LED_BUILTIN");
    }

    /// LCD screen with 16 pins (no I2C module), driven in 4-bit mode: one object per wiring.
    std::string parallelLcd(const Block& block) {
        std::string pins;
        std::string name = "emb_lcd16";
        for (const char* arg : {"RS_PIN", "E_PIN", "D4_PIN", "D5_PIN", "D6_PIN", "D7_PIN"}) {
            const std::string label = pinLabel(block, arg);
            pins += (pins.empty() ? "" : ", ") + label;
            name += "_" + label;
            ownedPins_.insert(label); // the library sets the pins it drives
        }
        use("LiquidCrystal.h", "LiquidCrystal " + name + "(" + pins + ");", name + ".begin(16, 2);");
        return name;
    }

    // --- statements ------------------------------------------------------------------

    void wait(Body& body, const std::string& seconds, int depth) {
        if (tasks_) {
            body.add(depth, "EMB_WAIT(task, " + seconds + ");");
        } else {
            helpers_.insert("wait");
            body.add(depth, "emb_wait(" + seconds + ");");
        }
    }

    void statements(Body& body, const Block& parent, const std::string& name, int depth) {
        auto found = parent.statements.find(name);
        if (found == parent.statements.end()) {
            return;
        }
        for (const Block& block : found->second) {
            statement(body, block, depth);
        }
    }

    static const char* modeName(PinMode mode) {
        switch (mode) {
        case PinMode::Output: return "OUTPUT";
        case PinMode::InputPullup: return "INPUT_PULLUP";
        case PinMode::Input: break;
        }
        return "INPUT";
    }

    static std::string parenthesized(const std::string& condition) {
        if (condition.size() >= 2 && condition.front() == '(' && condition.back() == ')') {
            return condition;
        }
        return "(" + condition + ")";
    }

    using StatementHandler = void (Generator::*)(Body&, const Block&, int);

    /// The handler of each statement block type.
    static const std::map<std::string_view, StatementHandler, std::less<>>& statementHandlers() {
        static const std::map<std::string_view, StatementHandler, std::less<>> kHandlers = {
            {"pins_builtin_led", &Generator::writePinsBuiltinLed},
            {"pins_digital_write", &Generator::writePinsDigitalWrite},
            {"pins_set_mode", &Generator::writePinsSetMode},
            {"serial_print", &Generator::writeSerialPrint},
            {"phone_send", &Generator::writePhoneSend},
            {"phone_module", &Generator::writePhoneModule},
            {"phone_wifi_password", &Generator::writePhoneWifiPassword},
            {"pins_analog_write", &Generator::writePinsAnalogWrite},
            {"control_wait", &Generator::writeControlWait},
            {"lights_rgb_color", &Generator::writeRgbLed},
            {"lights_rgb_mix", &Generator::writeRgbLed},
            {"sound_play_tone", &Generator::writeTone},
            {"sound_start_tone", &Generator::writeTone},
            {"sound_stop", &Generator::writeSoundStop},
            {"display_lcd_print", &Generator::writeLcd},
            {"display_lcd_clear", &Generator::writeLcd},
            {"display_lcd16_print", &Generator::writeLcd16},
            {"display_lcd16_clear", &Generator::writeLcd16},
            {"display_oled_print", &Generator::writeOled},
            {"display_oled_clear", &Generator::writeOled},
            {"lights_neopixel_fill", &Generator::writeNeopixel},
            {"lights_neopixel_set", &Generator::writeNeopixel},
            {"lights_matrix_show", &Generator::writeLightsMatrixShow},
            {"lights_matrix_dot", &Generator::writeLightsMatrixDot},
            {"motors_servo_write", &Generator::writeMotorsServoWrite},
            {"motors_dc_run", &Generator::writeDcMotor},
            {"motors_dc_stop", &Generator::writeDcMotor},
            {"display_digits_show", &Generator::writeDigits},
            {"display_digits_clear", &Generator::writeDigits},
            {"motors_stepper_turn", &Generator::writeMotorsStepperTurn},
            {"control_wait_until", &Generator::writeControlWaitUntil},
            {"control_repeat", &Generator::writeControlRepeat},
            {"control_forever", &Generator::writeControlForever},
            {"control_if", &Generator::writeControlIf},
            {"control_if_else", &Generator::writeControlIf},
            {"functions_call", &Generator::writeFunctionsCall},
            {usercode::kCallBlock, &Generator::writeMyCodeCall},
            {usercode::kSetBlock, &Generator::writeMyCodeSet},
            {"variables_set", &Generator::writeVariable},
            {"variables_change", &Generator::writeVariable},
        };
        return kHandlers;
    }

    void statement(Body& body, const Block& block, int depth) {
        body.mark(block.id);
        const auto& handlers = statementHandlers();
        if (const auto found = handlers.find(block.type); found != handlers.end()) {
            (this->*found->second)(body, block, depth);
        }
        // Unknown blocks generate nothing: the validator reports them.
    }

    void writePinsBuiltinLed(Body& body, const Block& block, int depth) {
        const std::string led = builtinLed();
        pinModes_[led] = PinMode::Output;
        // On some boards (ESP8266) the LED lights when its pin is LOW.
        const bool lit = field(block, "STATE") != "OFF";
        const bool high = board_ != nullptr && board_->builtinLedActiveLow ? !lit : lit;
        body.add(depth, "digitalWrite(" + led + ", " + (high ? "HIGH" : "LOW") + ");");
    }

    void writePinsDigitalWrite(Body& body, const Block& block, int depth) {
        const std::string target = pin(block, "PIN", PinMode::Output);
        body.add(depth, "digitalWrite(" + target + ", " +
                            (field(block, "STATE") == "LOW" ? "LOW" : "HIGH") + ");");
    }

    void writePinsSetMode(Body& body, const Block& block, int depth) {
        const PinMode mode = field(block, "MODE") == "INPUT" ? PinMode::Input : PinMode::InputPullup;
        const std::string target = pin(block, "PIN", mode);
        if (PinMode& declared = pinModes_[target]; declared != PinMode::Output) {
            declared = mode; // also in setup(), so that the pin is ready before it is read
        }
        body.add(depth, "pinMode(" + target + ", " + modeName(mode) + ");");
    }

    void writeSerialPrint(Body& body, const Block& block, int depth) {
        helpers_.insert("serial");
        const auto input = block.inputs.find("VALUE");
        if (input != block.inputs.end() && input->second.block) {
            helpers_.insert("print");
            body.add(depth, "emb_print(" + expression(*input->second.block) + ");");
        } else {
            const std::string text = input != block.inputs.end() ? input->second.value : defaultValue(block, "VALUE");
            body.add(depth, text.empty() ? std::string("Serial.println();")
                                         : "Serial.println(F(" + stringLiteral(text) + "));");
        }
    }

    void writePhoneSend(Body& body, const Block& block, int depth) {
        phone();
        body.add(depth, "emb_phone.println(" + phoneText(block, "VALUE") + ");");
    }

    void writePhoneModule(Body& body, const Block& block, int depth) {
        phone(); // the link starts in setup()
        body.add(depth, "// Bluetooth module: TXD to pin " + pinLabel(block, "RX_PIN") + ", RXD to pin " +
                            pinLabel(block, "TX_PIN"));
    }

    void writePhoneWifiPassword(Body& body, const Block& /*block*/, int depth) {
        // Used by the Live mode only (the board's own network of the Emboîte live firmware): an
        // uploaded program makes no network, and its password stays out of the sketch.
        body.add(depth, "// Board's Wi-Fi password: used by the Live mode only");
    }

    void writePinsAnalogWrite(Body& body, const Block& block, int depth) {
        const std::string target = pin(block, "PIN", PinMode::Output);
        body.add(depth, "analogWrite(" + target + ", constrain((int)(" + number(block, "VALUE") +
                            "), 0, 255));");
    }

    void writeControlWait(Body& body, const Block& block, int depth) {
        wait(body, number(block, "SECONDS"), depth);
    }

    void writeRgbLed(Body& body, const Block& block, int depth) {
        const std::string& type = block.type;
        std::array<std::string, 3> levels;
        if (type == "lights_rgb_mix") {
            levels = {"constrain((int)(" + number(block, "RED") + "), 0, 255)",
                      "constrain((int)(" + number(block, "GREEN") + "), 0, 255)",
                      "constrain((int)(" + number(block, "BLUE") + "), 0, 255)"};
        } else {
            const auto rgb = colourLevels(field(block, "COLOR"));
            levels = {std::to_string(rgb[0]), std::to_string(rgb[1]), std::to_string(rgb[2])};
        }
        const char* const pins[] = {"RED_PIN", "GREEN_PIN", "BLUE_PIN"};
        for (std::size_t i = 0; i < levels.size(); ++i) {
            body.add(depth, "analogWrite(" + pin(block, pins[i], PinMode::Output) + ", " + levels[i] + ");");
        }
    }

    void writeTone(Body& body, const Block& block, int depth) {
        const std::string& type = block.type;
        helpers_.insert("tone");
        const std::string target = buzzerPin(block);
        body.add(depth, "emb_tone(" + target + ", " + number(block, "FREQUENCY") + ");");
        if (type == "sound_play_tone") {
            wait(body, number(block, "SECONDS"), depth);
            body.add(depth, silence(target));
        }
    }

    void writeSoundStop(Body& body, const Block& block, int depth) {
        body.add(depth, silence(buzzerPin(block)));
    }

    void writeLcd(Body& body, const Block& block, int depth) {
        const std::string& type = block.type;
        helpers_.insert("lcd");
        use("LiquidCrystal_I2C.h", "LiquidCrystal_I2C* emb_lcd = nullptr;", "emb_lcd_begin();");
        includes_.insert("Wire.h");
        if (type == "display_lcd_clear") {
            body.add(depth, "emb_lcd->clear();");
        } else {
            body.add(depth, "emb_lcd_line(" + std::string(field(block, "LINE") == "2" ? "2" : "1") + ", " +
                                displayText(block, "TEXT") + ");");
        }
    }

    void writeLcd16(Body& body, const Block& block, int depth) {
        const std::string& type = block.type;
        const std::string screen = parallelLcd(block);
        if (type == "display_lcd16_clear") {
            body.add(depth, screen + ".clear();");
        } else {
            helpers_.insert("lcd16");
            body.add(depth, "emb_lcd16_line(" + screen + ", " + (field(block, "LINE") == "2" ? "2" : "1") + ", " +
                                displayText(block, "TEXT") + ");");
        }
    }

    void writeOled(Body& body, const Block& block, int depth) {
        const std::string& type = block.type;
        helpers_.insert("oled");
        use("U8x8lib.h", "U8X8_SSD1306_128X64_NONAME_HW_I2C emb_oled(U8X8_PIN_NONE);",
            "emb_oled.begin();\n  emb_oled.setFont(u8x8_font_chroma48medium8_r);");
        if (type == "display_oled_clear") {
            body.add(depth, "emb_oled.clear();");
        } else {
            body.add(depth, "emb_oled_line(" + std::to_string(oledLineNumber(field(block, "LINE"))) + ", " +
                                displayText(block, "TEXT") + ");");
        }
    }

    void writeNeopixel(Body& body, const Block& block, int depth) {
        const std::string& type = block.type;
        const std::string name = strip(block);
        const auto rgb = colourLevels(field(block, "COLOR"));
        const std::string colour = name + ".Color(" + std::to_string(rgb[0]) + ", " + std::to_string(rgb[1]) +
                                   ", " + std::to_string(rgb[2]) + ")";
        if (type == "lights_neopixel_fill") {
            body.add(depth, name + ".fill(" + colour + ");");
        } else {
            helpers_.insert("pixel");
            body.add(depth, "emb_pixel(" + name + ", " + number(block, "INDEX") + ", " + colour + ");");
        }
        body.add(depth, name + ".show();");
    }

    void writeLightsMatrixShow(Body& body, const Block& block, int depth) {
        const std::string target = matrix(block);
        const auto image = matrixImage(field(block, "IMAGE"));
        std::string bytes;
        for (const int row : image) {
            char hex[8];
            std::snprintf(hex, sizeof(hex), "0x%02X", row);
            bytes += (bytes.empty() ? "" : ", ") + std::string(hex);
        }
        body.add(depth, "{");
        body.add(depth + 1, "static const byte image[8] = {" + bytes + "};");
        body.add(depth + 1, "emb_matrix_image(" + target + ", image);");
        body.add(depth, "}");
    }

    void writeLightsMatrixDot(Body& body, const Block& block, int depth) {
        const std::string target = matrix(block);
        body.add(depth, "emb_matrix_dot(" + target + ", " + number(block, "X") + ", " + number(block, "Y") + ", " +
                            (field(block, "STATE") == "OFF" ? "false" : "true") + ");");
    }

    void writeMotorsServoWrite(Body& body, const Block& block, int depth) {
        const std::string label = pinLabel(block, "PIN");
        const std::string servo = "emb_servo_" + label;
        use(esp32() ? "ESP32Servo.h" : "Servo.h", "Servo " + servo + ";", servo + ".attach(" + label + ");", label);
        body.add(depth, servo + ".write(constrain((int)(" + number(block, "ANGLE") + "), 0, 180));");
    }

    void writeDcMotor(Body& body, const Block& block, int depth) {
        const std::string& type = block.type;
        helpers_.insert("motor");
        const std::string en = pin(block, "EN_PIN", PinMode::Output);
        const std::string in1 = pin(block, "IN1_PIN", PinMode::Output);
        const std::string in2 = pin(block, "IN2_PIN", PinMode::Output);
        const bool run = type == "motors_dc_run";
        const char* direction = !run ? "0" : (field(block, "DIRECTION") == "BACKWARD" ? "-1" : "1");
        body.add(depth, "emb_motor(" + en + ", " + in1 + ", " + in2 + ", " + direction + ", " +
                            (run ? number(block, "SPEED") : std::string("0")) + ");");
    }

    void writeDigits(Body& body, const Block& block, int depth) {
        const std::string& type = block.type;
        helpers_.insert("digits");
        const std::string clk = pinLabel(block, "CLK_PIN");
        const std::string dio = pinLabel(block, "DIO_PIN");
        ownedPins_.insert(clk); // set by emb_tm_show at each use
        ownedPins_.insert(dio);
        body.add(depth, type == "display_digits_clear"
                            ? "emb_tm_show(" + clk + ", " + dio + ", false, 0);"
                            : "emb_tm_show(" + clk + ", " + dio + ", true, lround(" + number(block, "VALUE") + "));");
    }

    void writeMotorsStepperTurn(Body& body, const Block& block, int depth) {
        helpers_.insert("stepper");
        std::string pins;
        for (const char* coil : {"IN1_PIN", "IN2_PIN", "IN3_PIN", "IN4_PIN"}) {
            pins += pin(block, coil, PinMode::Output) + ", ";
        }
        body.add(depth, "emb_stepper(" + pins + number(block, "DEGREES") + ", " + number(block, "RPM") + ");");
    }

    void writeControlWaitUntil(Body& body, const Block& block, int depth) {
        if (tasks_) {
            body.add(depth, "EMB_WAIT_UNTIL(task, " + condition(block, "CONDITION") + ");");
        } else {
            body.add(depth, "while (!" + parenthesized(condition(block, "CONDITION")) + ") {");
            body.add(depth + 1, "delay(1);");
            body.add(depth, "}");
        }
    }

    void writeControlRepeat(Body& body, const Block& block, int depth) {
        // In a task the counter must outlive the function, which returns at each wait.
        const std::string counter = (tasks_ ? "emb_i" : "i") + std::to_string(++counters_);
        body.add(depth, std::string("for (") + (tasks_ ? "" : "long ") + counter + " = 0; " + counter +
                            " < (long)(" + number(block, "TIMES") + "); ++" + counter + ") {");
        statements(body, block, "SUBSTACK", depth + 1);
        if (tasks_) {
            body.add(depth + 1, "EMB_YIELD(task);");
        }
        body.add(depth, "}");
    }

    void writeControlForever(Body& body, const Block& block, int depth) {
        body.add(depth, "for (;;) {");
        statements(body, block, "SUBSTACK", depth + 1);
        body.add(depth + 1, tasks_ ? "EMB_YIELD(task);" : "yield();");
        body.add(depth, "}");
    }

    void writeControlIf(Body& body, const Block& block, int depth) {
        const std::string& type = block.type;
        body.add(depth, "if " + parenthesized(condition(block, "CONDITION")) + " {");
        statements(body, block, "SUBSTACK", depth + 1);
        if (type == "control_if_else") {
            body.add(depth, "} else {");
            statements(body, block, "SUBSTACK2", depth + 1);
        }
        body.add(depth, "}");
    }

    void writeFunctionsCall(Body& body, const Block& block, int depth) {
        const std::string id = field(block, "FUNCTION");
        const auto name = functions_.find(id);
        const auto definition = definitions_.find(id);
        if (name == functions_.end() || definition == definitions_.end()) {
            return; // reported by the validator
        }
        // The numbers given to its inputs, worked out where the call is.
        const auto& parameters = parameters_[id];
        std::vector<std::string> arguments;
        arguments.reserve(parameters.size());
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            arguments.push_back(number(block, "ARG" + std::to_string(i + 1)));
        }
        if (!tasks_) {
            std::string call = name->second + "(";
            for (std::size_t i = 0; i < arguments.size(); ++i) {
                call += (i == 0 ? "" : ", ") + arguments[i];
            }
            body.add(depth, call + ");");
        } else if (inlining_.insert(id).second) {
            // Side by side, a wait inside the function must let the other scripts run:
            // its blocks are written here, inside the script. A local variable would not
            // survive a wait (the task returns), so each input of each call is a global.
            body.add(depth, "{ // " + oneLine(functionName(id)));
            Scope scope;
            for (std::size_t i = 0; i < parameters.size(); ++i) {
                const std::string global = "emb_" + parameters[i].second + "_" + std::to_string(++argumentGlobals_);
                argumentDeclarations_.push_back("double " + global + " = 0; // input \"" +
                                                oneLine(parameters[i].first) + "\" of " + oneLine(functionName(id)));
                body.add(depth + 1, global + " = " + arguments[i] + ";");
                scope.emplace(parameters[i].first, global);
            }
            scopes_.push_back(std::move(scope));
            const project::Stack& stack = definition->second->blocks;
            for (std::size_t i = 1; i < stack.size(); ++i) {
                statement(body, stack[i], depth + 1);
            }
            scopes_.pop_back();
            body.add(depth, "}");
            inlining_.erase(id);
        }
    }

    void writeMyCodeCall(Body& body, const Block& block, int depth) {
        if (const std::string call = userCall(block, false); !call.empty()) {
            body.add(depth, call + ";");
        }
    }

    void writeMyCodeSet(Body& body, const Block& block, int depth) {
        const auto* found = userDeclaration(block, usercode::Declaration::Kind::Variable);
        if (found != nullptr && !found->readOnly) {
            if (found->text) { // a String: the number written as text, like the serial monitor does
                helpers_.insert("text");
                body.add(depth, found->name + " = emb_text(" + number(block, "VALUE") + ");");
            } else {
                body.add(depth, found->name + " = " + number(block, "VALUE") + ";");
            }
        }
    }

    void writeVariable(Body& body, const Block& block, int depth) {
        const std::string& type = block.type;
        const std::string name = variable(block);
        if (!name.empty()) {
            body.add(depth, name + (type == "variables_set" ? " = " : " += ") +
                                number(block, "VALUE") + ";");
        }
    }

    // --- assembly --------------------------------------------------------------------

    /// Appends resources/sketch-helpers/<name>.inc, the Arduino code of one helper, then a blank line.
    static void appendHelper(std::vector<std::string>& out, const std::string& name) {
        const auto text = resources::find("resources/sketch-helpers/" + name + ".inc");
        if (!text) { // only when a file is missing from the build: the compiler says which one
            out.push_back("#error \"Emboîte: helper " + name + " missing\"");
            out.emplace_back("");
            return;
        }
        std::size_t start = 0;
        while (start < text->size()) {
            const std::size_t end = text->find('\n', start);
            const std::size_t stop = end == std::string_view::npos ? text->size() : end;
            out.emplace_back(text->substr(start, stop - start));
            start = stop + 1;
        }
        out.emplace_back("");
    }

    Sketch assemble() const {
        std::vector<std::string> out;
        out.push_back("// Emboîte: " + oneLine(project_.name));
        if (board_ != nullptr) {
            out.push_back("// " + board_->name);
        }
        out.emplace_back("");
        for (const std::string& header : includes_) {
            out.push_back("#include <" + header + ">");
        }
        if (!includes_.empty()) {
            out.emplace_back("");
        }
        // The user's C++ file, beside the sketch: its functions and variables are known below.
        if (project_.userCode && project_.userCode->language == project::ProgramLanguage::Cpp) {
            const std::string& code = project_.userCode->code;
            if (code.find("boardWifiPassword") != std::string::npos &&
                code.find("void boardWifiPassword") == std::string::npos) {
                // Read by the Live mode only (the board's own network, audit #175): nothing to do here.
                out.emplace_back("inline void boardWifiPassword(const char*) {}");
            }
            out.push_back("#include \"" + std::string(kUserCodeFile) + "\" // My code");
            out.emplace_back("");
        }
        std::vector<std::string> globals = globals_;
        for (const auto& [label, pixels] : stripLengths_) {
            globals.push_back(std::string("Adafruit_NeoPixel emb_strip_").append(label).append("(") + std::to_string(pixels) + ", " + label +
                              ", NEO_GRB + NEO_KHZ800);");
        }
        for (const std::string& rows : matrices_) {
            globals.push_back("byte " + rows + "[8]; // rows shown on the LED matrix");
        }
        if (!globals.empty()) {
            out.insert(out.end(), globals.begin(), globals.end());
            out.emplace_back("");
        }

        for (const project::Variable& variable : project_.variables) {
            out.push_back("double " + variables_.at(variable.id) + " = " +
                          numberLiteral(formatNumber(variable.initialValue)) + "; // " +
                          oneLine(variable.name));
        }
        if (!project_.variables.empty()) {
            out.emplace_back("");
        }
        if (!argumentDeclarations_.empty()) {
            out.insert(out.end(), argumentDeclarations_.begin(), argumentDeclarations_.end());
            out.emplace_back("");
        }

        for (const char* name : kHelperOrder) {
            if (helpers_.count(name) != 0) {
                appendHelper(out, name);
            }
        }

        Sketch sketch;
        if (!functionBodies_.empty()) {
            out.emplace_back("// Functions (\"define\" blocks), run by the \"call\" blocks.");
            for (const auto& [signature, body] : functionBodies_) {
                out.push_back(signature + ";");
            }
            out.emplace_back("");
            for (const auto& [signature, body] : functionBodies_) {
                out.push_back(signature + " {");
                append(out, sketch, body);
                out.emplace_back("}");
                out.emplace_back("");
            }
        }
        if (tasks_) {
            appendHelper(out, "tasks");
            if (counters_ > 0) {
                std::string declaration = "long";
                for (int i = 1; i <= counters_; ++i) {
                    declaration += (i == 1 ? " emb_i" : ", emb_i") + std::to_string(i);
                }
                out.push_back(declaration + ";");
                out.emplace_back("");
            }
            for (std::size_t i = 0; i < tasks_bodies_.size(); ++i) {
                const std::string number = std::to_string(i + 1);
                out.push_back("EmbTask emb_task" + number + ";");
                out.push_back("void emb_script" + number + "() {");
                out.push_back(std::string(kIndent) + "EmbTask* const task = &emb_task" + number + ";");
                out.push_back(std::string(kIndent) + "EMB_START(task);");
                append(out, sketch, tasks_bodies_[i]);
                out.push_back(std::string(kIndent) + "EMB_END(task);");
                out.emplace_back("}");
                out.emplace_back("");
            }
        }
        out.emplace_back("void setup() {");
        if (helpers_.count("serial") != 0) {
            out.push_back(std::string(kIndent) + "Serial.begin(" + std::to_string(kSerialBaud) + ");");
        }
        for (const auto& [label, mode] : pinModes_) {
            if (ownedPins_.count(label) == 0) { // a library sets the pins it drives
                out.push_back(std::string(kIndent) + "pinMode(" + label + ", " + modeName(mode) + ");");
            }
        }
        std::vector<std::string> inits = inits_;
        for (const auto& [label, pixels] : stripLengths_) {
            const std::string name = "emb_strip_" + label;
            inits.push_back(name + ".begin();");
            inits.push_back(name + ".setBrightness(64); // full brightness dazzles and draws too much current");
            inits.push_back(name + ".show();");
        }
        inits.insert(inits.end(), matrixInits_.begin(), matrixInits_.end());
        for (const std::string& line : inits) {
            out.push_back(std::string(kIndent) + line);
        }
        if (esp32()) {
            out.push_back(std::string(kIndent) + "analogReadResolution(10); // 0-1023, as on the Arduino boards");
        }
        if (helpers_.count("random") != 0) {
            out.push_back(std::string(kIndent) + "randomSeed(micros());");
        }
        append(out, sketch, setup_);
        out.emplace_back("}");
        out.emplace_back("");
        out.emplace_back("void loop() {");
        append(out, sketch, loop_);
        for (std::size_t i = 0; i < tasks_bodies_.size(); ++i) {
            out.push_back(std::string(kIndent) + "emb_script" + std::to_string(i + 1) + "();");
        }
        out.emplace_back("}");

        for (const std::string& line : out) {
            sketch.source += line;
            sketch.source += '\n';
        }
        return sketch;
    }

    static void append(std::vector<std::string>& out, Sketch& sketch, const Body& body) {
        const int firstLine = static_cast<int>(out.size()) + 1;
        for (const auto& [id, index] : body.blockLines) {
            sketch.blockLines.emplace(id, firstLine + index);
        }
        sketch.wrapperBlocks.insert(body.wrappers.begin(), body.wrappers.end());
        out.insert(out.end(), body.lines.begin(), body.lines.end());
    }

    const Project& project_;
    std::vector<usercode::Declaration> userDeclarations_ = usercode::declarations(project_);
    const BlockCatalog& catalog_;
    const Board* board_;
    Body setup_;
    Body loop_;
    bool tasks_ = false;
    std::vector<Body> tasks_bodies_; ///< One per script when several scripts run side by side.
    std::map<std::string, PinMode> pinModes_;
    std::map<std::string, std::string> variables_; ///< Variable id -> C++ name.
    std::map<std::string, std::string> functions_; ///< Function id -> C++ name.
    std::map<std::string, const project::Script*> definitions_; ///< Function id -> its "define" script.
    std::vector<std::pair<std::string, Body>> functionBodies_;  ///< Signature and body (single-script programs).
    /// Function id -> its inputs: name in the blocks, C++ name of the parameter.
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> parameters_;
    using Scope = std::map<std::string, std::string>; ///< Input name -> C++ expression giving its number.
    std::vector<Scope> scopes_;                       ///< Inputs of the function being written (innermost last).
    int argumentGlobals_ = 0;
    std::vector<std::string> argumentDeclarations_; ///< Globals holding the inputs of calls written inside tasks.
    std::set<std::string> generatedFunctions_;
    std::set<std::string> inlining_; ///< Functions being written inside a script (no endless recursion).
    std::set<std::string> helpers_;
    std::set<std::string> includes_;    ///< Library headers.
    std::vector<std::string> globals_;  ///< Library objects, in order of first use.
    std::vector<std::string> inits_;    ///< Their set-up, in setup().
    std::set<std::string> ownedPins_;   ///< Pins set up by a library (no pinMode()).
    std::set<std::string> sharedPins_;  ///< Pins of other blocks than the buzzer ones.
    std::set<std::string> dhtSensors_;  ///< Pins of DHT sensors.
    std::map<std::string, int> stripLengths_; ///< NeoPixel pin -> number of LEDs.
    std::vector<std::string> matrices_;       ///< Row arrays of the LED matrices.
    std::vector<std::string> matrixInits_;
    int counters_ = 0;
};

} // namespace

std::array<int, 8> matrixImage(std::string_view name) {
    static const std::map<std::string_view, std::array<int, 8>> kImages = {
        {"HEART", {0x00, 0x66, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C, 0x18}},
        {"SMILE", {0x3C, 0x42, 0xA5, 0x81, 0xA5, 0x99, 0x42, 0x3C}},
        {"SAD", {0x3C, 0x42, 0xA5, 0x81, 0x99, 0xA5, 0x42, 0x3C}},
        {"ARROW_UP", {0x18, 0x3C, 0x7E, 0xFF, 0x18, 0x18, 0x18, 0x18}},
        {"ARROW_DOWN", {0x18, 0x18, 0x18, 0x18, 0xFF, 0x7E, 0x3C, 0x18}},
        {"ARROW_LEFT", {0x10, 0x30, 0x70, 0xFF, 0xFF, 0x70, 0x30, 0x10}},
        {"ARROW_RIGHT", {0x08, 0x0C, 0x0E, 0xFF, 0xFF, 0x0E, 0x0C, 0x08}},
        {"CHECK", {0x00, 0x01, 0x03, 0x06, 0x8C, 0xD8, 0x70, 0x20}},
        {"CROSS", {0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81}},
        {"FULL", {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
    };
    const auto found = kImages.find(name);
    return found != kImages.end() ? found->second : std::array<int, 8>{};
}

std::string asciiText(std::string_view text) {
    // Accented Latin letters (UTF-8 C3 80..C3 BF) lose their accent; other characters become '?'.
    static constexpr std::string_view kLatin1 = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTs"
                                                "aaaaaaaceeeeiiiidnooooo/ouuuuyty";
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            if (c >= 0x20 && c != 0x7F) {
                result += static_cast<char>(c);
            }
        } else if (c == 0xC3 && i + 1 < text.size() && static_cast<unsigned char>(text[i + 1]) >= 0x80 &&
                   static_cast<unsigned char>(text[i + 1]) <= 0xBF) {
            result += kLatin1[static_cast<unsigned char>(text[++i]) - 0x80];
        } else if (c == 0xC5 && i + 1 < text.size() && (text[i + 1] == '\x92' || text[i + 1] == '\x93')) {
            result += text[++i] == '\x92' ? "OE" : "oe"; // Œ œ
        } else if (c >= 0xC0) {
            result += '?';
            while (i + 1 < text.size() && (static_cast<unsigned char>(text[i + 1]) & 0xC0U) == 0x80U) {
                ++i;
            }
        }
    }
    return result;
}

std::array<int, 3> colourLevels(std::string_view name) {
    static const std::map<std::string_view, std::array<int, 3>> kColours = {
        {"RED", {255, 0, 0}},     {"GREEN", {0, 255, 0}},     {"BLUE", {0, 0, 255}},
        {"YELLOW", {255, 160, 0}}, {"CYAN", {0, 255, 255}},  {"MAGENTA", {255, 0, 255}},
        {"WHITE", {255, 255, 255}}, {"OFF", {0, 0, 0}},
    };
    const auto found = kColours.find(name);
    return found != kColours.end() ? found->second : std::array<int, 3>{0, 0, 0};
}

std::string stringLiteral(std::string_view text) {
    std::string result = "\"";
    for (const char c : text) {
        switch (c) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\n': result += "\\n"; break;
        case '\t': result += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) {
                result += c; // UTF-8 bytes are kept: the serial monitor shows them
            }
        }
    }
    return result + "\"";
}

std::string numberLiteral(const std::string& text) {
    std::string trimmed;
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            trimmed += c == ',' ? '.' : c;
        }
    }
    if (trimmed.empty()) {
        return "0";
    }
    std::istringstream stream(trimmed);
    stream.imbue(std::locale::classic());
    double value = 0;
    stream >> value;
    if (stream.fail() || !stream.eof() || !std::isfinite(value)) {
        return "0";
    }
    return formatNumber(value);
}

std::string identifier(const std::string& name) {
    // Accented Latin letters (UTF-8 C3 80..C3 BF) lose their accent: "été" -> "ete".
    static constexpr std::string_view kLatin1 = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTs"
                                                "aaaaaaaceeeeiiiidnooooo_ouuuuyty";
    std::string result;
    const auto append = [&result](char c) {
        if (c == '_') {
            if (!result.empty() && result.back() != '_') {
                result += '_';
            }
        } else {
            result += c;
        }
    };
    for (std::size_t i = 0; i < name.size(); ++i) {
        const auto c = static_cast<unsigned char>(name[i]);
        if (c < 0x80) {
            append(std::isalnum(c) != 0 ? static_cast<char>(c) : '_');
        } else if (c == 0xC3 && i + 1 < name.size()) {
            const auto next = static_cast<unsigned char>(name[++i]);
            const bool letter = next >= 0x80 && next <= 0xBF && next != 0x97 && next != 0xB7;
            append(letter ? kLatin1[next - 0x80] : '_');
        } else if (c >= 0xC0) {
            append('_'); // other characters: one separator per UTF-8 sequence
            while (i + 1 < name.size() && (static_cast<unsigned char>(name[i + 1]) & 0xC0U) == 0x80U) {
                ++i;
            }
        }
    }
    while (!result.empty() && result.back() == '_') {
        result.pop_back();
    }
    if (result.empty()) {
        return "variable";
    }
    if (std::isdigit(static_cast<unsigned char>(result.front())) != 0) {
        result.insert(0, "_");
    }
    return result;
}

HandledBlocks handledBlocks() {
    return Generator::handledBlocks();
}

Sketch generate(const project::Project& project, const BlockCatalog& catalog, const Board* board) {
    return Generator(project, catalog, board).run();
}

Sketch generate(const project::Project& project) {
    return generate(project, BlockCatalog::builtin(), BoardDatabase::builtin().find(project.boardId));
}

project::Project withCppUserCode(const project::Project& project, std::vector<int>* toCheck) {
    project::Project result = project;
    if (result.userCode && result.userCode->language != project::ProgramLanguage::Cpp &&
        result.userCode->language != project::ProgramLanguage::Blocks) {
        auto converted = convert::convert(result.userCode->code, result.userCode->language, project::ProgramLanguage::Cpp);
        result.userCode = project::UserCode{project::ProgramLanguage::Cpp, std::move(converted.code)};
        if (toCheck != nullptr) {
            *toCheck = std::move(converted.toCheck);
        }
    }
    return result;
}

std::string singleFileSketch(const project::Project& project) {
    const project::Project cpp = withCppUserCode(project);
    std::string source = generate(cpp).source;
    if (!cpp.userCode) {
        return source;
    }
    const std::string include = "#include \"" + std::string(kUserCodeFile) + "\" // My code";
    const auto at = source.find(include);
    if (at == std::string::npos) {
        return source;
    }
    std::string code = cpp.userCode->code;
    while (!code.empty() && (code.back() == '\n' || code.back() == ' ' || code.back() == '\r')) {
        code.pop_back();
    }
    source.replace(at, include.size(), "// ----- My code -----\n" + code + "\n\n// ----- Blocks -----");
    return source;
}

} // namespace emboite::codegen
