#include "s2a/validator.hpp"

#include "s2a/usercode.hpp"
#include "s2a/live.hpp"
#include "s2a/wiring.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <locale>
#include <map>
#include <set>
#include <sstream>

namespace s2a::validation {

namespace {

using project::Block;
using project::Stack;

bool isNumber(const std::string& text) {
    std::string trimmed;
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            trimmed += c == ',' ? '.' : c;
        }
    }
    if (trimmed.empty()) {
        return false;
    }
    std::istringstream stream(trimmed);
    stream.imbue(std::locale::classic());
    double value = 0;
    stream >> value;
    return !stream.fail() && stream.eof() && std::isfinite(value);
}

class Checker {
public:
    Checker(const project::Project& project, const BlockCatalog& catalog, const Board* board, Language language)
        : project_(project), catalog_(catalog), board_(board), language_(language) {}

    std::vector<Issue> run() {
        collectFunctions();
        sideBySide_ = countStartScripts() > 1;
        collectModules();
        collectPullUpPins();
        bool hasStart = false;
        for (const project::Script& script : project_.scripts) {
            if (script.blocks.empty()) {
                continue;
            }
            const Block& first = script.blocks.front();
            const BlockDefinition* definition = catalog_.find(first.type);
            if (definition == nullptr) {
                checkBlock(first); // a hat of a newer version: the script would vanish from the program (audit #300)
                continue;
            }
            if (definition->shape != BlockShape::Hat) {
                continue; // loose blocks are like comments: they do not run and are not checked
            }
            if (first.type == kDefine) {
                checkBlock(first);
                checkInputCount(first);
                const auto& defined = definitions_[functionOf(first)];
                if (!defined.empty() && defined.front() != &first) {
                    add(Rule::FunctionDefinedTwice, Severity::Error, first, {{"function", functionName(first)}});
                }
            } else {
                hasStart = true;
            }
            if (script.blocks.size() == 1) {
                add(Rule::EmptyScript, Severity::Warning, first, {});
            }
            currentFunction_ = first.type == kDefine ? functionOf(first) : std::string{};
            checkStack(script.blocks, 1);
            currentFunction_.clear();
        }
        checkSharedPins();
        if (!hasStart) {
            Issue issue;
            issue.rule = Rule::NoStartBlock;
            issue.severity = Severity::Error;
            issue.params = {{"block", name(catalog_.find("events_when_program_starts"))}};
            issues_.push_back(std::move(issue));
        }
        // Errors first, then in the order of the program.
        std::stable_sort(issues_.begin(), issues_.end(),
                         [](const Issue& a, const Issue& b) { return a.severity == Severity::Error && b.severity != Severity::Error; });
        return std::move(issues_);
    }

private:
    static constexpr std::string_view kDefine = "functions_define";
    static constexpr std::string_view kCall = "functions_call";
    static constexpr std::string_view kParameter = "functions_parameter";
    static constexpr std::string_view kModule = "phone_module";

    std::string functionOf(const Block& block) const {
        const auto field = block.fields.find("FUNCTION");
        return field != block.fields.end() ? field->second : std::string{};
    }

    std::string functionName(const Block& block) const {
        std::string id = functionOf(block);
        for (const project::Function& function : project_.functions) {
            if (function.id == id) {
                return function.name;
            }
        }
        return id;
    }

    /// Pins of the blocks that read a button (or a sensor) pulling the pin to GND: they need the
    /// internal pull-up resistor, which "set pin ... as input" (INPUT) takes away.
    void collectPullUpPins() {
        static const std::map<std::string_view, const char*> kReaders{
            {"sensors_button_pressed", "PIN"}, {"sensors_joystick_pressed", "SW_PIN"}, {"sensors_obstacle", "PIN"}};
        for (const project::Script& script : project_.scripts) {
            const BlockDefinition* first = script.blocks.empty() ? nullptr : catalog_.find(script.blocks.front().type);
            if (first == nullptr || first->shape != BlockShape::Hat) {
                continue;
            }
            project::forEachBlock(script.blocks, [&](const Block& block) {
                if (const auto reader = kReaders.find(block.type); reader != kReaders.end()) {
                    if (const int pin = pinOf(block, reader->second); pin >= 0) {
                        pullUpPins_.insert(pin);
                    }
                }
            });
        }
    }

    /// The "Bluetooth module" blocks of the scripts that run.
    void collectModules() {
        for (const project::Script& script : project_.scripts) {
            const BlockDefinition* first = script.blocks.empty() ? nullptr : catalog_.find(script.blocks.front().type);
            if (first == nullptr || first->shape != BlockShape::Hat) {
                continue;
            }
            project::forEachBlock(script.blocks, [&](const Block& block) {
                if (block.type == kModule) {
                    modules_.push_back(&block);
                }
            });
        }
    }

    /// The pin of a pin argument of `block` (its default when empty), -1 when the board has none.
    int pinOf(const Block& block, const std::string& name) const {
        const BlockDefinition* definition = catalog_.find(block.type);
        const BlockArg* arg = definition != nullptr ? definition->findArg(name) : nullptr;
        const auto field = block.fields.find(name);
        const std::string label =
            field != block.fields.end() && !field->second.empty() ? field->second : (arg != nullptr ? arg->defaultValue : "");
        const Pin* pin = board_ != nullptr ? board_->findPin(label) : nullptr;
        return pin != nullptr ? pin->number : -1;
    }

    /// Phone blocks: built-in Bluetooth (ESP32), or an HC-05 / HC-06 module on an Arduino board.
    void checkPhone(const Block& block) {
        if (block.type == "phone_wifi_password") {
            const auto field = block.fields.find("PASSWORD");
            if (!board_->wifi) {
                add(Rule::NoWifi, Severity::Error, block, {{"board", board_->name}});
            } else if (field == block.fields.end() || !live::isBoardPassword(field->second)) {
                add(Rule::BoardPassword, Severity::Error, block, {});
            }
            return;
        }
        if (block.type == kModule) {
            if (!board_->bluetoothModule) {
                add(board_->bluetooth ? Rule::ModuleNotNeeded : Rule::NoBluetooth, Severity::Error, block,
                    {{"board", board_->name}});
                return;
            }
            const int rx = pinOf(block, "RX_PIN");
            const int tx = pinOf(block, "TX_PIN");
            if (rx < 0 || tx < 0) {
                return; // reported as an invalid pin
            }
            if (const std::string problem = bluetoothModuleProblem(*board_, rx, tx); !problem.empty()) {
                add(Rule::ModulePins, Severity::Error, block, {{"problem", tr("module." + problem, language_)}});
            } else if (!modules_.empty() && modules_.front() != &block &&
                       (pinOf(*modules_.front(), "RX_PIN") != rx || pinOf(*modules_.front(), "TX_PIN") != tx)) {
                add(Rule::ModuleTwice, Severity::Error, block, {});
            }
            return;
        }
        if (!board_->bluetooth && !board_->bluetoothModule) {
            add(Rule::NoBluetooth, Severity::Error, block, {{"board", board_->name}});
        } else if (!board_->bluetooth && modules_.empty()) {
            add(Rule::ModuleMissing, Severity::Error, block, {{"board", board_->name}});
        }
    }

    /// "define" scripts by function, and the functions each function calls.
    void collectFunctions() {
        for (const project::Script& script : project_.scripts) {
            if (script.blocks.empty() || script.blocks.front().type != kDefine) {
                continue;
            }
            const std::string id = functionOf(script.blocks.front());
            definitions_[id].push_back(&script.blocks.front());
            project::forEachBlock(script.blocks, [&](const Block& block) {
                if (block.type == kCall) {
                    calls_[id].insert(functionOf(block));
                }
            });
        }
    }

    /// True when running `from` may run `target` again.
    bool reaches(const std::string& from, const std::string& target) const {
        std::set<std::string> seen;
        std::vector<std::string> pending{from};
        while (!pending.empty()) {
            const std::string current = pending.back();
            pending.pop_back();
            if (current == target) {
                return true;
            }
            if (!seen.insert(current).second) {
                continue;
            }
            if (const auto found = calls_.find(current); found != calls_.end()) {
                pending.insert(pending.end(), found->second.begin(), found->second.end());
            }
        }
        return false;
    }

    void checkCall(const Block& block) {
        const std::string id = functionOf(block);
        if (definitions_.count(id) == 0) {
            add(Rule::FunctionNotDefined, Severity::Error, block, {{"function", functionName(block)}});
            return;
        }
        if (!currentFunction_.empty() && reaches(id, currentFunction_)) {
            add(Rule::RecursiveFunction, Severity::Error, block, {{"function", functionName(block)}});
            return;
        }
        // Side by side, every call writes the function's blocks out again (the code generator
        // inlines it so that its waits let the other scripts run): checked once, where a script
        // that runs makes the outermost call.
        // The whole program counts: every outermost call adds what it writes out, and the call that
        // goes past the limit is the one reported. Approximate: braces and the globals holding the
        // inputs are not counted, the limit leaves room for them.
        if (sideBySide_ && currentFunction_.empty() && !tooBigReported_) {
            writtenSoFar_ = std::min(writtenSoFar_ + writtenOut(id), kMaxWrittenOut + 1);
            if (writtenSoFar_ > kMaxWrittenOut) {
                tooBigReported_ = true;
                add(Rule::FunctionTooBig, Severity::Error, block, {{"function", functionName(block)}});
            }
        }
    }

    /// Number of scripts that start on their own (hats other than "define"), as the code generator
    /// counts them: more than one and they run side by side.
    std::size_t countStartScripts() const {
        std::size_t count = 0;
        for (const project::Script& script : project_.scripts) {
            if (script.blocks.empty() || script.blocks.front().type == kDefine) {
                continue;
            }
            const BlockDefinition* definition = catalog_.find(script.blocks.front().type);
            count += definition != nullptr && definition->shape == BlockShape::Hat ? 1 : 0;
        }
        return count;
    }

    /// Blocks a call of `id` writes out once every call inside is written out too, capped just
    /// above kMaxWrittenOut (no overflow). A recursive call counts as nothing (reported apart), and
    /// a total met through one is not remembered.
    std::size_t writtenOut(const std::string& id) {
        if (const auto known = writtenOut_.find(id); known != writtenOut_.end()) {
            return known->second;
        }
        const auto defined = definitions_.find(id);
        if (defined == definitions_.end() || defined->second.empty()) {
            return 0;
        }
        if (!expanding_.insert(id).second) {
            cycleSeen_ = true; // the totals being worked out are partial: not remembered
            return 0;
        }
        const bool outerCycle = cycleSeen_;
        cycleSeen_ = false;
        std::size_t total = 0;
        const project::Stack* stack = scriptOf(defined->second.front());
        if (stack != nullptr) {
            project::forEachBlock(*stack, [&](const Block& block) {
                if (&block == defined->second.front()) {
                    return; // the "define" hat itself
                }
                total = std::min(total + 1, kMaxWrittenOut + 1);
                if (block.type == kCall) {
                    total = std::min(total + writtenOut(functionOf(block)), kMaxWrittenOut + 1);
                }
            });
        }
        expanding_.erase(id);
        if (!cycleSeen_) {
            writtenOut_[id] = total;
        }
        cycleSeen_ = outerCycle || cycleSeen_;
        return total;
    }

    /// The stack whose first block is `hat`.
    const project::Stack* scriptOf(const Block* hat) const {
        for (const project::Script& script : project_.scripts) {
            if (!script.blocks.empty() && &script.blocks.front() == hat) {
                return &script.blocks;
            }
        }
        return nullptr;
    }

    void checkInputCount(const Block& define) {
        const std::string id = functionOf(define);
        for (const project::Function& function : project_.functions) {
            if (function.id == id && function.parameters.size() > project::kMaxFunctionParameters) {
                add(Rule::TooManyInputs, Severity::Error, define,
                    {{"function", function.name}, {"max", std::to_string(project::kMaxFunctionParameters)}});
            }
        }
    }

    /// Block text without its slots: "repeat %1 times %2" -> "repeat ... times".
    std::string name(const BlockDefinition* definition) const {
        if (definition == nullptr) {
            return "?";
        }
        const std::string& message = definition->message.get(language_);
        std::string result;
        for (std::size_t i = 0; i < message.size(); ++i) {
            if (message[i] == '%' && i + 1 < message.size() && std::isdigit(static_cast<unsigned char>(message[i + 1])) != 0) {
                while (i + 1 < message.size() && std::isdigit(static_cast<unsigned char>(message[i + 1])) != 0) {
                    ++i;
                }
                result += "...";
            } else {
                result += message[i];
            }
        }
        // Several slots in a row ("call ... ... ...") read as one; a line break as a space.
        for (std::size_t at = result.find("... ..."); at != std::string::npos; at = result.find("... ...")) {
            result.erase(at, 4);
        }
        std::replace(result.begin(), result.end(), '\n', ' ');
        // Drop a trailing "..." (C-block mouth) and spaces.
        while (!result.empty() && (result.back() == ' ')) {
            result.pop_back();
        }
        const std::string ellipsis = "...";
        if (result.size() >= ellipsis.size() && result.compare(result.size() - ellipsis.size(), ellipsis.size(), ellipsis) == 0) {
            result.erase(result.size() - ellipsis.size());
            while (!result.empty() && result.back() == ' ') {
                result.pop_back();
            }
        }
        return result;
    }

    void add(Rule rule, Severity severity, const Block& block, TranslationParams params) {
        Issue issue;
        issue.rule = rule;
        issue.severity = severity;
        issue.blockId = block.id;
        params.emplace_back("block", name(catalog_.find(block.type)));
        issue.params = std::move(params);
        issues_.push_back(std::move(issue));
    }

    void checkStack(const Stack& stack, std::size_t from) {
        bool afterTerminal = false;
        for (std::size_t i = from; i < stack.size(); ++i) {
            const Block& block = stack[i];
            if (afterTerminal) {
                add(Rule::BlocksAfterForever, Severity::Warning, block, {});
                return; // they never run: no need to check them
            }
            checkBlock(block);
            const BlockDefinition* definition = catalog_.find(block.type);
            afterTerminal = definition != nullptr && definition->terminal;
        }
    }

    std::string capabilityName(PinCapability capability) const {
        switch (capability) {
        case PinCapability::Digital:
            return tr("validation.capability_digital", language_);
        case PinCapability::Analog:
            return tr("validation.capability_analog", language_);
        case PinCapability::Pwm:
            return tr("validation.capability_pwm", language_);
        case PinCapability::Interrupt:
            return tr("validation.capability_interrupt", language_);
        }
        return {};
    }

    void checkPin(const Block& block, const BlockArg& arg) {
        if (board_ == nullptr) {
            return; // unknown board: reported by the build
        }
        const auto found = block.fields.find(arg.name);
        const std::string label = found != block.fields.end() && !found->second.empty() ? found->second : arg.defaultValue;
        const Pin* pin = board_->findPin(label);
        if (pin == nullptr) {
            add(Rule::InvalidPin, Severity::Error, block, {{"pin", label}, {"board", board_->name}});
        } else if (arg.pinCapability && !pin->has(*arg.pinCapability)) {
            std::string usable;
            for (const Pin* candidate : board_->pinsWith(*arg.pinCapability)) {
                usable += (usable.empty() ? "" : ", ") + candidate->label;
            }
            add(Rule::PinCapability, Severity::Error, block,
                {{"pin", label}, {"board", board_->name}, {"capability", capabilityName(*arg.pinCapability)}, {"pins", usable}});
        } else {
            checkSpecialPin(block, *pin);
        }
    }

    /// Pins that work, but disturb the board (audit #300): warnings, the program can still be sent.
    void checkSpecialPin(const Block& block, const Pin& pin) {
        if (block.type == kModule) {
            return; // its own rule (ModulePins) already says which pins it can take
        }
        const auto has = [&](const std::vector<int>& pins) {
            return std::find(pins.begin(), pins.end(), pin.number) != pins.end();
        };
        const BlockDefinition* definition = catalog_.find(block.type);
        const bool output = definition != nullptr && definition->component == "output";
        Rule rule = Rule::Count;
        if (has(board_->usbSerialPins)) {
            rule = Rule::SerialPin;
        } else if (has(board_->strappingPins) && !(output && pin.number == board_->builtinLed)) {
            // Lighting the built-in LED is what its pin is for; a button or a sensor there is the risk.
            rule = Rule::StrappingPin;
        }
        // Once per pin: a LED switched on and off by ten blocks is one piece of advice.
        if (rule != Rule::Count && specialPins_.insert(pin.number).second) {
            add(rule, Severity::Warning, block, {{"pin", pin.label}, {"board", board_->name}});
        }
    }

    /// Two components on one pin, as the wiring view finds them (wiring::plan).
    void checkSharedPins() {
        if (board_ == nullptr || project_.language != project::ProgramLanguage::Blocks) {
            return;
        }
        for (const wiring::Warning& warning : wiring::plan(project_, catalog_, *board_, language_).warnings) {
            if (warning.kind != wiring::WarningKind::PinUsedTwice) {
                continue;
            }
            // The last block of the program on the pin: a block of the editor, not a "My code"
            // line (ids "code-..."), which the editor cannot show.
            const auto shown = std::find_if(warning.blockIds.rbegin(), warning.blockIds.rend(),
                                            [](const std::string& id) { return id.rfind("code-", 0) != 0; });
            Issue issue;
            issue.rule = Rule::PinUsedTwice;
            issue.severity = Severity::Warning;
            issue.blockId = shown != warning.blockIds.rend() ? *shown : std::string{};
            issue.params = warning.params;
            issues_.push_back(std::move(issue));
        }
    }

    void checkBlock(const Block& block) {
        const BlockDefinition* definition = catalog_.find(block.type);
        if (definition == nullptr) {
            Issue issue;
            issue.rule = Rule::UnknownBlock;
            issue.blockId = block.id;
            issue.params = {{"block", block.type}};
            issues_.push_back(std::move(issue));
            return;
        }
        if (board_ != nullptr && block.type.rfind("phone_", 0) == 0) {
            checkPhone(block);
        }
        if (board_ != nullptr && block.type == "pins_set_mode") {
            const auto mode = block.fields.find("MODE");
            if (const int pin = pinOf(block, "PIN");
                mode != block.fields.end() && mode->second == "INPUT" && pullUpPins_.count(pin) != 0) {
                const Pin* found = board_->findPin(pin);
                add(Rule::ButtonWithoutPullUp, Severity::Warning, block,
                    {{"pin", found != nullptr ? found->label : std::to_string(pin)}});
            }
        }
        for (const BlockArg& arg : definition->args) {
            switch (arg.kind) {
            case ArgKind::Number: {
                const auto input = block.inputs.find(arg.name);
                if (input == block.inputs.end()) {
                    break; // the default value is used
                }
                if (input->second.block) {
                    checkBlock(*input->second.block);
                } else if (!isNumber(input->second.value)) {
                    add(Rule::InvalidNumber, Severity::Error, block, {{"value", input->second.value}});
                }
                break;
            }
            case ArgKind::Text: {
                const auto input = block.inputs.find(arg.name);
                if (input != block.inputs.end() && input->second.block) {
                    checkBlock(*input->second.block);
                }
                break;
            }
            case ArgKind::Boolean: {
                const auto input = block.inputs.find(arg.name);
                if (input == block.inputs.end() || !input->second.block) {
                    add(Rule::MissingCondition, Severity::Error, block, {});
                } else {
                    checkBlock(*input->second.block);
                }
                break;
            }
            case ArgKind::Pin:
                checkPin(block, arg);
                break;
            case ArgKind::Variable: {
                const auto field = block.fields.find(arg.name);
                const bool known = field != block.fields.end() &&
                                   std::any_of(project_.variables.begin(), project_.variables.end(),
                                               [&field](const project::Variable& variable) { return variable.id == field->second; });
                if (!known) {
                    add(Rule::MissingVariable, Severity::Error, block, {});
                }
                break;
            }
            case ArgKind::Statement: {
                const auto stack = block.statements.find(arg.name);
                if (stack == block.statements.end() || stack->second.empty()) {
                    add(Rule::EmptyMouth, Severity::Warning, block, {});
                } else {
                    checkStack(stack->second, 0);
                }
                break;
            }
            case ArgKind::Function: {
                const std::string id = functionOf(block);
                const bool known = std::any_of(project_.functions.begin(), project_.functions.end(),
                                               [&id](const project::Function& function) { return function.id == id; });
                if (!known) {
                    add(Rule::MissingFunction, Severity::Error, block, {});
                } else if (block.type == kCall) {
                    checkCall(block);
                }
                break;
            }
            case ArgKind::Dropdown:
                break;
            case ArgKind::UserCode:
                checkUserCode(block, arg);
                break;
            case ArgKind::Label:
                if (block.type == kParameter) {
                    checkParameter(block, arg);
                }
                break;
            }
        }
    }

    /// An input block reads the number given by "call": only inside the function that has the input.
    void checkParameter(const Block& block, const BlockArg& arg) {
        const auto field = block.fields.find(arg.name);
        const std::string name = field != block.fields.end() ? field->second : std::string{};
        for (const project::Function& function : project_.functions) {
            if (function.id == currentFunction_ &&
                std::find(function.parameters.begin(), function.parameters.end(), name) != function.parameters.end()) {
                return;
            }
        }
        add(Rule::ParameterOutsideFunction, Severity::Error, block, {{"name", name}});
    }

    void checkUserCode(const Block& block, const BlockArg& arg) {
        const auto field = block.fields.find(arg.name);
        const std::string name = field != block.fields.end() ? field->second : std::string{};
        const bool function = block.type == usercode::kCallBlock || block.type == usercode::kValueBlock;
        const auto* found = usercode::find(declarations_, name,
                                           function ? usercode::Declaration::Kind::Function
                                                    : usercode::Declaration::Kind::Variable);
        if (found == nullptr) {
            add(Rule::UserCodeMissing, Severity::Error, block, {{"name", name}});
        } else if (block.type == usercode::kValueBlock && !found->returnsValue) {
            add(Rule::UserCodeNoValue, Severity::Error, block, {{"name", name}});
        } else if (block.type == usercode::kSetBlock && found->readOnly) {
            add(Rule::UserCodeReadOnly, Severity::Error, block, {{"name", name}});
        } else if (block.type == usercode::kSetBlock && found->changedByCode) {
            add(Rule::UserCodeOwned, Severity::Error, block, {{"name", name}});
        }
    }

    std::set<int> pullUpPins_; ///< Pins read as a button to GND (they need the pull-up).
    std::set<int> specialPins_; ///< USB serial and strapping pins already warned about.
    const project::Project& project_;
    const std::vector<usercode::Declaration> declarations_ = usercode::declarations(project_);
    const BlockCatalog& catalog_;
    const Board* board_;
    Language language_;
    std::vector<Issue> issues_;
    std::map<std::string, std::vector<const Block*>> definitions_; ///< Function id -> its "define" hats.
    std::vector<const Block*> modules_; ///< "Bluetooth module" blocks that run, in the order of the scripts.
    std::map<std::string, std::set<std::string>> calls_;          ///< Function id -> functions it calls.
    std::string currentFunction_;                                 ///< Function whose body is checked.
    /// Most blocks a call may write out when scripts run side by side (an AVR sketch of that size
    /// is already far past the board's memory).
    static constexpr std::size_t kMaxWrittenOut = 2000;
    bool sideBySide_ = false;                          ///< Several scripts start: functions are inlined.
    std::map<std::string, std::size_t> writtenOut_;    ///< Function id -> blocks a call writes out.
    std::set<std::string> expanding_;                  ///< Functions being counted (recursion guard).
    bool cycleSeen_ = false;          ///< A recursive call was met while counting (totals partial).
    std::size_t writtenSoFar_ = 0;    ///< Blocks written out by the outermost calls checked so far.
    bool tooBigReported_ = false;     ///< FunctionTooBig is reported once, at the call past the limit.
};

} // namespace

std::vector<Issue> validate(const project::Project& project, const BlockCatalog& catalog, const Board* board,
                            Language language) {
    return Checker(project, catalog, board, language).run();
}

std::vector<Issue> validate(const project::Project& project, Language language) {
    return validate(project, BlockCatalog::builtin(), BoardDatabase::builtin().find(project.boardId), language);
}

bool hasErrors(const std::vector<Issue>& issues) {
    return std::any_of(issues.begin(), issues.end(), [](const Issue& issue) { return issue.severity == Severity::Error; });
}

std::string_view ruleKey(Rule rule) noexcept {
    switch (rule) {
    case Rule::NoStartBlock:
        return "validation.no_start_block";
    case Rule::EmptyScript:
        return "validation.empty_script";
    case Rule::EmptyMouth:
        return "validation.empty_mouth";
    case Rule::BlocksAfterForever:
        return "validation.blocks_after_forever";
    case Rule::MissingCondition:
        return "validation.missing_condition";
    case Rule::InvalidNumber:
        return "validation.invalid_number";
    case Rule::InvalidPin:
        return "validation.invalid_pin";
    case Rule::PinCapability:
        return "validation.pin_capability";
    case Rule::MissingVariable:
        return "validation.missing_variable";
    case Rule::UnknownBlock:
        return "validation.unknown_block";
    case Rule::MissingFunction:
        return "validation.missing_function";
    case Rule::FunctionNotDefined:
        return "validation.function_not_defined";
    case Rule::FunctionDefinedTwice:
        return "validation.function_defined_twice";
    case Rule::RecursiveFunction:
        return "validation.recursive_function";
    case Rule::ParameterOutsideFunction:
        return "validation.parameter_outside_function";
    case Rule::ButtonWithoutPullUp:
        return "validation.button_without_pullup";
    case Rule::NoBluetooth:
        return "validation.no_bluetooth";
    case Rule::ModuleMissing:
        return "validation.module_missing";
    case Rule::ModuleNotNeeded:
        return "validation.module_not_needed";
    case Rule::ModulePins:
        return "validation.module_pins";
    case Rule::ModuleTwice:
        return "validation.module_twice";
    case Rule::UserCodeMissing:
        return "validation.usercode_missing";
    case Rule::UserCodeNoValue:
        return "validation.usercode_no_value";
    case Rule::UserCodeReadOnly:
        return "validation.usercode_read_only";
    case Rule::UserCodeOwned:
        return "validation.usercode_owned";
    case Rule::TooManyInputs:
        return "validation.too_many_inputs";
    case Rule::FunctionTooBig:
        return "validation.function_too_big";
    case Rule::NoWifi:
        return "validation.no_wifi";
    case Rule::BoardPassword:
        return "validation.board_password";
    case Rule::SerialPin:
        return "validation.serial_pin";
    case Rule::StrappingPin:
        return "validation.strapping_pin";
    case Rule::PinUsedTwice:
        return "validation.pin_used_twice";
    case Rule::Count:
        break;
    }
    return "validation.unknown_block";
}

std::string describe(const Issue& issue, Language language) {
    const std::string key(ruleKey(issue.rule));
    return tr(key, language, issue.params) + " " + tr(key + "_hint", language, issue.params);
}

} // namespace s2a::validation
