#include "emboite/live.hpp"
#include "emboite/simulator.hpp"

#include "emboite/script.hpp"
#include "emboite/usercode.hpp"

#include "emboite/board_packages.hpp"
#include "emboite/codegen.hpp"
#include "emboite/diagnostics.hpp"
#include "emboite/network.hpp"
#include "emboite/resources.hpp"
#include "emboite/validator.hpp"
#include "emboite/wiring.hpp"

#include <algorithm>
#include <cstdlib>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <map>
#include <thread>
#include <utility>
#include <set>

namespace emboite::live {

namespace {

/// Time a 28BYJ-48 stepper motor takes to turn by `steps` at `rpm` (clamped to 1-15, as the
/// firmware and the sketch do); at most an hour. In 64 bits: abs(steps) * 60000 overflowed a 32-bit
/// long on Windows (audit #184).
std::chrono::milliseconds stepperMoveTime(long steps, int rpm) {
    const long long turnMs = std::llabs(static_cast<long long>(steps)) * 60000LL /
                             (static_cast<long long>(std::clamp(rpm, 1, 15)) * kStepsPerTurn);
    return std::chrono::milliseconds(std::min(turnMs, 3600LL * 1000LL));
}

/// The pins of the first "Bluetooth module" block of the running scripts, if any.
std::optional<BluetoothModule> modulePins(const project::Project& project, const Board& board) {
    const BlockCatalog& catalog = BlockCatalog::builtin();
    std::optional<BluetoothModule> found;
    for (const project::Script& script : project.scripts) {
        const BlockDefinition* first = script.blocks.empty() ? nullptr : catalog.find(script.blocks.front().type);
        if (first == nullptr || first->shape != BlockShape::Hat) {
            continue;
        }
        project::forEachBlock(script.blocks, [&](const project::Block& block) {
            if (found || block.type != "phone_module") {
                return;
            }
            const BlockDefinition* definition = catalog.find(block.type);
            const auto number = [&](const char* name) {
                const auto field = block.fields.find(name);
                const BlockArg* arg = definition != nullptr ? definition->findArg(name) : nullptr;
                const Pin* pin = board.findPin(field != block.fields.end() && !field->second.empty()
                                                   ? field->second
                                                   : (arg != nullptr ? arg->defaultValue : std::string()));
                return pin != nullptr ? pin->number : -1;
            };
            if (number("RX_PIN") >= 0 && number("TX_PIN") >= 0) {
                found = BluetoothModule{number("RX_PIN"), number("TX_PIN"), 9600};
            }
        });
    }
    return found;
}

/// The text of the first boardWifiPassword("...") (or '...') call of `code`, read by hand (no
/// std::regex on user code: it recurses once per character).
std::optional<std::string> passwordCall(const std::string& code) {
    constexpr std::string_view kName = "boardWifiPassword";
    for (auto at = code.find(kName); at != std::string::npos; at = code.find(kName, at + 1)) {
        // Not in a comment of its line (# in Python, // in C++ and JavaScript), nor a C++ definition.
        const auto lineStart = code.rfind('\n', at);
        const std::string before = code.substr(lineStart == std::string::npos ? 0 : lineStart + 1,
                                               at - (lineStart == std::string::npos ? 0 : lineStart + 1));
        if (before.find('#') != std::string::npos || before.find("//") != std::string::npos ||
            before.find("void") != std::string::npos) {
            continue;
        }
        std::size_t i = at + kName.size();
        const auto skipSpaces = [&code, &i] {
            while (i < code.size() && (code[i] == ' ' || code[i] == '\t')) {
                ++i;
            }
        };
        skipSpaces();
        if (i >= code.size() || code[i] != '(') {
            continue;
        }
        ++i;
        skipSpaces();
        if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
            continue;
        }
        const char quote = code[i];
        const auto end = code.find_first_of(std::string(1, quote) + "\n", i + 1);
        if (end != std::string::npos && code[end] == quote) {
            return code.substr(i + 1, end - i - 1);
        }
    }
    return std::nullopt;
}

/// The password of the board's own Wi-Fi network the project asks for (audit #175): the first
/// "board's Wi-Fi password" block of the running scripts, else a boardWifiPassword("...") call of its
/// Python or JavaScript code; "" for the default one.
std::string projectBoardPassword(const project::Project& project) {
    const BlockCatalog& catalog = BlockCatalog::builtin();
    std::string found;
    for (const project::Script& script : project.scripts) {
        const BlockDefinition* first = script.blocks.empty() ? nullptr : catalog.find(script.blocks.front().type);
        if (first == nullptr || first->shape != BlockShape::Hat) {
            continue;
        }
        project::forEachBlock(script.blocks, [&found](const project::Block& block) {
            if (found.empty() && block.type == "phone_wifi_password") {
                found = boardPasswordOf(block);
            }
        });
    }
    if (!found.empty()) {
        return found;
    }
    for (const std::string* code : {&project.code, project.userCode ? &project.userCode->code : nullptr}) {
        if (code != nullptr) {
            if (auto password = passwordCall(*code)) {
                return *password;
            }
        }
    }
    return {};
}

/// The blocks of the running scripts (loose blocks are ignored) that use one of `numbers`: through
/// a pin argument, the built-in LED, or a part wired to it (an I2C screen on SDA / SCL).
std::vector<std::string> blocksOnPins(const project::Project& project, const Board& board, Language language,
                                      std::initializer_list<int> numbers) {
    const BlockCatalog& catalog = BlockCatalog::builtin();
    const auto taken = [&](const Pin* pin) {
        return pin != nullptr && std::find(numbers.begin(), numbers.end(), pin->number) != numbers.end();
    };
    std::vector<std::string> blocks;
    const auto add = [&blocks](const std::string& id) {
        if (std::find(blocks.begin(), blocks.end(), id) == blocks.end()) {
            blocks.push_back(id);
        }
    };
    for (const project::Script& script : project.scripts) {
        const BlockDefinition* first = script.blocks.empty() ? nullptr : catalog.find(script.blocks.front().type);
        if (first == nullptr || first->shape != BlockShape::Hat) {
            continue;
        }
        project::forEachBlock(script.blocks, [&](const project::Block& block) {
            if (block.type == "phone_module") {
                return; // the module's own pins
            }
            if (block.type == "pins_builtin_led" && taken(board.findPin(board.builtinLed))) {
                add(block.id);
            }
            const BlockDefinition* definition = catalog.find(block.type);
            if (definition == nullptr) {
                return;
            }
            for (const BlockArg& arg : definition->args) {
                if (arg.kind != ArgKind::Pin) {
                    continue;
                }
                const auto field = block.fields.find(arg.name);
                if (taken(board.findPin(field != block.fields.end() && !field->second.empty() ? field->second
                                                                                               : arg.defaultValue))) {
                    add(block.id);
                }
            }
        });
    }
    for (const auto& component : wiring::plan(project, catalog, board, language).components) {
        if (component.kind == "bluetooth_module") {
            continue;
        }
        for (const auto& wire : component.connections) {
            if (taken(board.findPin(wire.boardPin))) {
                for (const auto& id : component.blockIds) {
                    add(id);
                }
            }
        }
    }
    return blocks;
}

using project::Block;
using project::Stack;
using std::chrono::milliseconds;

constexpr int kStepBudget = 500; ///< Blocks run per script and step before giving way.
constexpr std::string_view kDefine = "functions_define";
constexpr const char* kFunctionSlot = "#function"; ///< Frame slot of a function body (parent = its "define" hat).
constexpr std::size_t kMaxFrames = 200;

/// Ids of the phone blocks of `stack` (and of the blocks inside them).
void phoneBlocks(const Stack& stack, std::vector<std::string>& found) {
    for (const Block& block : stack) {
        // The board's Wi-Fi password is in the Phone family, but needs no phone.
        if (block.type.rfind("phone_", 0) == 0 && block.type != "phone_wifi_password") {
            found.push_back(block.id);
        }
        for (const auto& [name, input] : block.inputs) {
            if (input.block) {
                phoneBlocks(Stack{*input.block}, found);
            }
        }
        for (const auto& [name, inner] : block.statements) {
            phoneBlocks(inner, found);
        }
    }
}

/// A wait of `seconds` from `now`, at most a day: a bigger or garbled number (1e20, NaN) made the
/// conversion to milliseconds undefined and the sum overflow (audit #291).
template <typename TimePoint> TimePoint wakeAfter(TimePoint now, double seconds) {
    constexpr double kLongestWaitSeconds = 24.0 * 3600.0;
    const double bounded = std::isnan(seconds) ? 0.0 : std::clamp(seconds, 0.0, kLongestWaitSeconds);
    return now + std::chrono::milliseconds(static_cast<long long>(bounded * 1000.0));
}

/// A number of the blocks or of the board as an int in [low, high]: converting a double out of
/// the int range is undefined behaviour (a garbled "a 14 99999999999999999999", a huge index).
int toInt(double value, int low = std::numeric_limits<int>::min(), int high = std::numeric_limits<int>::max()) {
    if (std::isnan(value)) {
        return std::clamp(0, low, high);
    }
    return static_cast<int>(std::clamp(value, static_cast<double>(low), static_cast<double>(high)));
}

/// Same, rounded, for the counts of steps and the numbers shown on a display.
long toLong(double value) {
    constexpr double kLimit = 2e9; // within long on every platform, far beyond any real use
    return std::isnan(value) ? 0L : std::lround(std::clamp(value, -kLimit, kLimit));
}

std::optional<double> parseNumber(const std::string& text) {
    std::string trimmed;
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            trimmed += c == ',' ? '.' : c;
        }
    }
    std::istringstream stream(trimmed);
    stream.imbue(std::locale::classic());
    double value = 0;
    stream >> value;
    if (trimmed.empty() || stream.fail() || !stream.eof() || !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

const Block* findIn(const Stack& stack, const std::string& id);

const Block* findInside(const Block& block, const std::string& id) {
    for (const auto& [name, input] : block.inputs) {
        if (input.block) {
            if (input.block->id == id) {
                return input.block.get();
            }
            if (const Block* found = findInside(*input.block, id)) {
                return found;
            }
        }
    }
    for (const auto& [name, stack] : block.statements) {
        if (const Block* found = findIn(stack, id)) {
            return found;
        }
    }
    return nullptr;
}

const Block* findIn(const Stack& stack, const std::string& id) {
    for (const Block& block : stack) {
        if (block.id == id) {
            return &block;
        }
        if (const Block* found = findInside(block, id)) {
            return found;
        }
    }
    return nullptr;
}

/// Value printed like the board does it (emb_print): integers without decimals, else 2 decimals.
std::string formatValue(double value) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    if (value == std::floor(value) && std::fabs(value) < 2e9) {
        stream << static_cast<long long>(value);
    } else {
        stream << std::fixed << std::setprecision(2) << value;
    }
    return stream.str();
}

} // namespace

// --- LiveLink ----------------------------------------------------------------------------

Status LiveLink::handshake(milliseconds timeout, const std::atomic<bool>* cancel) {
    // A greeting proves that the firmware runs, but it may be an old one still waiting in the
    // port (sent before an upload ended, for example) while the board restarts: opening the
    // port resets most boards, and their bootloader swallows what is sent during the next
    // second or two. So the board must also answer a "?" before the blocks start.
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    // Empty until the first "?": a silent board is asked at once (time_point::min() overflowed).
    std::optional<std::chrono::steady_clock::time_point> lastAsk;
    while (std::chrono::steady_clock::now() < deadline && (cancel == nullptr || !cancel->load())) {
        auto line = transport_.readLine(milliseconds(300));
        if (!line.ok()) {
            return line.error();
        }
        if (const auto& got = line.value(); got && *got == kHello) {
            auto confirmed = confirm();
            if (!confirmed.ok()) {
                return confirmed.error();
            }
            if (confirmed.value()) {
                return success();
            }
            lastAsk = std::chrono::steady_clock::now();
            continue; // restarting: its own greeting will come
        }
        if (!line.value() && (!lastAsk || std::chrono::steady_clock::now() - *lastAsk >= milliseconds(1000))) {
            // Silent board: it did not restart, or the bootloader swallowed the last "?".
            if (auto sent = transport_.writeLine("?"); !sent.ok()) {
                return sent.error();
            }
            lastAsk = std::chrono::steady_clock::now();
        }
    }
    return Error{ErrorCode::BoardNotResponding, "no Emboîte live greeting"};
}

Result<bool> LiveLink::confirm() {
    if (auto sent = transport_.writeLine("?"); !sent.ok()) {
        return sent.error();
    }
    const auto deadline = std::chrono::steady_clock::now() + milliseconds(500);
    while (std::chrono::steady_clock::now() < deadline) {
        auto line = transport_.readLine(milliseconds(100));
        if (!line.ok()) {
            return line.error();
        }
        if (const auto& got = line.value(); got && *got == kHello) {
            return true;
        }
    }
    return false;
}

namespace {

/// Lines read past before giving up on a board that keeps sending something else than the answer.
constexpr int kMaxSkippedLines = 16;
constexpr int kMaxAnalogReading = 4095; ///< 12 bits (ESP32); 1023 on the AVR boards

/// Whether `line` answers `command` (audit #184): the kind of answer the firmware gives to that
/// command ("ok", or "r <pin> ..." for "R <pin>"...), or an error for it. Anything else is the late
/// answer of an earlier command that timed out. A late "ok" cannot be told from the next "ok": it
/// is taken by the next command that answers "ok", and skipped by the next read (R, A, U, H...).
bool answers(const std::string& command, const std::string& line) {
    const char letter = command.empty() ? '\0' : command.front();
    if (!line.empty() && line.front() == '!') {
        // "! <command>" echoes a refused command: it answers only a command of that letter. The
        // other errors ("! usb", "! locked", "! too long"...) answer the command in progress.
        const bool echo = line.size() >= 3 && line[1] == ' ' && std::isupper(static_cast<unsigned char>(line[2])) != 0 &&
                          (line.size() == 3 || line[3] == ' ');
        return !echo || line[2] == letter;
    }
    const auto kind = std::string(1, static_cast<char>(std::tolower(static_cast<unsigned char>(letter))));
    switch (letter) {
    case 'R':
    case 'A':
    case 'U':
    case 'H': { // "r <pin> <value>": the same pin as asked
        std::istringstream words(command);
        std::string ignored;
        std::string pin;
        words >> ignored >> pin;
        return line.rfind(kind + " " + pin + " ", 0) == 0;
    }
    case 'I':
    case 'B':
    case 'K': // "i ...", "b" or "b <text>", "k ..." or "k -"
        return line == kind || line.rfind(kind + " ", 0) == 0;
    default: // every other command answers "ok"
        return line == "ok";
    }
}

} // namespace

Result<std::optional<std::string>> LiveLink::readSliced(milliseconds timeout) {
    constexpr milliseconds kSlice{100};
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        const auto left = std::chrono::duration_cast<milliseconds>(deadline - std::chrono::steady_clock::now());
        auto line = transport_.readLine(std::clamp(left, milliseconds(1), kSlice));
        if (!line.ok() || line.value() || stopRaised() || left <= kSlice) {
            return line;
        }
    }
}

std::optional<std::string> LiveLink::request(const std::string& command, milliseconds timeout) {
    if (error_) {
        return std::nullopt;
    }
    if (auto sent = transport_.writeLine(command); !sent.ok()) {
        error_ = sent.error();
        return std::nullopt;
    }
    // One deadline for the answer: lines skipped on the way do not give the board more time.
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (int skipped = 0;; ++skipped) {
        const auto left = std::chrono::duration_cast<milliseconds>(deadline - std::chrono::steady_clock::now());
        if (skipped > kMaxSkippedLines || (skipped > 0 && left <= milliseconds(0))) {
            error_ = Error{ErrorCode::BoardNotResponding, "no answer to " + command + " among the lines received"};
            return std::nullopt;
        }
        auto line = readSliced(std::max(left, milliseconds(1)));
        if (!line.ok()) {
            error_ = line.error();
            return std::nullopt;
        }
        if (!line.value() && stopRaised()) {
            return std::nullopt; // Stop: no answer is waited for, and it is not a board problem
        }
        if (!line.value()) {
            error_ = Error{ErrorCode::BoardNotResponding, "no answer to " + command};
            return std::nullopt;
        }
        if (line.value().value_or(std::string()) == kHello) {
            continue; // the board restarted: its greeting is not an answer
        }
        if (!answers(command, line.value().value_or(std::string()))) {
            continue; // the late answer of an earlier command: not this one's (audit #184)
        }
        // "! D 13 1": the board refused this command (an unknown pin, a reserved one).
        if (const std::string& answer = line.value().value(); answer.size() > 3 && answer.compare(0, 2, "! ") == 0 &&
                                                              std::isupper(static_cast<unsigned char>(answer[2])) != 0 &&
                                                              answer[2] == command.front() && !refusal_) {
            refusal_ = command;
        }
        return line.value();
    }
}

std::optional<std::string> LiveLink::takeRefusal() {
    return std::exchange(refusal_, std::nullopt);
}

void LiveLink::setMode(int pin, PinMode mode) {
    const char letter = mode == PinMode::Output ? 'O' : (mode == PinMode::InputPullup ? 'U' : 'I');
    (void)request("M " + std::to_string(pin) + " " + letter);
}

void LiveLink::digitalWrite(int pin, bool high) {
    (void)request("D " + std::to_string(pin) + (high ? " 1" : " 0"));
}

void LiveLink::analogWrite(int pin, int value) {
    (void)request("P " + std::to_string(pin) + " " + std::to_string(std::clamp(value, 0, 255)));
}

bool LiveLink::digitalRead(int pin) {
    const auto reply = request("R " + std::to_string(pin));
    return reply && reply->size() > 2 && reply->back() == '1';
}

int LiveLink::analogRead(int pin) {
    const auto reply = request("A " + std::to_string(pin));
    if (!reply) {
        return 0;
    }
    const auto space = reply->find_last_of(' ');
    const auto value = parseNumber(space == std::string::npos ? *reply : reply->substr(space + 1));
    return value ? toInt(*value, 0, kMaxAnalogReading) : 0;
}

void LiveLink::tone(int pin, int frequency, int milliseconds) {
    (void)request("T " + std::to_string(pin) + " " + std::to_string(std::clamp(frequency, 0, 65535)) + " " +
                  std::to_string(std::max(milliseconds, 0)));
}

void LiveLink::servoWrite(int pin, int angle) {
    (void)request("S " + std::to_string(pin) + " " + std::to_string(std::clamp(angle, 0, 180)));
}

void LiveLink::stepper(const std::array<int, 4>& pins, long steps, int rpm) {
    // The firmware turns the motor in a blocking loop and answers when it is done, and even X cannot
    // get through meanwhile: the move is sent in pieces of half a second, so that Stop is felt
    // between two of them (audit #287). At most an hour of moves, as before.
    rpm = std::clamp(rpm, 1, 15);
    const long long perSecond = std::max(1LL, rpm * kStepsPerTurn / 60LL);
    const long long piece = std::max(1LL, perSecond / 2);
    long long remaining = std::min(std::llabs(static_cast<long long>(steps)), perSecond * 3600LL);
    const int direction = steps < 0 ? -1 : 1;
    std::string command = "Q";
    for (const int pin : pins) {
        command += " " + std::to_string(pin);
    }
    while (remaining > 0 && !stopRaised()) {
        const long now = static_cast<long>(std::min(remaining, piece));
        // The firmware answers once the motor has turned: wait for the piece (plus some margin).
        const auto reply = request(command + " " + std::to_string(direction * now) + " " + std::to_string(rpm),
                                   stepperMoveTime(now, rpm) + milliseconds(2000));
        if (!reply || reply->rfind("! ", 0) == 0) {
            return; // no answer, or the board refused the move: not one refusal per piece
        }
        remaining -= now;
    }
}

void LiveLink::digits(int clk, int dio, std::optional<long> number) {
    (void)request("F " + std::to_string(clk) + " " + std::to_string(dio) + " " +
                  (number ? std::to_string(*number) : std::string("-")));
}

double LiveLink::distance(int trigPin, int echoPin) {
    // The firmware answers in millimetres: "u <trig> <mm>".
    const auto reply = request("U " + std::to_string(trigPin) + " " + std::to_string(echoPin));
    if (!reply) {
        return 400;
    }
    const auto space = reply->find_last_of(' ');
    const auto value = parseNumber(space == std::string::npos ? *reply : reply->substr(space + 1));
    return value ? std::clamp(*value / 10.0, 0.0, 400.0) : 400;
}

std::optional<std::pair<double, double>> LiveLink::dht(int pin, int model) {
    // "h <pin> <tenths of °C> <tenths of %>"; the first reading waits for the sensor to wake up.
    const auto reply = request("H " + std::to_string(pin) + " " + std::to_string(model), milliseconds(3000));
    if (!reply) {
        return std::nullopt;
    }
    std::istringstream words(*reply);
    std::string kind;
    long number = 0;
    long temperature = -9999;
    long humidity = -9999;
    words >> kind >> number >> temperature >> humidity;
    if (words.fail() || temperature == -9999 || humidity == -9999) {
        return std::nullopt;
    }
    return std::pair{static_cast<double>(temperature) / 10.0, static_cast<double>(humidity) / 10.0};
}

namespace {
std::string screenText(const std::string& text) {
    std::string line = codegen::asciiText(text);
    return line.size() > 16 ? line.substr(0, 16) : line;
}
} // namespace

void LiveLink::lcdLine(int row, const std::string& text) {
    (void)request("L " + std::to_string(std::clamp(row, 0, 2)) + " " + screenText(text));
}

void LiveLink::lcd16Line(const std::array<int, 6>& pins, int row, const std::string& text) {
    std::string command = "C";
    for (const int pin : pins) {
        command += " " + std::to_string(pin);
    }
    (void)request(command + " " + std::to_string(std::clamp(row, 0, 2)) + " " + screenText(text));
}

void LiveLink::oledLine(int row, const std::string& text) {
    (void)request("O " + std::to_string(std::clamp(row, 0, 8)) + " " + screenText(text));
}

void LiveLink::pixels(int pin, int count, int index, int red, int green, int blue) {
    (void)request("N " + std::to_string(pin) + " " + std::to_string(std::clamp(count, 1, 100)) + " " +
                  std::to_string(std::max(index, 0)) + " " + std::to_string(std::clamp(red, 0, 255)) + " " +
                  std::to_string(std::clamp(green, 0, 255)) + " " + std::to_string(std::clamp(blue, 0, 255)));
}

void LiveLink::matrixRow(int din, int clk, int cs, int row, int bits) {
    (void)request("G " + std::to_string(din) + " " + std::to_string(clk) + " " + std::to_string(cs) + " " +
                  std::to_string(std::clamp(row, 1, 8)) + " " + std::to_string(static_cast<unsigned int>(bits) & 0xFFU));
}

void LiveLink::reset() {
    (void)request("X");
}

std::optional<std::string> LiveLink::phoneMessage() {
    const auto answer = request("B");
    if (!answer || answer->size() < 3 || answer->rfind("b ", 0) != 0) {
        return std::nullopt;
    }
    return answer->substr(2);
}

void LiveLink::phoneModule(int rx, int tx) {
    // Saved on the board too: the same link serves the Live mode over Bluetooth later.
    (void)request("J " + std::to_string(rx) + " " + std::to_string(tx) + " 9600", milliseconds(1000));
}

Result<bool> LiveLink::setBoardPassword(const std::string& password) {
    // Taken over USB only: the firmware answers "! usb" over Wi-Fi and Bluetooth.
    if (!password.empty() && !isBoardPassword(password)) {
        return Error{ErrorCode::WrongBoardPassword, "not a board password (8 to 63 printable ASCII characters)"};
    }
    const auto answer = request(password.empty() ? std::string("V") : "V " + password, milliseconds(3000));
    if (answer && *answer == "ok") {
        return true;
    }
    if (answer && (*answer == "! usb" || *answer == "! locked")) {
        return false; // Wi-Fi, or a Bluetooth link still locked: unlock() is the way
    }
    return takeError().value_or(Error{ErrorCode::BoardNotResponding, "no answer to V"});
}

bool LiveLink::isLocked() {
    const auto answer = request("I", milliseconds(1000));
    return answer && *answer == "! locked";
}

Status LiveLink::unlock(const std::string& password) {
    const auto answer = request("Z " + password, milliseconds(2000));
    if (answer && *answer == "ok") {
        return success();
    }
    if (answer && *answer == "! password") {
        return Error{ErrorCode::WrongBoardPassword, "the board's Wi-Fi password is another one"};
    }
    return takeError().value_or(Error{ErrorCode::BoardNotResponding, "no answer to Z"});
}

bool isBoardPassword(std::string_view password) {
    return password.size() >= 8 && password.size() <= 63 &&
           std::all_of(password.begin(), password.end(), [](char c) { return c >= 0x20 && c <= 0x7E; });
}

std::string boardPasswordOf(const project::Block& block) {
    if (const auto input = block.inputs.find("PASSWORD"); input != block.inputs.end()) {
        return input->second.block ? std::string() : input->second.value;
    }
    const auto field = block.fields.find("PASSWORD");
    return field != block.fields.end() ? field->second : std::string();
}

void LiveLink::phoneSend(const std::string& text) {
    std::string line;
    for (const char c : text) {
        line += c == '\n' || c == '\r' || c == '\t' ? ' ' : c;
    }
    if (line.size() > 100) { // the firmware reads lines of 120 bytes at most
        std::size_t end = 100;
        while (end > 0 && (static_cast<unsigned char>(line[end]) & 0xC0) == 0x80) {
            --end; // not in the middle of a UTF-8 character
        }
        line.resize(end);
    }
    (void)request("Y " + line);
}

std::string simpleText(std::string_view text) {
    static constexpr std::string_view kPlain = "aaaaaaaceeeeiiiidnooooo/ouuuuypy"; // U+00E0 to U+00FF
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == 0xC3 && i + 1 < text.size()) {
            auto next = static_cast<unsigned char>(text[++i]);
            if (next >= 0x80 && next <= 0x9F) {
                next += 0x20; // capital letter
            }
            result += next >= 0xA0 && next <= 0xBF ? kPlain[next - 0xA0] : '?';
        } else {
            result += static_cast<char>(std::tolower(c));
        }
    }
    const auto first = result.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return {};
    }
    return result.substr(first, result.find_last_not_of(" \t") - first + 1);
}

Result<LiveLink::NetworkState> LiveLink::networkState() {
    const auto answer = request("I", milliseconds(1000));
    if (!answer) {
        return takeError().value_or(Error{ErrorCode::BoardNotResponding, "no answer to I"});
    }
    std::istringstream words(*answer);
    std::string kind;
    NetworkState state;
    words >> kind >> state.accessPoint >> state.accessPointAddress >> state.address;
    if (kind != "i" || state.accessPoint.empty()) {
        return Error{ErrorCode::BoardNotResponding, "unexpected answer to I: " + *answer};
    }
    if (state.address == "-") {
        state.address.clear();
    }
    return state;
}

Result<std::optional<BluetoothModule>> LiveLink::bluetoothModule() {
    const auto answer = request("K", milliseconds(1000));
    if (!answer) {
        return takeError().value_or(Error{ErrorCode::BoardNotResponding, "no answer to K"});
    }
    if (answer->rfind("! ", 0) == 0 || *answer == "k -") {
        return std::optional<BluetoothModule>(); // no module, or a board without one (ESP32)
    }
    std::istringstream words(*answer);
    std::string kind;
    BluetoothModule module;
    words >> kind >> module.rx >> module.tx >> module.baud;
    if (kind != "k" || words.fail()) {
        return Error{ErrorCode::BoardNotResponding, "unexpected answer to K: " + *answer};
    }
    return std::optional<BluetoothModule>(module);
}

Status LiveLink::setBluetoothModule(const std::optional<BluetoothModule>& module) {
    const std::string command = module ? "J " + std::to_string(module->rx) + " " + std::to_string(module->tx) + " " +
                                             std::to_string(module->baud)
                                       : std::string("J");
    const auto answer = request(command, milliseconds(1000));
    if (!answer || *answer != "ok") {
        return takeError().value_or(Error{ErrorCode::BoardNotResponding, "unexpected answer to J: " + answer.value_or("")});
    }
    return success();
}

std::string bluetoothModuleProblem(const Board& board, const BluetoothModule& module) {
    return emboite::bluetoothModuleProblem(board, module.rx, module.tx, module.baud);
}

Status LiveLink::joinNetwork(const std::string& name, const std::string& password) {
    const auto clean = [](std::string text) { // one line, the tab separates the name and the password
        text.erase(std::remove_if(text.begin(), text.end(), [](char c) { return c == '\n' || c == '\r' || c == '\t'; }),
                   text.end());
        return text;
    };
    const auto answer = request("W " + clean(name) + "\t" + clean(password), milliseconds(3000));
    if (!answer || *answer != "ok") {
        return takeError().value_or(Error{ErrorCode::BoardNotResponding, "no answer to W"});
    }
    return success();
}

std::optional<Error> LiveLink::takeError() {
    auto error = std::move(error_);
    error_.reset();
    return error;
}

// --- Interpreter -------------------------------------------------------------------------

// --- Wiring check -------------------------------------------------------------------------

namespace {

/// One input read by the blocks, and the blocks reading it.
struct CheckedInput {
    enum class Kind { Button, Digital, Analog, Distance, Dht };
    Kind kind = Kind::Digital;
    int pin = -1;     ///< Echo pin for a distance sensor.
    int trig = -1;    ///< Distance sensor.
    int model = 11;   ///< DHT11 or DHT22.
    bool pullUp = false;
    std::vector<std::string> blockIds;
};

std::string fieldOr(const Block& block, const BlockCatalog& catalog, const std::string& name) {
    if (const auto found = block.fields.find(name); found != block.fields.end() && !found->second.empty()) {
        return found->second;
    }
    const BlockDefinition* definition = catalog.find(block.type);
    const BlockArg* arg = definition != nullptr ? definition->findArg(name) : nullptr;
    return arg != nullptr ? arg->defaultValue : std::string{};
}

std::vector<CheckedInput> inputsOf(const project::Project& project, const BlockCatalog& catalog, const Board& board) {
    std::vector<CheckedInput> inputs;
    std::set<int> pullUps; // pins set to "input with pull-up" by a block
    const auto add = [&](CheckedInput::Kind kind, int pin, const Block& block) -> CheckedInput& {
        for (CheckedInput& input : inputs) {
            if (input.kind == kind && input.pin == pin) {
                input.blockIds.push_back(block.id);
                return input;
            }
        }
        CheckedInput input;
        input.kind = kind;
        input.pin = pin;
        input.blockIds.push_back(block.id);
        inputs.push_back(std::move(input));
        return inputs.back();
    };
    const auto pinOf = [&](const Block& block, const char* name) {
        const Pin* found = board.findPin(fieldOr(block, catalog, name));
        return found != nullptr ? found->number : -1;
    };
    for (const project::Script& script : project.scripts) {
        if (script.blocks.empty()) {
            continue;
        }
        const BlockDefinition* hat = catalog.find(script.blocks.front().type);
        if (hat == nullptr || hat->shape != BlockShape::Hat) {
            continue; // loose blocks do not run
        }
        project::forEachBlock(script.blocks, [&](const Block& block) {
            const std::string& type = block.type;
            if (type == "sensors_button_pressed") {
                if (const int pin = pinOf(block, "PIN"); pin >= 0) {
                    add(CheckedInput::Kind::Button, pin, block).pullUp = true;
                }
            } else if (type == "pins_digital_read") {
                if (const int pin = pinOf(block, "PIN"); pin >= 0) {
                    add(CheckedInput::Kind::Digital, pin, block);
                }
            } else if (type == "pins_analog_read" || type == "sensors_potentiometer" || type == "sensors_light") {
                if (const int pin = pinOf(block, "PIN"); pin >= 0) {
                    add(CheckedInput::Kind::Analog, pin, block);
                }
            } else if (type == "sensors_joystick" || type == "sensors_joystick_direction") {
                for (const char* axis : {"X_PIN", "Y_PIN"}) {
                    if (const int pin = pinOf(block, axis); pin >= 0) {
                        add(CheckedInput::Kind::Analog, pin, block);
                    }
                }
            } else if (type == "sensors_joystick_pressed") {
                if (const int pin = pinOf(block, "SW_PIN"); pin >= 0) {
                    add(CheckedInput::Kind::Button, pin, block).pullUp = true;
                }
            } else if (type == "sensors_motion" || type == "sensors_obstacle") {
                if (const int pin = pinOf(block, "PIN"); pin >= 0) {
                    add(CheckedInput::Kind::Digital, pin, block).pullUp = type == "sensors_obstacle";
                }
            } else if (type == "sensors_distance") {
                const int trig = pinOf(block, "TRIG_PIN");
                const int echo = pinOf(block, "ECHO_PIN");
                if (trig >= 0 && echo >= 0) {
                    add(CheckedInput::Kind::Distance, echo, block).trig = trig;
                }
            } else if (type == "sensors_temperature" || type == "sensors_humidity") {
                if (const int pin = pinOf(block, "PIN"); pin >= 0) {
                    add(CheckedInput::Kind::Dht, pin, block).model = fieldOr(block, catalog, "MODEL") == "DHT22" ? 22 : 11;
                }
            } else if (type == "pins_set_mode" && fieldOr(block, catalog, "MODE") != "INPUT") {
                if (const int pin = pinOf(block, "PIN"); pin >= 0) {
                    pullUps.insert(pin);
                }
            }
        });
    }
    for (CheckedInput& input : inputs) {
        if (input.kind == CheckedInput::Kind::Digital && pullUps.count(input.pin) != 0) {
            input.pullUp = true;
        }
    }
    return inputs;
}

/// Changes of value between samples that are far apart (a floating input jumps around).
int jumps(const std::vector<int>& samples, int threshold) {
    int count = 0;
    for (std::size_t i = 1; i < samples.size(); ++i) {
        if (std::abs(samples[i] - samples[i - 1]) >= threshold) {
            ++count;
        }
    }
    return count;
}

} // namespace

std::vector<WiringHint> checkWiring(const project::Project& project, const BlockCatalog& catalog, const Board& board,
                                    Pins& pins, Language language, milliseconds duration,
                                    const std::atomic<bool>* stop) {
    const auto stopped = [stop] { return stop != nullptr && stop->load(); };
    std::vector<CheckedInput> inputs = inputsOf(project, catalog, board);
    std::vector<WiringHint> hints;
    if (inputs.empty()) {
        return hints;
    }
    const auto label = [&](int pin) {
        const Pin* found = board.findPin(pin);
        return found != nullptr ? found->label : std::to_string(pin);
    };
    const auto hint = [&](const CheckedInput& input, const char* key,
                          const TranslationParams& params) {
        hints.push_back({tr(key, language, params), input.blockIds});
    };

    // Digital and analog inputs: sampled together, about every 50 ms.
    constexpr int kSamples = 16;
    std::map<std::size_t, std::vector<int>> samples;
    for (const CheckedInput& input : inputs) {
        if (input.kind == CheckedInput::Kind::Button || input.kind == CheckedInput::Kind::Digital ||
            input.kind == CheckedInput::Kind::Analog) {
            pins.setMode(input.pin, input.pullUp ? PinMode::InputPullup : PinMode::Input);
        }
    }
    const auto pause = duration / kSamples;
    for (int sample = 0; sample < kSamples && !stopped(); ++sample) {
        for (std::size_t index = 0; index < inputs.size(); ++index) {
            const CheckedInput& input = inputs[index];
            if (input.kind == CheckedInput::Kind::Analog) {
                samples[index].push_back(pins.analogRead(input.pin));
            } else if (input.kind == CheckedInput::Kind::Button || input.kind == CheckedInput::Kind::Digital) {
                samples[index].push_back(pins.digitalRead(input.pin) ? 1 : 0);
            }
        }
        if (pause.count() > 0) {
            std::this_thread::sleep_for(pause);
        }
    }

    for (std::size_t index = 0; index < inputs.size() && !stopped(); ++index) {
        const CheckedInput& input = inputs[index];
        const TranslationParams pin{{"pin", label(input.pin)}};
        const std::vector<int>& values = samples[index];
        switch (input.kind) {
        case CheckedInput::Kind::Button:
            // Wired between the pin and GND: LOW only while pressed.
            if (!values.empty() && std::all_of(values.begin(), values.end(), [](int v) { return v == 0; })) {
                hint(input, "live.wiring_button_pressed", pin);
            }
            break;
        case CheckedInput::Kind::Digital:
            if (!input.pullUp && jumps(values, 1) >= 3) {
                hint(input, "live.wiring_digital_floating", pin);
            }
            break;
        case CheckedInput::Kind::Analog:
            if (jumps(values, 150) >= 3) {
                hint(input, "live.wiring_analog_floating", pin);
            }
            break;
        case CheckedInput::Kind::Distance: {
            bool echo = false;
            for (int attempt = 0; attempt < 3 && !echo && !stopped(); ++attempt) {
                echo = pins.distance(input.trig, input.pin) < 399.5; // 400: no echo came back
            }
            if (!echo) {
                hint(input, "live.wiring_no_echo", {{"trig", label(input.trig)}, {"echo", label(input.pin)}});
            }
            break;
        }
        case CheckedInput::Kind::Dht:
            if (!pins.dht(input.pin, input.model)) {
                hint(input, "live.wiring_dht", {{"pin", label(input.pin)}, {"model", input.model == 22 ? "DHT22" : "DHT11"}});
            }
            break;
        }
    }
    return hints;
}

Interpreter::Interpreter(project::Project project, const BlockCatalog& catalog, const Board& board, Pins& pins,
                         UserCode* userCode)
    : project_(std::move(project)), catalog_(catalog), board_(board), pins_(pins), userCode_(userCode) {
    for (const project::Variable& variable : project_.variables) {
        variables_[variable.id] = variable.initialValue;
    }
    readUserDeclarations();
    start();
}

void Interpreter::readUserDeclarations() {
    userParameters_.clear();
    for (const auto& declaration : usercode::declarations(project_)) {
        if (declaration.kind == usercode::Declaration::Kind::Function) {
            userParameters_[declaration.name] = declaration.parameters.size();
        }
    }
}

std::vector<double> Interpreter::userArguments(const Block& block) {
    std::vector<double> arguments;
    const auto found = userParameters_.find(field(block, std::string(usercode::kNameField)));
    const std::size_t count = found != userParameters_.end() ? found->second : 0;
    arguments.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        arguments.push_back(number(block, "ARG" + std::to_string(i + 1)));
    }
    return arguments;
}

void Interpreter::start() {
    threads_.clear();
    for (const project::Script& script : project_.scripts) {
        if (script.blocks.empty()) {
            continue;
        }
        const BlockDefinition* definition = catalog_.find(script.blocks.front().type);
        if (definition == nullptr || definition->shape != BlockShape::Hat) {
            continue; // loose blocks do not run
        }
        if (script.blocks.front().type == kDefine) {
            continue; // a function runs when it is called
        }
        Thread thread;
        thread.hat = script.blocks.front().id;
        thread.frames.push_back({&script.blocks, 1, {}, {}, {}, 0, {}});
        threads_.push_back(std::move(thread));
    }
}

void Interpreter::step(Clock now) {
    if (!paused_) {
        pendingSteps_ = 0;
        for (Thread& thread : threads_) {
            if (!thread.done && thread.wakeAt <= now) {
                run(thread, now, kStepBudget);
            }
        }
        return;
    }
    // Step by step: one block per click, the scripts in turn; a wait never holds a script back.
    for (; pendingSteps_ > 0; --pendingSteps_) {
        for (std::size_t tried = 0; tried < threads_.size(); ++tried) {
            Thread& thread = threads_[stepCursor_++ % threads_.size()];
            if (!thread.done) {
                thread.wakeAt = now;
                run(thread, now, 1);
                break;
            }
        }
    }
    for (Thread& thread : threads_) {
        if (!thread.done) {
            run(thread, now, 0); // shows the block each script runs next
        }
    }
}

bool Interpreter::finished() const {
    return std::all_of(threads_.begin(), threads_.end(), [](const Thread& thread) { return thread.done; });
}

std::vector<std::string> Interpreter::runningBlocks() const {
    std::vector<std::string> ids;
    for (const Thread& thread : threads_) {
        if (!thread.done && !thread.current.empty()) {
            ids.push_back(thread.current);
        }
    }
    return ids;
}

std::string Interpreter::field(const Block& block, const std::string& name) const {
    if (const auto found = block.fields.find(name); found != block.fields.end() && !found->second.empty()) {
        return found->second;
    }
    const BlockDefinition* definition = catalog_.find(block.type);
    const BlockArg* arg = definition != nullptr ? definition->findArg(name) : nullptr;
    return arg != nullptr ? arg->defaultValue : std::string{};
}

void Interpreter::record(int pin, double value) {
    const Pin* found = board_.findPin(pin);
    readings_[found != nullptr ? found->label : std::to_string(pin)] = value;
}

std::vector<std::string> Interpreter::takeOutput() {
    std::vector<std::string> lines;
    lines.swap(output_);
    return lines;
}

int Interpreter::pin(const Block& block, const std::string& name, PinMode mode) {
    const Pin* found = board_.findPin(field(block, name));
    if (found == nullptr) {
        return -1; // the validator reports it before Live starts
    }
    auto it = modes_.find(found->number);
    // Reading a pin set as an input with pull-up keeps the pull-up.
    const bool keep = it != modes_.end() && mode == PinMode::Input && it->second == PinMode::InputPullup;
    if (!keep && (it == modes_.end() || it->second != mode)) {
        pins_.setMode(found->number, mode);
        modes_[found->number] = mode;
    }
    return found->number;
}

void Interpreter::pollPhone() {
    if (auto message = pins_.phoneMessage()) {
        phoneLine_ = std::move(*message);
        if (const auto value = parseNumber(phoneLine_)) {
            phoneNumber_ = *value;
        }
    }
}

std::string Interpreter::text(const Block& block, const std::string& name) {
    const auto input = block.inputs.find(name);
    if (input != block.inputs.end() && input->second.block) {
        return formatValue(evaluate(*input->second.block));
    }
    return input != block.inputs.end() ? input->second.value : field(block, name);
}

int Interpreter::pinNumber(const Block& block, const std::string& name) const {
    const Pin* found = board_.findPin(field(block, name));
    return found != nullptr ? found->number : -1;
}

double Interpreter::number(const Block& block, const std::string& name) {
    if (const auto input = block.inputs.find(name); input != block.inputs.end()) {
        if (input->second.block) {
            return evaluate(*input->second.block);
        }
        return parseNumber(input->second.value).value_or(0);
    }
    return parseNumber(field(block, name)).value_or(0);
}

bool Interpreter::condition(const Block& block, const std::string& name) {
    const auto input = block.inputs.find(name);
    return input != block.inputs.end() && input->second.block && evaluate(*input->second.block) != 0;
}

std::pair<double, double> Interpreter::both(const Block& block, const char* first, const char* second) {
    const double a = number(block, first);
    return {a, number(block, second)};
}

const std::map<std::string_view, Interpreter::ValueHandler, std::less<>>& Interpreter::valueHandlers() {
    static const std::map<std::string_view, ValueHandler, std::less<>> kHandlers = {
        {"operators_add", &Interpreter::valueAdd},
        {"operators_subtract", &Interpreter::valueSubtract},
        {"operators_multiply", &Interpreter::valueMultiply},
        {"operators_divide", &Interpreter::valueDivide},
        {"operators_lt", &Interpreter::valueLessThan},
        {"operators_gt", &Interpreter::valueGreaterThan},
        {"operators_equals", &Interpreter::valueEquals},
        {"operators_and", &Interpreter::valueAnd},
        {"operators_or", &Interpreter::valueOr},
        {"operators_not", &Interpreter::valueNot},
        {"operators_random", &Interpreter::valueRandom},
        {"operators_map", &Interpreter::valueMap},
        {"pins_digital_read", &Interpreter::valuePinsDigitalRead},
        {"pins_analog_read", &Interpreter::valuePinsAnalogRead},
        {"phone_received", &Interpreter::valuePhoneReceived},
        {"phone_number", &Interpreter::valuePhoneNumber},
        {"sensors_button_pressed", &Interpreter::valueSensorsButtonPressed},
        {"sensors_potentiometer", &Interpreter::valuePercentSensor},
        {"sensors_light", &Interpreter::valuePercentSensor},
        {"sensors_joystick", &Interpreter::valueJoystick},
        {"sensors_joystick_direction", &Interpreter::valueJoystick},
        {"sensors_joystick_pressed", &Interpreter::valuePulledLow},
        {"sensors_obstacle", &Interpreter::valuePulledLow},
        {"sensors_motion", &Interpreter::valueSensorsMotion},
        {"sensors_distance", &Interpreter::valueSensorsDistance},
        {"sound_note", &Interpreter::valueSoundNote},
        {"sensors_temperature", &Interpreter::valueDht},
        {"sensors_humidity", &Interpreter::valueDht},
        {usercode::kValueBlock, &Interpreter::valueMyCode},
        {usercode::kGetBlock, &Interpreter::valueMyCode},
        {"variables_get", &Interpreter::valueVariablesGet},
        {"functions_parameter", &Interpreter::valueFunctionsParameter},
    };
    return kHandlers;
}

double Interpreter::evaluate(const Block& block) {
    const auto& handlers = valueHandlers();
    const auto found = handlers.find(block.type);
    return found != handlers.end() ? (this->*found->second)(block) : 0;
}

double Interpreter::valueAdd(const Block& block) {
    const auto [a, b] = both(block, "NUM1", "NUM2");
    return a + b;
}

double Interpreter::valueSubtract(const Block& block) {
    const auto [a, b] = both(block, "NUM1", "NUM2");
    return a - b;
}

double Interpreter::valueMultiply(const Block& block) {
    const auto [a, b] = both(block, "NUM1", "NUM2");
    return a * b;
}

double Interpreter::valueDivide(const Block& block) {
    const auto [a, b] = both(block, "NUM1", "NUM2");
    return b == 0 ? 0 : a / b;
}

double Interpreter::valueLessThan(const Block& block) {
    const auto [a, b] = both(block, "NUM1", "NUM2");
    return a < b ? 1 : 0;
}

double Interpreter::valueGreaterThan(const Block& block) {
    const auto [a, b] = both(block, "NUM1", "NUM2");
    return a > b ? 1 : 0;
}

double Interpreter::valueEquals(const Block& block) {
    const auto [a, b] = both(block, "NUM1", "NUM2");
    return a == b ? 1 : 0;
}

double Interpreter::valueAnd(const Block& block) {
    return condition(block, "OPERAND1") && condition(block, "OPERAND2") ? 1 : 0;
}

double Interpreter::valueOr(const Block& block) {
    return condition(block, "OPERAND1") || condition(block, "OPERAND2") ? 1 : 0;
}

double Interpreter::valueNot(const Block& block) {
    return condition(block, "OPERAND") ? 0 : 1;
}

double Interpreter::valueRandom(const Block& block) {
    const auto [a, b] = both(block, "FROM", "TO");
    const long low = toLong(std::trunc(std::min(a, b))); // truncated, as (long) in the sketch
    const long high = toLong(std::trunc(std::max(a, b)));
    // mt19937 and the modulo give the same numbers on every compiler (uniform_int_distribution
    // does not), so a seeded run is the same on every OS (golden tests, #199).
    const auto span = static_cast<unsigned long long>(static_cast<long long>(high) - low) + 1ULL;
    return static_cast<double>(static_cast<long long>(low) + static_cast<long long>(random_() % span));
}

double Interpreter::valueMap(const Block& block) {
    const double value = number(block, "VALUE");
    const double fromLow = number(block, "FROM_LOW");
    const double fromHigh = number(block, "FROM_HIGH");
    const double toLow = number(block, "TO_LOW");
    const double toHigh = number(block, "TO_HIGH");
    return fromHigh == fromLow ? toLow : toLow + (value - fromLow) * (toHigh - toLow) / (fromHigh - fromLow);
}

double Interpreter::valuePinsDigitalRead(const Block& block) {
    const int number = pin(block, "PIN", PinMode::Input);
    if (number < 0) {
        return 0;
    }
    const bool high = pins_.digitalRead(number);
    record(number, high ? 1 : 0);
    return high == (field(block, "STATE") != "LOW") ? 1 : 0;
}

double Interpreter::valuePinsAnalogRead(const Block& block) {
    const int number = pin(block, "PIN", PinMode::Input);
    if (number < 0) {
        return 0;
    }
    const int value = pins_.analogRead(number);
    record(number, value);
    return value;
}

double Interpreter::valuePhoneReceived(const Block& block) {
    pollPhone();
    if (phoneLine_.empty() || simpleText(phoneLine_) != simpleText(text(block, "MESSAGE"))) {
        return 0;
    }
    phoneLine_.clear(); // true only once for each message
    return 1;
}

double Interpreter::valuePhoneNumber(const Block& /*block*/) {
    pollPhone();
    return phoneNumber_;
}

double Interpreter::valueSensorsButtonPressed(const Block& block) {
    const int number = pin(block, "PIN", PinMode::InputPullup);
    if (number < 0) {
        return 0;
    }
    const bool pressed = !pins_.digitalRead(number); // wired to GND: LOW when pressed
    record(number, pressed ? 1 : 0);
    return pressed ? 1 : 0;
}

double Interpreter::valuePercentSensor(const Block& block) {
    const int number = pin(block, "PIN", PinMode::Input);
    if (number < 0) {
        return 0;
    }
    const double percent = pins_.analogRead(number) * 100.0 / 1023.0;
    record(number, percent);
    return percent;
}

double Interpreter::valueJoystick(const Block& block) {
    const std::string& type = block.type;
    const std::string direction = field(block, "DIRECTION");
    const bool horizontal = type == "sensors_joystick" ? field(block, "AXIS") != "Y"
                                                       : direction == "LEFT" || direction == "RIGHT";
    const int number = pin(block, horizontal ? "X_PIN" : "Y_PIN", PinMode::Input);
    if (number < 0) {
        return 0;
    }
    const int value = pins_.analogRead(number);
    record(number, value * 100.0 / 1023.0);
    if (type == "sensors_joystick") {
        return value * 100.0 / 1023.0;
    }
    return (direction == "LEFT" || direction == "UP" ? value < 256 : value > 767) ? 1 : 0;
}

double Interpreter::valuePulledLow(const Block& block) {
    const std::string& type = block.type;
    // Both pull their pin LOW: the joystick button to GND, the sensor when something is in front.
    const int number = pin(block, type == "sensors_obstacle" ? "PIN" : "SW_PIN", PinMode::InputPullup);
    if (number < 0) {
        return 0;
    }
    const bool low = !pins_.digitalRead(number);
    record(number, low ? 1 : 0);
    return low ? 1 : 0;
}

double Interpreter::valueSensorsMotion(const Block& block) {
    const int number = pin(block, "PIN", PinMode::Input);
    if (number < 0) {
        return 0;
    }
    const bool high = pins_.digitalRead(number);
    record(number, high ? 1 : 0);
    return high ? 1 : 0;
}

namespace {
constexpr double kNoEcho = 400; // what LiveLink::distance gives when no echo came back
constexpr int kDhtMissesBeforeHint = 3;
constexpr int kEchoMissesBeforeHint = 30; // "nothing in front" also reads 400: only a long run is told
} // namespace

double Interpreter::valueSensorsDistance(const Block& block) {
    const int trig = pinNumber(block, "TRIG_PIN");
    const int echo = pinNumber(block, "ECHO_PIN");
    if (trig < 0 || echo < 0) {
        return 400;
    }
    modes_[trig] = PinMode::Output; // the firmware sets both pins itself
    modes_[echo] = PinMode::Input;
    const double centimetres = pins_.distance(trig, echo);
    if (centimetres < kNoEcho - 0.5) {
        sensorMisses_[echo] = 0;
    } else if (++sensorMisses_[echo] == kEchoMissesBeforeHint) {
        deadSensors_.push_back({block.id, false, echo, trig, 0});
    }
    record(echo, centimetres);
    return centimetres;
}

double Interpreter::valueSoundNote(const Block& block) {
    return parseNumber(field(block, "NOTE")).value_or(0);
}

double Interpreter::valueDht(const Block& block) {
    const std::string& type = block.type;
    const int number = pinNumber(block, "PIN");
    if (number < 0) {
        return 0;
    }
    modes_.erase(number); // the firmware sets the pin of the sensor
    const int model = field(block, "MODEL") == "DHT22" ? 22 : 11;
    if (const auto measured = pins_.dht(number, model)) {
        dht_[number] = *measured; // a sensor that does not answer keeps its last values
        sensorMisses_[number] = 0;
    } else if (++sensorMisses_[number] == kDhtMissesBeforeHint) {
        deadSensors_.push_back({block.id, true, number, 0, model});
    }
    const auto& values = dht_[number];
    const Pin* found = board_.findPin(number);
    const std::string label = found != nullptr ? found->label : std::to_string(number);
    readings_[label + " (°C)"] = values.first;
    readings_[label + " (%)"] = values.second;
    return type == "sensors_humidity" ? values.second : values.first;
}

double Interpreter::valueMyCode(const Block& block) {
    const std::string& type = block.type;
    // The validator checked that the name is in the code before Live mode started.
    if (userCode_ == nullptr || userCode_->failed()) {
        return 0;
    }
    const std::string name = field(block, std::string(usercode::kNameField));
    return type == usercode::kGetBlock ? userCode_->get(name) : userCode_->call(name, userArguments(block));
}

double Interpreter::valueVariablesGet(const Block& block) {
    const auto found = variables_.find(field(block, "VARIABLE"));
    return found != variables_.end() ? found->second : 0;
}

double Interpreter::valueFunctionsParameter(const Block& block) {
    if (running_ == nullptr) {
        return 0;
    }
    // The innermost function being run; outside a function (refused by the validator): 0.
    for (auto frame = running_->frames.rbegin(); frame != running_->frames.rend(); ++frame) {
        if (frame->slot == kFunctionSlot) {
            const auto found = frame->arguments.find(field(block, "NAME"));
            return found != frame->arguments.end() ? found->second : 0;
        }
    }
    return 0;
}

HandledBlocks Interpreter::handledBlocks() {
    HandledBlocks handled;
    for (const auto& [type, handler] : statementHandlers()) {
        handled.statements.emplace(type);
    }
    for (const auto& [type, handler] : valueHandlers()) {
        handled.values.emplace(type);
    }
    return handled;
}

void Interpreter::run(Thread& thread, Clock now, int limit) {
    running_ = &thread;
    // Each turn runs one block; the turns that only leave a finished stack are not counted.
    for (int budget = kStepBudget; budget > 0; --budget) {
        if (thread.frames.empty()) {
            thread.done = true;
            thread.current.clear();
            return;
        }
        Frame& frame = thread.frames.back();
        if (frame.index >= frame.stack->size()) {
            const bool forever = frame.remaining < 0;
            if (!frame.owner.empty() && !forever) {
                --frame.remaining; // a counted loop: one turn done
            }
            if (!frame.owner.empty() && (forever || frame.remaining > 0)) {
                frame.index = 0;
                return; // a loop gives way at the end of each turn
            }
            thread.frames.pop_back();
            continue;
        }
        const Block& block = (*frame.stack)[frame.index];
        thread.current = block.id;
        if (limit-- <= 0) {
            return; // step by step: shown, run at the next click
        }
        ++frame.index; // before pushing frames: `frame` may move
        const auto& handlers = statementHandlers();
        if (const auto found = handlers.find(block.type); found != handlers.end()) {
            if (!(this->*found->second)(thread, block, now)) {
                return; // the script waits
            }
        }
    }
}

void Interpreter::enter(Thread& thread, const Block& block, const char* name, long turns, bool loop) {
    const auto stack = block.statements.find(name);
    static const Stack kEmpty;
    const Stack* inner = stack != block.statements.end() ? &stack->second : &kEmpty;
    if (inner->empty() && !loop) {
        return;
    }
    thread.frames.push_back({inner, 0, loop ? block.id : std::string(), block.id, name, turns, {}});
}

const std::map<std::string_view, Interpreter::StatementHandler, std::less<>>& Interpreter::statementHandlers() {
    static const std::map<std::string_view, StatementHandler, std::less<>> kHandlers = {
        {"pins_builtin_led", &Interpreter::runPinsBuiltinLed},
        {"pins_digital_write", &Interpreter::runPinsDigitalWrite},
        {"pins_set_mode", &Interpreter::runPinsSetMode},
        {"serial_print", &Interpreter::runSerialPrint},
        {"phone_send", &Interpreter::runPhoneSend},
        {"phone_module", &Interpreter::runPhoneModule},
        {"phone_wifi_password", &Interpreter::runPhoneWifiPassword},
        {"pins_analog_write", &Interpreter::runPinsAnalogWrite},
        {"control_wait", &Interpreter::runControlWait},
        {"lights_rgb_color", &Interpreter::runRgbLed},
        {"lights_rgb_mix", &Interpreter::runRgbLed},
        {"sound_play_tone", &Interpreter::runTone},
        {"sound_start_tone", &Interpreter::runTone},
        {"sound_stop", &Interpreter::runSoundStop},
        {"display_lcd_print", &Interpreter::runDisplayLcdPrint},
        {"display_lcd_clear", &Interpreter::runDisplayLcdClear},
        {"display_lcd16_print", &Interpreter::runLcd16},
        {"display_lcd16_clear", &Interpreter::runLcd16},
        {"display_oled_print", &Interpreter::runDisplayOledPrint},
        {"display_oled_clear", &Interpreter::runDisplayOledClear},
        {"lights_neopixel_fill", &Interpreter::runNeopixel},
        {"lights_neopixel_set", &Interpreter::runNeopixel},
        {"lights_matrix_show", &Interpreter::runMatrix},
        {"lights_matrix_dot", &Interpreter::runMatrix},
        {"motors_servo_write", &Interpreter::runMotorsServoWrite},
        {"motors_dc_run", &Interpreter::runDcMotor},
        {"motors_dc_stop", &Interpreter::runDcMotor},
        {"display_digits_show", &Interpreter::runDigits},
        {"display_digits_clear", &Interpreter::runDigits},
        {"motors_stepper_turn", &Interpreter::runMotorsStepperTurn},
        {"control_wait_until", &Interpreter::runControlWaitUntil},
        {"control_repeat", &Interpreter::runControlRepeat},
        {"control_forever", &Interpreter::runControlForever},
        {"control_if", &Interpreter::runControlIf},
        {"control_if_else", &Interpreter::runControlIfElse},
        {"functions_call", &Interpreter::runFunctionsCall},
        {usercode::kCallBlock, &Interpreter::runMyCode},
        {usercode::kSetBlock, &Interpreter::runMyCode},
        {"variables_set", &Interpreter::runVariable},
        {"variables_change", &Interpreter::runVariable},
    };
    return kHandlers;
}

bool Interpreter::runPinsBuiltinLed(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    if (board_.builtinLed >= 0) {
        if (auto it = modes_.find(board_.builtinLed); it == modes_.end() || it->second != PinMode::Output) {
            pins_.setMode(board_.builtinLed, PinMode::Output);
            modes_[board_.builtinLed] = PinMode::Output;
        }
        const bool lit = field(block, "STATE") != "OFF";
        pins_.digitalWrite(board_.builtinLed, board_.builtinLedActiveLow ? !lit : lit);
    }
    return true;
}

bool Interpreter::runPinsDigitalWrite(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    if (const int number = pin(block, "PIN", PinMode::Output); number >= 0) {
        pins_.digitalWrite(number, field(block, "STATE") != "LOW");
    }
    return true;
}

bool Interpreter::runPinsSetMode(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    if (const Pin* target = board_.findPin(field(block, "PIN")); target != nullptr) {
        const PinMode mode = field(block, "MODE") == "INPUT" ? PinMode::Input : PinMode::InputPullup;
        pins_.setMode(target->number, mode); // always: the block may remove the pull-up
        modes_[target->number] = mode;
    }
    return true;
}

bool Interpreter::runSerialPrint(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const auto input = block.inputs.find("VALUE");
    if (input != block.inputs.end() && input->second.block) {
        output_.push_back(formatValue(evaluate(*input->second.block)));
    } else {
        output_.push_back(input != block.inputs.end() ? input->second.value : field(block, "VALUE"));
    }
    return true;
}

bool Interpreter::runPhoneSend(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    pins_.phoneSend(text(block, "VALUE"));
    return true;
}

bool Interpreter::runPhoneModule(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const int rx = pinNumber(block, "RX_PIN");
    const int tx = pinNumber(block, "TX_PIN");
    if (rx >= 0 && tx >= 0) {
        pins_.phoneModule(rx, tx);
    }
    return true;
}

bool Interpreter::runPhoneWifiPassword(Thread& /*thread*/, const Block& /*block*/, Clock /*now*/) {
    // Nothing to do here: Live mode reads the password before it starts (projectBoardPassword).
    return true;
}

bool Interpreter::runPinsAnalogWrite(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const double value = number(block, "VALUE");
    if (const int number = pin(block, "PIN", PinMode::Output); number >= 0) {
        pins_.analogWrite(number, toInt(value, 0, 255));
    }
    return true;
}

bool Interpreter::runControlWait(Thread& thread, const Block& block, Clock now) {
    const double seconds = number(block, "SECONDS");
    thread.wakeAt = wakeAfter(now, seconds);
    return false;
}

bool Interpreter::runRgbLed(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const std::string& type = block.type;
    std::array<int, 3> levels = codegen::colourLevels(field(block, "COLOR"));
    if (type == "lights_rgb_mix") {
        const char* const names[] = {"RED", "GREEN", "BLUE"};
        for (std::size_t i = 0; i < levels.size(); ++i) {
            levels[i] = toInt(number(block, names[i]), 0, 255);
        }
    }
    const char* const pins[] = {"RED_PIN", "GREEN_PIN", "BLUE_PIN"};
    for (std::size_t i = 0; i < levels.size(); ++i) {
        if (const int number = pin(block, pins[i], PinMode::Output); number >= 0) {
            pins_.analogWrite(number, levels[i]);
        }
    }
    return true;
}

bool Interpreter::runTone(Thread& thread, const Block& block, Clock now) {
    const std::string& type = block.type;
    const double frequency = number(block, "FREQUENCY");
    const double seconds = type == "sound_play_tone" ? std::max(0.0, number(block, "SECONDS")) : 0;
    if (const int number = pinNumber(block, "PIN"); number >= 0) {
        modes_.erase(number); // tone() sets the pin, the firmware lets it go when the sound ends
        const int hertz = frequency < 31 ? 0 : toInt(frequency, 0, 65535);
        const int duration = toInt(seconds * 1000, 0, 3600000);
        if (type == "sound_play_tone" && duration == 0) {
            pins_.tone(number, 0, 0);
        } else {
            pins_.tone(number, hertz, duration); // the board stops the sound itself
        }
    }
    if (type == "sound_play_tone") {
        thread.wakeAt = wakeAfter(now, seconds);
        return false;
    }
    return true;
}

bool Interpreter::runSoundStop(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    if (const int number = pinNumber(block, "PIN"); number >= 0) {
        pins_.tone(number, 0, 0);
    }
    return true;
}

bool Interpreter::runDisplayLcdPrint(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    pins_.lcdLine(field(block, "LINE") == "2" ? 2 : 1, text(block, "TEXT"));
    return true;
}

bool Interpreter::runDisplayLcdClear(Thread& /*thread*/, const Block& /*block*/, Clock /*now*/) {
    pins_.lcdLine(0, {});
    return true;
}

bool Interpreter::runLcd16(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const std::string& type = block.type;
    std::array<int, 6> wiring{};
    bool wired = true;
    const char* const names[] = {"RS_PIN", "E_PIN", "D4_PIN", "D5_PIN", "D6_PIN", "D7_PIN"};
    for (std::size_t i = 0; i < wiring.size(); ++i) {
        wiring[i] = pinNumber(block, names[i]);
        wired = wired && wiring[i] >= 0;
        modes_.erase(wiring[i]); // the screen owns its pins
    }
    if (wired) {
        const bool clear = type == "display_lcd16_clear";
        pins_.lcd16Line(wiring, clear ? 0 : (field(block, "LINE") == "2" ? 2 : 1),
                        clear ? std::string() : text(block, "TEXT"));
    }
    return true;
}

bool Interpreter::runDisplayOledPrint(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const int line = toInt(parseNumber(field(block, "LINE")).value_or(1));
    pins_.oledLine(std::clamp(line, 1, 8), text(block, "TEXT"));
    return true;
}

bool Interpreter::runDisplayOledClear(Thread& /*thread*/, const Block& /*block*/, Clock /*now*/) {
    pins_.oledLine(0, {});
    return true;
}

bool Interpreter::runNeopixel(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const std::string& type = block.type;
    const auto count = toInt(number(block, "COUNT"), 1, 100);
    const int index = type == "lights_neopixel_set" ? toInt(number(block, "INDEX")) : 0;
    if (const int number = pinNumber(block, "PIN"); number >= 0) {
        modes_.erase(number);
        int& length = stripLengths_[number];
        length = std::max(length, count); // as in the sketch: the longest strip of this pin
        const auto rgb = codegen::colourLevels(field(block, "COLOR"));
        // Index 0 is "all" for the board: only for "fill"; "set pixel" 0 lights nothing, as in the sketch.
        const bool fill = type == "lights_neopixel_fill";
        if (fill || (index >= 1 && index <= length)) {
            pins_.pixels(number, length, index, rgb[0], rgb[1], rgb[2]);
        }
    }
    return true;
}

bool Interpreter::runMatrix(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const std::string& type = block.type;
    const int din = pin(block, "DIN_PIN", PinMode::Output);
    const int clk = pin(block, "CLK_PIN", PinMode::Output);
    const int cs = pin(block, "CS_PIN", PinMode::Output);
    if (din >= 0 && clk >= 0 && cs >= 0) {
        auto& rows = matrices_[std::to_string(din) + " " + std::to_string(clk) + " " + std::to_string(cs)];
        if (type == "lights_matrix_show") {
            rows = codegen::matrixImage(field(block, "IMAGE"));
            for (int row = 0; row < 8; ++row) {
                pins_.matrixRow(din, clk, cs, row + 1, rows[row]);
            }
        } else {
            const int column = toInt(number(block, "X"));
            const int row = toInt(number(block, "Y"));
            if (column >= 1 && column <= 8 && row >= 1 && row <= 8) {
                const unsigned int bit = 0x80U >> static_cast<unsigned int>(column - 1);
                const auto current = static_cast<unsigned int>(rows[row - 1]);
                rows[row - 1] = static_cast<int>(field(block, "STATE") == "OFF" ? (current & ~bit & 0xFFU) : (current | bit));
                pins_.matrixRow(din, clk, cs, row, rows[row - 1]);
            }
        }
    }
    return true;
}

bool Interpreter::runMotorsServoWrite(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const double angle = number(block, "ANGLE");
    if (const int number = pinNumber(block, "PIN"); number >= 0) {
        modes_.erase(number); // the servo owns the pin now
        pins_.servoWrite(number, toInt(angle, 0, 180));
    }
    return true;
}

bool Interpreter::runDcMotor(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const std::string& type = block.type;
    const bool run = type == "motors_dc_run";
    const double speed = run ? std::clamp(number(block, "SPEED"), 0.0, 100.0) : 0;
    const bool backward = field(block, "DIRECTION") == "BACKWARD";
    const int en = pin(block, "EN_PIN", PinMode::Output);
    const int in1 = pin(block, "IN1_PIN", PinMode::Output);
    const int in2 = pin(block, "IN2_PIN", PinMode::Output);
    if (en >= 0 && in1 >= 0 && in2 >= 0) {
        pins_.digitalWrite(in1, run && !backward);
        pins_.digitalWrite(in2, run && backward);
        pins_.analogWrite(en, toInt(speed * 2.55, 0, 255));
    }
    return true;
}

bool Interpreter::runDigits(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const std::string& type = block.type;
    const int clk = pinNumber(block, "CLK_PIN");
    const int dio = pinNumber(block, "DIO_PIN");
    if (clk >= 0 && dio >= 0) {
        modes_.erase(clk); // the display owns its pins
        modes_.erase(dio);
        pins_.digits(clk, dio,
                     type == "display_digits_clear" ? std::nullopt
                                                    : std::optional<long>(toLong(number(block, "VALUE"))));
    }
    return true;
}

bool Interpreter::runMotorsStepperTurn(Thread& thread, const Block& block, Clock now) {
    std::array<int, 4> coils{};
    bool wired = true;
    const char* names[] = {"IN1_PIN", "IN2_PIN", "IN3_PIN", "IN4_PIN"};
    for (std::size_t i = 0; i < coils.size(); ++i) {
        coils[i] = pinNumber(block, names[i]);
        wired = wired && coils[i] >= 0;
        if (coils[i] >= 0) {
            modes_[coils[i]] = PinMode::Output; // the firmware sets the coils itself
        }
    }
    if (wired) {
        const double degrees = number(block, "DEGREES");
        const long steps = toLong(degrees * static_cast<double>(kStepsPerTurn) / 360.0);
        const int rpm = toInt(std::round(number(block, "RPM"))); // round, as the sketch does
        pins_.stepper(coils, steps, rpm);
        // The sketch goes on once the motor has turned: so does the script (the time of
        // this step was taken before the board's answer, a wait after would be cut short).
        thread.wakeAt = now + stepperMoveTime(steps, rpm);
        return false;
    }
    return true;
}

bool Interpreter::runControlWaitUntil(Thread& thread, const Block& block, Clock /*now*/) {
    if (!condition(block, "CONDITION")) {
        --thread.frames.back().index; // check again at the next step
        return false;
    }
    return true;
}

bool Interpreter::runControlRepeat(Thread& thread, const Block& block, Clock /*now*/) {
    const long turns = toLong(std::trunc(number(block, "TIMES")));
    if (turns > 0) {
        enter(thread, block, "SUBSTACK", turns, true);
    }
    return true;
}

bool Interpreter::runControlForever(Thread& thread, const Block& block, Clock /*now*/) {
    enter(thread, block, "SUBSTACK", -1, true);
    return true;
}

bool Interpreter::runControlIf(Thread& thread, const Block& block, Clock /*now*/) {
    if (condition(block, "CONDITION")) {
        enter(thread, block, "SUBSTACK", 0, false);
    }
    return true;
}

bool Interpreter::runControlIfElse(Thread& thread, const Block& block, Clock /*now*/) {
    enter(thread, block, condition(block, "CONDITION") ? "SUBSTACK" : "SUBSTACK2", 0, false);
    return true;
}

bool Interpreter::runFunctionsCall(Thread& thread, const Block& block, Clock /*now*/) {
    const std::string id = field(block, "FUNCTION");
    for (const project::Script& script : project_.scripts) {
        if (!script.blocks.empty() && script.blocks.front().type == kDefine &&
            field(script.blocks.front(), "FUNCTION") == id) {
            // Like the mouth of an if: the blocks of the function, then back after the call.
            // The validator refuses recursion; the limit only protects from a mistake.
            if (thread.frames.size() < kMaxFrames) {
                // The numbers of its inputs, worked out before entering it (ARG1 -> 1st input...).
                std::map<std::string, double> arguments;
                for (const project::Function& function : project_.functions) {
                    if (function.id != id) {
                        continue;
                    }
                    for (std::size_t i = 0; i < function.parameters.size() && i < project::kMaxFunctionParameters; ++i) {
                        arguments.emplace(function.parameters[i], number(block, "ARG" + std::to_string(i + 1)));
                    }
                }
                thread.frames.push_back(
                    {&script.blocks, 1, {}, script.blocks.front().id, kFunctionSlot, 0, std::move(arguments)});
            }
            break;
        }
    }
    return true;
}

bool Interpreter::runMyCode(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const std::string& type = block.type;
    if (userCode_ != nullptr && !userCode_->failed()) {
        const std::string name = field(block, std::string(usercode::kNameField));
        if (type == usercode::kSetBlock) {
            userCode_->set(name, number(block, "VALUE"));
        } else {
            (void)userCode_->call(name, userArguments(block));
        }
    }
    return true;
}

bool Interpreter::runVariable(Thread& /*thread*/, const Block& block, Clock /*now*/) {
    const std::string& type = block.type;
    const std::string id = field(block, "VARIABLE");
    if (auto found = variables_.find(id); found != variables_.end()) {
        const double value = number(block, "VALUE");
        found->second = type == "variables_set" ? value : found->second + value;
    }
    return true;
}


bool Interpreter::restore(Thread& thread, const std::vector<Frame>& old) {
    // Frames remember where their stack lives (parent block + mouth, or the script itself).
    std::vector<Frame> frames;
    for (const Frame& frame : old) {
        const Stack* stack = nullptr;
        if (frame.parent.empty()) {
            for (const project::Script& script : project_.scripts) {
                if (!script.blocks.empty() && script.blocks.front().id == thread.hat) {
                    stack = &script.blocks;
                }
            }
        } else {
            const Block* parent = nullptr;
            for (const project::Script& script : project_.scripts) {
                if (const Block* found = findIn(script.blocks, frame.parent)) {
                    parent = found;
                    break;
                }
            }
            if (frame.slot == kFunctionSlot) {
                for (const project::Script& script : project_.scripts) {
                    if (!script.blocks.empty() && script.blocks.front().id == frame.parent) {
                        stack = &script.blocks;
                    }
                }
            } else if (parent != nullptr) {
                if (const auto it = parent->statements.find(frame.slot); it != parent->statements.end()) {
                    stack = &it->second;
                }
            }
        }
        if (stack == nullptr) {
            return false;
        }
        Frame copy = frame;
        copy.stack = stack;
        copy.index = std::min(frame.index, stack->size());
        frames.push_back(copy);
    }
    thread.frames = std::move(frames);
    return true;
}

void Interpreter::update(project::Project project) {
    // Old frames point into the old project: keep it alive until they are converted.
    std::vector<Thread> old = std::move(threads_);
    project::Project previous = std::move(project_);
    project_ = std::move(project);
    // The values of the variables that stay are kept; the ones the blocks no longer declare leave the panel.
    std::map<std::string, double> kept;
    for (const project::Variable& variable : project_.variables) {
        const auto known = variables_.find(variable.id);
        kept.emplace(variable.id, known != variables_.end() ? known->second : variable.initialValue);
    }
    variables_ = std::move(kept);
    readUserDeclarations();
    start(); // one fresh thread per hat
    for (Thread& thread : threads_) {
        const auto before = std::find_if(old.begin(), old.end(), [&](const Thread& t) { return t.hat == thread.hat; });
        if (before == old.end()) {
            continue;
        }
        Thread restored = *before;
        if (restore(restored, before->frames)) {
            thread = std::move(restored);
        }
    }
    (void)previous;
}

// --- Session -----------------------------------------------------------------------------

Session::Session(project::Project project, const Board& board, std::string port, Language language, Opener opener,
                 Flasher flasher, bool mayUploadFirmware, bool mayChangeBoardPassword)
    : board_(board), port_(std::move(port)), language_(language), opener_(std::move(opener)),
      flasher_(std::move(flasher)), mayUploadFirmware_(mayUploadFirmware),
      mayChangeBoardPassword_(mayChangeBoardPassword) {
    snapshot_.message = tr("live.connecting", language_, {{"port", port_}});
    thread_ = std::thread([this, project = std::move(project)]() mutable { runGuarded(std::move(project)); });
}

Session::~Session() {
    stop();
    if (thread_.joinable()) {
        thread_.join();
    }
}

namespace {
/// True when the "My code" of an edit is not the one the Live module was loaded from. Only Python and
/// JavaScript have a module: a C++ "My code" is refused for Live, and changes nothing here.
bool codeChanged(const std::optional<project::UserCode>& loaded, const std::optional<project::UserCode>& edited) {
    const auto scripted = [](const std::optional<project::UserCode>& code) {
        return code && script::isScript(code->language);
    };
    if (!scripted(loaded) && !scripted(edited)) {
        return false;
    }
    if (!loaded || !edited || scripted(loaded) != scripted(edited)) {
        return true;
    }
    return loaded->language != edited->language || loaded->code != edited->code;
}
} // namespace

// A sensor that stops answering during the session: the same hint as the wiring check, added to the
// ones of the start (audit #292).
void Session::addDeadSensorHints(const std::vector<Interpreter::DeadSensor>& dead) {
    if (dead.empty()) {
        return;
    }
    const auto label = [this](int number) {
        const Pin* pin = board_.findPin(number);
        return pin != nullptr ? pin->label : std::to_string(number);
    };
    const std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& sensor : dead) {
        WiringHint hint;
        hint.blockIds = {sensor.blockId};
        hint.message = sensor.dht ? tr("live.wiring_dht", language_,
                                       {{"pin", label(sensor.pin)}, {"model", sensor.model == 22 ? "DHT22" : "DHT11"}})
                                  : tr("live.wiring_no_echo", language_,
                                       {{"trig", label(sensor.trig)}, {"echo", label(sensor.pin)}});
        // An edit that rebuilds the interpreter counts the misses again: the same hint is not repeated.
        const bool known = std::any_of(snapshot_.wiring.begin(), snapshot_.wiring.end(), [&](const WiringHint& old) {
            return old.blockIds == hint.blockIds && old.message == hint.message;
        });
        if (!known) {
            snapshot_.wiring.push_back(std::move(hint));
        }
    }
}

std::optional<Session::StartRefusal> Session::startRefusal(const project::Project& project) const {
    if (project.language == project::ProgramLanguage::Cpp) {
        return StartRefusal{tr("text.live_cpp", language_), {}};
    }
    const bool scripted = script::isScript(project.language);
    // "My code" in C++ is compiled for the board: the Live mode cannot run it.
    if (!scripted && project.userCode && project.userCode->language == project::ProgramLanguage::Cpp &&
        usercode::usesUserCode(project)) {
        return StartRefusal{tr("text.usercode_upload_only", language_), {}};
    }
    // The blocks are checked first, as for an upload (a typed program is checked as it runs).
    if (!scripted) {
        StartRefusal refused;
        for (const auto& issue : validation::validate(project, BlockCatalog::builtin(), &board_, language_)) {
            if (issue.severity == validation::Severity::Error) {
                if (refused.message.empty()) {
                    refused.message = validation::describe(issue, language_);
                }
                if (!issue.blockId.empty() &&
                    std::find(refused.blocks.begin(), refused.blocks.end(), issue.blockId) == refused.blocks.end()) {
                    refused.blocks.push_back(issue.blockId);
                }
            }
        }
        if (!refused.message.empty()) {
            return refused;
        }
    }

    // Over Bluetooth the computer takes the board's only Bluetooth connection: no room for the phone.
    if (!scripted && (network::bluetoothAddress(port_) || (network::isWireless(port_) && !network::wifiAddress(port_)))) {
        StartRefusal refused{tr("live.phone_bluetooth", language_), {}};
        for (const auto& script : project.scripts) {
            phoneBlocks(script.blocks, refused.blocks);
        }
        if (!refused.blocks.empty()) {
            return refused;
        }
    }

    // A password typed in the code (boardWifiPassword) is checked here: the validator sees the blocks only.
    if (board_.wifi) {
        if (const std::string password = projectBoardPassword(project);
            !password.empty() && !isBoardPassword(password)) {
            return StartRefusal{tr("live.board_password_code", language_), {}};
        }
    }
    return std::nullopt;
}

std::optional<Session::StartRefusal> Session::update(project::Project project) {
    // The same checks as at the start: a pin the board refuses or an empty slot is told, not dropped.
    // The editor keeps the older edit still waiting, if any: the last valid one wins.
    if (auto refused = startRefusal(project)) {
        return refused;
    }
    // A typed Python / JavaScript program runs once, from its start: nothing reads an edit of it (audit #290).
    if (script::isScript(project.language)) {
        return StartRefusal{tr("text.live_restart_script", language_), {}};
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    pending_ = std::move(project);
    return std::nullopt;
}

void Session::stop() {
    stopping_ = true;
    canceller_.cancel();
}

void Session::pause(bool paused) {
    paused_ = paused;
    if (!paused) {
        steps_ = 0;
    }
}

void Session::stepOnce() {
    if (paused_) {
        ++steps_;
    }
}

Session::Snapshot Session::snapshot() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

bool Session::active() const {
    const State state = snapshot().state;
    return state == State::Connecting || state == State::Flashing || state == State::Running;
}

void Session::set(State state, std::string message, std::string details) {
    const std::lock_guard<std::mutex> lock(mutex_);
    snapshot_.state = state;
    snapshot_.message = std::move(message);
    snapshot_.details = std::move(details);
    if (state != State::Running) {
        snapshot_.runningBlocks.clear();
    }
}

// An exception that leaves a thread ends the whole program (a regex limit in "My code", no memory
// left): the session fails with a message instead, and the editor stays open (audit #286).
void Session::runGuarded(project::Project project) {
    try {
        run(std::move(project));
    } catch (const std::exception& error) {
        set(State::Failed, tr("error.unknown", language_), error.what());
    } catch (...) {
        set(State::Failed, tr("error.unknown", language_));
    }
}

void Session::run(project::Project project) {
    if (const auto refused = startRefusal(project)) {
        set(State::Failed, refused->message);
        const std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.problemBlocks = refused->blocks;
        return;
    }
    const bool scripted = script::isScript(project.language);

    const auto fail = [this](const Error& error, const std::string& details = {}) {
        set(State::Failed, tr(errorMessageKey(error.code), language_), error.detail + (details.empty() ? "" : "\n" + details));
    };

    auto transport = opener_(port_);
    if (!transport.ok()) {
        fail(transport.error());
        return;
    }
    std::unique_ptr<serial::LineTransport> connection = std::move(transport).value();
    // No firmware yet answers within a few seconds: the reset by the port lasts 1 to 2 s. A slow
    // bootloader (Mega, some clones) gets a second chance before the firmware is considered missing.
    // Stop interrupts the waits; a broken link (unplugged) is an error, not a missing firmware.
    auto greeted = LiveLink(*connection).handshake(milliseconds(3500), &stopping_);
    if (!greeted.ok() && greeted.error().code == ErrorCode::BoardNotResponding && !stopping_) {
        greeted = LiveLink(*connection).handshake(milliseconds(4000), &stopping_);
    }
    if (!greeted.ok()) {
        if (!stopping_ && greeted.error().code != ErrorCode::BoardNotResponding) {
            fail(greeted.error());
            return;
        }
        if (stopping_) {
            set(State::Stopped, tr("live.stopped", language_));
            return;
        }
        // No Emboîte live firmware on the board yet: upload it, then connect again.
        connection.reset();
        if (!flasher_) {
            set(State::Failed, tr(network::bluetoothAddress(port_) ? "live.bluetooth_no_firmware" : "live.wifi_no_firmware",
                                  language_));
            return;
        }
        if (!mayUploadFirmware_) {
            // The board may hold the child's own program: replaced only once the user agrees (#181).
            set(State::NeedsFirmware, tr("live.needs_firmware", language_, {{"board", board_.name}}));
            return;
        }
        set(State::Flashing, tr("live.flashing", language_, {{"board", board_.name}}));
        std::string details;
        const auto flashed = flasher_(details, canceller_);
        if (stopping_) { // the upload was cancelled, or ended while Stop was asked
            set(State::Stopped, tr("live.stopped", language_));
            return;
        }
        if (!flashed.ok()) {
            fail(flashed.error(), details);
            return;
        }
        transport = opener_(port_);
        if (!transport.ok()) {
            fail(transport.error());
            return;
        }
        connection = std::move(transport).value();
        if (const auto ready = LiveLink(*connection).handshake(); !ready.ok()) {
            fail(ready.error());
            return;
        }
    }

    LiveLink link(*connection);
    link.setStop(&stopping_);
    // The board's own Wi-Fi network (audit #175). The project never changes the board's password on
    // its own: a password asked by the project is saved over USB only once the user agreed, and a
    // project without one leaves the password the board's owner chose. Over Wi-Fi and Bluetooth the
    // computer gives the password before any command.
    if (board_.wifi && !sim::isSimulated(port_)) {
        const std::string password = projectBoardPassword(project);
        bool accepted = false; // USB: nothing to unlock
        // A Bluetooth serial port that looks like USB is locked: it takes Z, never V (nothing is saved).
        if (!network::isWireless(port_) && !link.isLocked()) {
            if (password.empty()) {
                accepted = true;
            } else if (!mayChangeBoardPassword_) {
                set(State::NeedsPasswordConfirm, tr("live.password_confirm", language_));
                return;
            } else {
                auto taken = link.setBoardPassword(password);
                if (!taken.ok()) {
                    fail(taken.error());
                    return;
                }
                accepted = taken.value();
            }
        }
        if (!accepted) { // Wi-Fi and Bluetooth: the computer gives the password before any command
            if (auto unlocked = link.unlock(password.empty() ? std::string(kDefaultBoardPassword) : password);
                !unlocked.ok()) {
                fail(unlocked.error());
                return;
            }
        }
    }
    if (scripted) {
        runScript(project, link);
        return;
    }
    // The pins of an HC-05 / HC-06 module carry the link: the blocks must leave them alone.
    if (board_.bluetoothModule) {
        // The "Bluetooth module" block moves the link to its pins; otherwise it stays where it was saved.
        auto module = link.bluetoothModule();
        if (const auto wanted = modulePins(project, board_); wanted && module.ok()) {
            module = wanted;
        }
        if (module.ok() && module.value()) {
            const BluetoothModule& pins = *module.value();
            std::vector<std::string> blocks = blocksOnPins(project, board_, language_, {pins.rx, pins.tx});
            if (!blocks.empty()) {
                const auto label = [this](int number) {
                    const Pin* pin = board_.findPin(number);
                    return pin != nullptr ? pin->label : std::to_string(number);
                };
                link.reset();
                set(State::Failed, tr("live.module_pins", language_, {{"rx", label(pins.rx)}, {"tx", label(pins.tx)}}));
                const std::lock_guard<std::mutex> lock(mutex_);
                snapshot_.problemBlocks = std::move(blocks);
                return;
            }
        }
    }
    // "My code" in Python or JavaScript: loaded once (its top-level statements run), then the
    // blocks call its functions.
    std::optional<Error> linkError;
    script::Host host = scriptHost(link, linkError);
    std::unique_ptr<script::Module> module;
    // Loads the module of the "My code" of `from`; false after telling why it could not (and closing the link).
    const auto loadModule = [&](const project::Project& from) {
        module.reset();
        if (!from.userCode || !script::isScript(from.userCode->language)) {
            return true;
        }
        std::optional<script::ScriptError> error;
        module = script::Module::load(from.userCode->language, from.userCode->code, host, language_, error);
        if (module) {
            return true;
        }
        link.reset();
        if (linkError) {
            fail(*linkError);
        } else if (error) {
            failScript(*error, "user");
        } else {
            set(State::Stopped, tr("live.stopped", language_));
        }
        return false;
    };
    if (!loadModule(project)) {
        return;
    }
    // The "My code" the module was loaded from: an edit that changes it loads the module again (audit #290).
    std::optional<project::UserCode> loadedCode = project.userCode;
    // Wiring check: the inputs of the blocks are read once before they start.
    {
        set(State::Connecting, tr("live.wiring_checking", language_));
        auto hints = checkWiring(project, BlockCatalog::builtin(), board_, link, language_, milliseconds(800), &stopping_);
        if (const auto error = link.takeError()) {
            fail(*error);
            return;
        }
        const std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.wiring = std::move(hints);
    }
    auto interpreter =
        std::make_unique<Interpreter>(std::move(project), BlockCatalog::builtin(), board_, link, module.get());
    (void)link.takeRefusal(); // a refusal of the wiring check or the handshake belongs to no block
    set(State::Running, tr("live.running", language_));
    const auto start = std::chrono::steady_clock::now();
    bool refusalShown = false;
    while (!stopping_) {
        {
            std::optional<project::Project> next;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                next.swap(pending_);
            }
            if (next) {
                if (codeChanged(loadedCode, next->userCode)) {
                    // A changed "My code": the module is loaded again, and the blocks start over with it.
                    interpreter.reset(); // it points to the module
                    if (!loadModule(*next)) {
                        return;
                    }
                    loadedCode = next->userCode;
                    interpreter = std::make_unique<Interpreter>(std::move(*next), BlockCatalog::builtin(), board_, link,
                                                                module.get());
                    (void)link.takeRefusal();
                } else {
                    interpreter->update(std::move(*next));
                }
                if (refusalShown) { // the blocks changed: the refusal is told again if it still happens
                    refusalShown = false;
                    set(State::Running, tr("live.running", language_));
                }
            }
        }
        interpreter->setPaused(paused_);
        for (int steps = steps_.exchange(0); steps > 0; --steps) {
            interpreter->stepOnce();
        }
        interpreter->step(std::chrono::duration_cast<milliseconds>(std::chrono::steady_clock::now() - start));
        addDeadSensorHints(interpreter->takeDeadSensors());
        if (const auto error = linkError ? linkError : link.takeError()) {
            fail(*error);
            return;
        }
        if (const auto refused = link.takeRefusal()) {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (snapshot_.state == State::Running) {
                snapshot_.message = tr("live.refused", language_, {{"command", *refused}});
                refusalShown = true;
            }
        }
        if (module) {
            if (const auto error = module->takeError()) {
                link.reset();
                failScript(*error, "user");
                return;
            }
        }
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            snapshot_.runningBlocks = interpreter->runningBlocks();
            snapshot_.paused = interpreter->paused();
            snapshot_.variables = interpreter->variables();
            snapshot_.readings = interpreter->readings();
            for (std::string& line : interpreter->takeOutput()) {
                addOutput(std::move(line), false);
            }
        }
        if (interpreter->finished()) {
            // Finished, but still connected: an edit can start the blocks again.
            set(State::Finished, tr("live.finished", language_));
            // The board is asked now and then: a pulled cable or a lost link is noticed here, not
            // at the next edit, far from its cause (audit #292).
            constexpr milliseconds kProbeEvery{2000};
            constexpr milliseconds kProbeWait{1500};
            auto lastProbe = std::chrono::steady_clock::now();
            int missedProbes = 0; // one slow answer on a Bluetooth or Wi-Fi link is not a lost board
            while (!stopping_) {
                std::this_thread::sleep_for(milliseconds(20));
                {
                    const std::lock_guard<std::mutex> lock(mutex_);
                    if (pending_) {
                        break;
                    }
                }
                if (std::chrono::steady_clock::now() - lastProbe >= kProbeEvery) {
                    if (const auto alive = link.handshake(kProbeWait, &stopping_); alive.ok()) {
                        missedProbes = 0;
                    } else if (!stopping_ && ++missedProbes >= 2) {
                        fail(alive.error());
                        return;
                    }
                    lastProbe = std::chrono::steady_clock::now();
                }
            }
            if (stopping_) {
                break;
            }
            std::optional<project::Project> edited;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                edited = std::move(pending_);
                pending_.reset();
            }
            interpreter.reset(); // it points to the module
            if (codeChanged(loadedCode, edited->userCode) && !loadModule(*edited)) {
                return;
            }
            loadedCode = edited->userCode;
            interpreter = std::make_unique<Interpreter>(std::move(*edited), BlockCatalog::builtin(), board_, link,
                                                        module.get());
            (void)link.takeRefusal(); // an answer of an old block or of a probe is not about the new blocks
            refusalShown = false;
            set(State::Running, tr("live.running", language_));
            continue;
        }
        std::this_thread::sleep_for(milliseconds(10));
    }
    link.reset();
    if (snapshot().state != State::Finished) {
        set(State::Stopped, tr("live.stopped", language_));
    }
}

script::Host Session::scriptHost(LiveLink& link, std::optional<Error>& linkError) {
    script::Host host;
    host.pins = &link;
    host.board = &board_;
    host.stop = &stopping_;
    host.print = [this](const std::string& line) {
        const std::lock_guard<std::mutex> lock(mutex_);
        addOutput(line, false);
    };
    host.printError = [this](const std::string& line) {
        const std::lock_guard<std::mutex> lock(mutex_);
        addOutput(line, true);
    };
    host.reading = [this](const std::string& label, double value) {
        const std::lock_guard<std::mutex> lock(mutex_);
        snapshot_.readings[label] = value;
    };
    // A loop without delay stops too when the board is lost (audit #183). The error stays in the
    // link: the session takes it to show it, and every later request fails at once meanwhile.
    host.lost = [this, &link]() { return stopping_.load() || link.hasError(); };
    // Waits in short steps: Stop is felt at once, and an unplugged board stops the program.
    host.sleep = [this, &link, &linkError](milliseconds duration) {
        const auto end = std::chrono::steady_clock::now() + duration;
        do {
            if (auto error = link.takeError()) {
                linkError = std::move(error);
                stopping_ = true;
            }
            if (stopping_) {
                return false;
            }
            std::this_thread::sleep_for(std::min(milliseconds(10), duration));
        } while (std::chrono::steady_clock::now() < end);
        return true;
    };
    return host;
}

void Session::failScript(const script::ScriptError& error, const std::string& file) {
    const std::string message = (file.empty() ? std::string{} : tr("text.in_user_code", language_) + " ") +
                                script::describe(error, language_);
    set(State::Failed, message, error.details);
    const std::lock_guard<std::mutex> lock(mutex_);
    snapshot_.errorLine = error.line;
    snapshot_.errorFile = file;
    // On the error output too, with what the interpreter said: it stays there to read after the stop.
    addOutput(message, true);
    if (!error.details.empty() && error.details != message) {
        std::istringstream details(error.details);
        std::string line;
        while (std::getline(details, line)) {
            if (!line.empty()) {
                addOutput(line, true);
            }
        }
    }
}

void Session::addOutput(std::string text, bool error) {
    snapshot_.output.push_back({std::move(text), error});
    ++snapshot_.outputCount;
    if (snapshot_.output.size() > kOutputLines) {
        snapshot_.output.erase(snapshot_.output.begin(),
                               snapshot_.output.end() - static_cast<std::ptrdiff_t>(kOutputLines));
    }
}

void Session::runScript(const project::Project& project, LiveLink& link) {
    std::optional<Error> linkError;
    script::Host host = scriptHost(link, linkError);
    set(State::Running, tr("text.running", language_));
    const auto error = script::run(project.language, project.code, host, language_);
    if (!linkError) {
        linkError = link.takeError();
    }
    link.reset();
    if (linkError) {
        set(State::Failed, tr(errorMessageKey(linkError->code), language_), linkError->detail);
        return;
    }
    if (error) {
        failScript(*error, "");
        return;
    }
    if (stopping_) {
        set(State::Stopped, tr("live.stopped", language_));
        return;
    }
    // Finished: the board stays connected until Stop (as for the blocks).
    set(State::Finished, tr("text.finished", language_));
}

Session::Opener Session::serialOpener() {
    return [](const std::string& port) -> Result<std::unique_ptr<serial::LineTransport>> {
        auto opened = serial::SerialPort::open(port, kBaud);
        if (!opened.ok()) {
            return opened.error();
        }
        return std::unique_ptr<serial::LineTransport>(std::move(opened).value());
    };
}

Session::Opener Session::opener() {
    return [serial = serialOpener()](const std::string& port) -> Result<std::unique_ptr<serial::LineTransport>> {
        if (const auto address = network::wifiAddress(port)) {
            auto opened = network::SocketConnection::openTcp(*address, network::kLivePort, milliseconds(5000));
            if (!opened.ok()) {
                return opened.error();
            }
            return std::unique_ptr<serial::LineTransport>(std::move(opened).value());
        }
        if (const auto address = network::bluetoothAddress(port)) {
            auto opened = network::SocketConnection::openBluetooth(*address, milliseconds(10000));
            if (!opened.ok()) {
                return opened.error();
            }
            return std::unique_ptr<serial::LineTransport>(std::move(opened).value());
        }
        return serial(port);
    };
}

Session::Flasher Session::arduinoCliFlasher(const Board& board, std::string port, Language language) {
    return [&board, port = std::move(port), language](std::string& details, const process::Canceller& canceller) -> Status {
        const auto executable = toolchain::locateArduinoCli();
        if (executable.empty()) {
            return Error{ErrorCode::ProcessFailed, "arduino-cli not found"};
        }
        const toolchain::ArduinoCli cli(executable, toolchain::Directories::defaults(),
                                        [&canceller](const process::Command& command) {
                                            process::Command cancellable = command;
                                            cancellable.canceller = &canceller;
                                            return process::run(cancellable);
                                        });
        return uploadFirmware(cli, board, port, toolchain::userDataDirectory(), details, language);
    };
}

// --- firmware ----------------------------------------------------------------------------

std::string_view firmwareSource() {
    return resources::find("firmware/emboite_live/emboite_live.ino").value_or(std::string_view{});
}

namespace {
/// What the child reads about a failed step: the diagnosis in `language` (no network, port busy, ...),
/// then a blank line and the raw output of the tool for whoever helps (audit #293).
std::string explained(const toolchain::Diagnosis& diagnosis, Language language) {
    return toolchain::describe(diagnosis, language) + "\n\n" + diagnosis.technical;
}
} // namespace

Status uploadFirmware(const toolchain::ArduinoCli& cli, const Board& board, const std::string& port,
                      const std::filesystem::path& workDirectory, std::string& details, Language language) {
    const std::filesystem::path sketch = workDirectory / "sketches" / "emboite_live";
    std::error_code error;
    std::filesystem::create_directories(sketch, error);
    {
        std::ofstream file(sketch / "emboite_live.ino", std::ios::binary | std::ios::trunc);
        file << firmwareSource();
        if (!file) {
            return Error{ErrorCode::WriteFailed, sketch.u8string()};
        }
    }
    if (auto installed = toolchain::isPlatformReady(cli, board.platform); installed.ok() && !installed.value()) {
        auto outcome = toolchain::installPackageOf(cli, board);
        if (!outcome.ok()) {
            return outcome.error();
        }
        // The install ran but failed (no network, disk full): say so, not "does not compile" (#293).
        if (const auto diagnosis = toolchain::diagnoseInstall(outcome.value());
            diagnosis.problem != toolchain::Problem::None) {
            details = explained(diagnosis, language);
            return Error{ErrorCode::ProcessFailed, "the board tools of the live firmware cannot be installed"};
        }
    }
    if (auto missing = toolchain::missingLibraries(cli, toolchain::requiredLibraries(firmwareSource()), board.fqbn); !missing.ok()) {
        return missing.error();
    } else if (!missing.value().empty()) {
        auto outcome = cli.installLibraries(missing.value());
        if (!outcome.ok()) {
            return outcome.error();
        }
        if (const auto diagnosis = toolchain::diagnoseInstall(outcome.value());
            diagnosis.problem != toolchain::Problem::None) {
            details = explained(diagnosis, language);
            return Error{ErrorCode::ProcessFailed, "the libraries of the live firmware cannot be installed"};
        }
    }
    const std::filesystem::path build = workDirectory / "build" / ("emboite_live-" + board.id);
    auto compiled = cli.compile(sketch, board, build);
    if (!compiled.ok()) {
        return compiled.error();
    }
    if (const auto diagnosis = toolchain::diagnoseCompile(compiled.value());
        diagnosis.problem != toolchain::Problem::None) {
        details = explained(diagnosis, language);
        if (diagnosis.problem == toolchain::Problem::ToolWrongProcessor) {
            return Error{ErrorCode::ToolCannotRun, "the compiler cannot run on this processor"};
        }
        return Error{ErrorCode::ProcessFailed, "the live firmware does not compile"};
    }
    auto uploaded = cli.upload(sketch, board, build, port);
    if (!uploaded.ok()) {
        return uploaded.error();
    }
    if (const auto diagnosis = toolchain::diagnoseUpload(uploaded.value(), port);
        diagnosis.problem != toolchain::Problem::None) {
        details = explained(diagnosis, language);
        // Another program holds the port (#298): say so rather than a generic port failure.
        const ErrorCode code =
            diagnosis.problem == toolchain::Problem::PortBusy ? ErrorCode::PortBusy : ErrorCode::PortFailed;
        return Error{code, ""}; // the diagnosis is in `details`: not repeated here
    }
    return success();
}

} // namespace emboite::live
