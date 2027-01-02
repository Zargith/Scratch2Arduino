// Python mode: runs the program with pocketpy (https://github.com/pocketpy/pocketpy).
#include "emboite/script.hpp"

#include <charconv>
#include <pocketpy.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <limits>
#include <chrono>
#include <mutex>
#include <regex>
#include <string_view>
#include <vector>

// Limits added to pocketpy by core/third_party/emb_pocketpy.c (audit #178).
extern "C" {
bool emb_pocketpy_stopping(void);
bool emb_pocketpy_memory_exceeded(void);
void emb_pocketpy_reset_memory_limit(void);
std::uintptr_t emb_pocketpy_mark_stack_base(void);
void emb_pocketpy_restore_stack_base(std::uintptr_t previous);
}

namespace {

/// Stop flag of the running program, read by emb_pocketpy_clock() (another thread sets it).
std::atomic<const std::atomic<bool>*> stopFlag{nullptr};

} // namespace

/// pocketpy's clock (see core/third_party/emb_pocketpy.c): the real one, or the end of time when
/// the program must stop, which trips the watchdog at the next step of the interpreter.
extern "C" std::clock_t emb_pocketpy_clock(void) {
    if (emb_pocketpy_stopping()) {
        return std::numeric_limits<std::clock_t>::max();
    }
    return std::clock();
}

/// Stop pressed, or the program used too much memory (see core/third_party/emb_pocketpy.c).
extern "C" bool emb_pocketpy_stopping(void) {
    const std::atomic<bool>* stop = stopFlag.load();
    return (stop != nullptr && stop->load()) || emb_pocketpy_memory_exceeded();
}

namespace emboite::script::detail {

namespace {

constexpr const char* kFileName = "main.py";
/// Watchdog deadline, renewed at every call to the API: only Stop is meant to trip it, but a
/// program computing for an hour without touching the board ends too.
constexpr py_i64 kWatchdogMs = py_i64{3600} * 1000;

/// pocketpy has one interpreter per process: one Python program at a time.
std::timed_mutex& pythonMutex() {
    static std::timed_mutex mutex;
    return mutex;
}

/// How long Check waits for a Python program to free the interpreter (it may run for hours).
constexpr std::chrono::seconds kCheckWait{2};

/// While it lives, pocketpy's C calls may use kStackBudget bytes of stack below where it was made
/// (emb_pocketpy.c): deeper, they raise RecursionError instead of crashing the application.
class StackBase {
public:
    StackBase() : previous_(emb_pocketpy_mark_stack_base()) {}
    StackBase(const StackBase&) = delete;
    StackBase& operator=(const StackBase&) = delete;
    StackBase(StackBase&&) = delete;
    StackBase& operator=(StackBase&&) = delete;
    ~StackBase() { emb_pocketpy_restore_stack_base(previous_); }

private:
    std::uintptr_t previous_;
};

/// The running program's API and output (valid while pythonMutex() is held by run).
struct Running {
    Api* api = nullptr;
    std::string pending; ///< print() output not ended by a newline yet.
    bool stopped = false;
    Language language = Language::French;
};
Running* running = nullptr;

void initialize() {
    static std::once_flag once;
    std::call_once(once, [] { py_initialize(); });
}

/// Calls `body` and turns the API's C++ exceptions into Python ones.
template <typename Body> bool guarded(Body body) {
    try {
        py_watchdog_begin(kWatchdogMs);
        return body();
    } catch (const ApiError& error) {
        return py_exception(tp_ValueError, "%s", error.message.c_str());
    } catch (const Stopped&) {
        running->stopped = true;
        return py_exception(tp_KeyboardInterrupt, "stopped");
    }
}

/// A pin argument: a number (13), a label ("A0") or a constant (A0, LED_BUILTIN).
int pinArg(py_Ref arg) {
    if (py_istype(arg, tp_str)) {
        return running->api->pin(std::string(py_tostr(arg)));
    }
    if (py_istype(arg, tp_int)) {
        return running->api->pin(static_cast<long long>(py_toint(arg)));
    }
    if (py_istype(arg, tp_float)) {
        return running->api->pin(script::wholeNumber(py_tofloat(arg), -1));
    }
    throw ApiError{tr("text.pin_expected", running->language)};
}

double numberArg(py_Ref arg) {
    if (py_istype(arg, tp_bool)) {
        return py_tobool(arg) ? 1 : 0;
    }
    if (py_istype(arg, tp_int)) {
        return static_cast<double>(py_toint(arg));
    }
    if (py_istype(arg, tp_float)) {
        return py_tofloat(arg);
    }
    throw ApiError{tr("text.number_expected", running->language)};
}

bool argc(int count, int low, int high) {
    if (count < low || count > high) {
        throw ApiError{tr("text.argument_count", running->language)};
    }
    return true;
}

bool pinModeFn(int count, py_StackRef argv) {
    return guarded([&] {
        argc(count, 2, 2);
        running->api->pinMode(pinArg(py_arg(0)), static_cast<int>(script::wholeNumber(numberArg(py_arg(1)), 0)));
        py_newnone(py_retval());
        return true;
    });
}

bool digitalWriteFn(int count, py_StackRef argv) {
    return guarded([&] {
        argc(count, 2, 2);
        running->api->digitalWrite(pinArg(py_arg(0)), numberArg(py_arg(1)) != 0);
        py_newnone(py_retval());
        return true;
    });
}

bool digitalReadFn(int count, py_StackRef argv) {
    return guarded([&] {
        argc(count, 1, 1);
        py_newint(py_retval(), running->api->digitalRead(pinArg(py_arg(0))));
        return true;
    });
}

bool analogReadFn(int count, py_StackRef argv) {
    return guarded([&] {
        argc(count, 1, 1);
        py_newint(py_retval(), running->api->analogRead(pinArg(py_arg(0))));
        return true;
    });
}

bool analogWriteFn(int count, py_StackRef argv) {
    return guarded([&] {
        argc(count, 2, 2);
        running->api->analogWrite(pinArg(py_arg(0)), numberArg(py_arg(1)));
        py_newnone(py_retval());
        return true;
    });
}

bool delayFn(int count, py_StackRef argv) {
    return guarded([&] {
        argc(count, 1, 1);
        running->api->delay(numberArg(py_arg(0)));
        py_newnone(py_retval());
        return true;
    });
}

bool millisFn(int count, py_StackRef /*argv*/) {
    return guarded([&] {
        argc(count, 0, 0);
        py_newint(py_retval(), static_cast<py_i64>(running->api->millis()));
        return true;
    });
}

bool toneFn(int count, py_StackRef argv) {
    return guarded([&] {
        argc(count, 2, 3);
        running->api->tone(pinArg(py_arg(0)), numberArg(py_arg(1)), count > 2 ? numberArg(py_arg(2)) : 0);
        py_newnone(py_retval());
        return true;
    });
}

bool noToneFn(int count, py_StackRef argv) {
    return guarded([&] {
        argc(count, 1, 1);
        running->api->noTone(pinArg(py_arg(0)));
        py_newnone(py_retval());
        return true;
    });
}

/// boardWifiPassword("..."): read from the code when the Live mode starts (live.cpp), nothing to do here.
bool boardWifiPasswordFn(int count, py_StackRef /*argv*/) {
    return guarded([&] {
        argc(count, 1, 1);
        py_newnone(py_retval());
        return true;
    });
}

bool servoWriteFn(int count, py_StackRef argv) {
    return guarded([&] {
        argc(count, 2, 2);
        running->api->servoWrite(pinArg(py_arg(0)), numberArg(py_arg(1)));
        py_newnone(py_retval());
        return true;
    });
}

/// json.dumps/loads, pickle.dumps/loads and the pkpy watchdog, replaced (see prepare()).
bool unavailableFn(int /*count*/, py_StackRef /*argv*/) {
    return py_exception(tp_ValueError, "%s", tr("text.python_unavailable", running->language).c_str());
}

/// The native half of printError(): one line, already joined by the Python half (see prepare()).
bool errorLineFn(int count, py_StackRef argv) {
    return guarded([&] {
        argc(count, 1, 1);
        running->api->printError(py_tostr(py_arg(0)));
        py_newnone(py_retval());
        return true;
    });
}

/// print() of pocketpy writes pieces of text: complete lines go to the Live panel.
void printCallback(const char* text) {
    if (running == nullptr) {
        return;
    }
    running->pending += text;
    std::size_t newline = 0;
    while ((newline = running->pending.find('\n')) != std::string::npos) {
        running->api->print(running->pending.substr(0, newline));
        running->pending.erase(0, newline + 1);
    }
}

int noInput() {
    return -1; // input(): no keyboard for a program driving a board
}

void bindApi(py_Ref module, const Api& api) {
    py_bindfunc(module, "pinMode", pinModeFn);
    py_bindfunc(module, "digitalWrite", digitalWriteFn);
    py_bindfunc(module, "digitalRead", digitalReadFn);
    py_bindfunc(module, "analogRead", analogReadFn);
    py_bindfunc(module, "analogWrite", analogWriteFn);
    py_bindfunc(module, "delay", delayFn);
    py_bindfunc(module, "millis", millisFn);
    py_bindfunc(module, "tone", toneFn);
    py_bindfunc(module, "noTone", noToneFn);
    py_bindfunc(module, "servoWrite", servoWriteFn);
    py_bindfunc(module, "boardWifiPassword", boardWifiPasswordFn);
    py_bindfunc(module, "_emb_error_line", errorLineFn);
    for (const auto& [name, value] : api.constants()) {
        py_Ref slot = py_pushtmp();
        py_newint(slot, value);
        py_setdict(module, py_name(name.c_str()), slot);
        py_pop();
    }
}

/// The last 'line N' of the traceback that is in the user's program.
int lineOf(const std::string& traceback) {
    static const std::regex pattern(R"(File "main\.py", line (\d+))");
    int line = 0;
    for (auto it = std::sregex_iterator(traceback.begin(), traceback.end(), pattern); it != std::sregex_iterator();
         ++it) {
        const std::string digits = (*it)[1].str();
        (void)std::from_chars(digits.data(), digits.data() + digits.size(), line); // not std::stoi: it throws
    }
    return line;
}

/// The current exception, explained, then cleared.
ScriptError takeError(Language language) {
    ScriptError error;
    char* formatted = py_formatexc();
    if (formatted != nullptr) {
        error.details = formatted;
        py_free(formatted);
    }
    error.line = lineOf(error.details);
    // Last line: "NameError: name 'x' is not defined".
    std::string last = error.details;
    while (!last.empty() && (last.back() == '\n' || last.back() == '\r')) {
        last.pop_back();
    }
    if (const auto newline = last.rfind('\n'); newline != std::string::npos) {
        last = last.substr(newline + 1);
    }
    std::string type = last;
    std::string text;
    if (const auto colon = last.find(": "); colon != std::string::npos) {
        type = last.substr(0, colon);
        text = last.substr(colon + 2);
    }
    std::smatch match;
    static const std::regex undefined(R"(name '(.+)' is not defined)");
    if (type == "TimeoutError" && emb_pocketpy_memory_exceeded()) {
        error.message = tr("text.python_memory", language);
    } else if (type == "NameError" && std::regex_search(text, match, undefined)) {
        error.message = tr("text.unknown_name", language, {{"name", match[1].str()}});
    } else if (type == "IndentationError") {
        error.message = tr("text.python_indentation", language);
    } else if (type == "SyntaxError") {
        error.message = tr("text.python_syntax", language, {{"message", text}});
    } else if (type == "ZeroDivisionError") {
        error.message = tr("text.division_by_zero", language);
    } else if (type == "ValueError" && py_matchexc(tp_ValueError)) {
        error.message = text; // the API's own messages are already in the user's language
    } else {
        error.message = text.empty() ? type : type + " : " + text;
    }
    py_clearexc(nullptr);
    return error;
}

} // namespace

namespace {

/// Bracket levels plus operators chained without a comma, at most, in one statement: the compiler
/// recurses for each (100 to 200 bytes of stack); 5 000 crashed it on a 512 KB thread. 400 keeps
/// it far below the C stack budget, and far above what a program written by hand needs.
constexpr int kMaxNesting = 400;

bool isWordChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           static_cast<unsigned char>(c) >= 0x80;
}

/// Words that the compiler handles like operators.
bool isOperatorWord(std::string_view word) {
    static constexpr std::array<std::string_view, 9> kWords{"not", "and", "or", "if", "else", "lambda", "in", "is", "await"};
    for (const auto known : kWords) {
        if (word == known) {
            return true;
        }
    }
    return false;
}

/// Index after the string starting at `start` (a quote), counting the lines it spans.
std::size_t skipString(std::string_view code, std::size_t start, int& line) {
    const char quote = code[start];
    const auto tripleAt = [&](std::size_t at) {
        return at + 2 < code.size() && code[at] == quote && code[at + 1] == quote && code[at + 2] == quote;
    };
    const bool triple = tripleAt(start);
    std::size_t i = start + (triple ? 3 : 1);
    while (i < code.size()) {
        const char c = code[i];
        if (c == '\\') {
            if (i + 1 < code.size() && code[i + 1] == '\n') {
                ++line;
            }
            i += i + 2 < code.size() && code[i + 1] == '\r' && code[i + 2] == '\n' ? 1 : 2; // \ CR LF: LF next
            continue;
        }
        if (c == '\n') {
            ++line;
            if (!triple) {
                return i; // unterminated: the compiler reports it
            }
        }
        if (c == quote && (!triple || tripleAt(i))) {
            return i + (triple ? 3 : 1);
        }
        ++i;
    }
    return i;
}

/// Statements that can never be inside brackets: one starting a line while brackets are still
/// open means a bracket was forgotten. The compiler stops at that line and reports it.
bool startsAStatement(std::string_view code, std::size_t at) {
    while (at < code.size() && (code[at] == ' ' || code[at] == '\t')) {
        ++at;
    }
    static constexpr std::array<std::string_view, 8> kWords{"def", "class", "import", "return",
                                                            "while", "try", "with", "elif"};
    std::size_t end = at;
    while (end < code.size() && isWordChar(code[end])) {
        ++end;
    }
    const std::string_view word = code.substr(at, end - at);
    return std::find(kWords.begin(), kWords.end(), word) != kWords.end();
}

} // namespace

int pythonTooNestedLine(std::string_view code) {
    std::vector<int> chains{0}; // operators since the last comma, per open bracket
    int chained = 0;            // sum of chains
    int line = 1;
    const auto deeper = [&](int count) {
        chains.back() += count;
        chained += count;
        return static_cast<int>(chains.size()) - 1 + chained > kMaxNesting;
    };
    std::size_t i = 0;
    while (i < code.size()) {
        const char c = code[i];
        if (c == '\n') {
            ++line;
            if (chains.size() == 1) { // end of the statement
                chains[0] = 0;
                chained = 0;
            } else if (startsAStatement(code, i + 1)) {
                return 0; // a bracket left open: a syntax error the compiler reports there
            }
            ++i;
        } else if (c == '#') {
            while (i < code.size() && code[i] != '\n') {
                ++i;
            }
        } else if (c == '\'' || c == '"') {
            i = skipString(code, i, line);
        } else if (c == '\\' && i + 1 < code.size() && code[i + 1] == '\n') {
            ++line; // the statement goes on
            i += 2;
        } else if (c == '\\' && i + 2 < code.size() && code[i + 1] == '\r' && code[i + 2] == '\n') {
            ++line;
            i += 3;
        } else if (isWordChar(c)) {
            const std::size_t start = i;
            while (i < code.size() && isWordChar(code[i])) {
                ++i;
            }
            if (isOperatorWord(code.substr(start, i - start)) && deeper(1)) {
                return line;
            }
        } else if (c == '(' || c == '[' || c == '{') {
            chains.push_back(0); // one level more
            if (deeper(0)) {
                return line;
            }
            ++i;
        } else if (c == ')' || c == ']' || c == '}') {
            if (chains.size() > 1) {
                chained -= chains.back();
                chains.pop_back();
            }
            ++i;
        } else if (c == ',' || c == ';') {
            chained -= chains.back();
            chains.back() = 0;
            ++i;
        } else {
            const std::string_view operators = "+-*/%&|^~<>=!@.:";
            if (operators.find(c) != std::string_view::npos && deeper(1)) {
                return line;
            }
            ++i;
        }
    }
    return 0;
}

namespace {

/// The error for code nested too deeply, if it is.
std::optional<ScriptError> tooNested(const std::string& code, Language language) {
    const int line = pythonTooNestedLine(code);
    if (line == 0) {
        return std::nullopt;
    }
    return ScriptError{line, tr("text.python_too_nested", language),
                       "a statement is nested more than " + std::to_string(kMaxNesting) + " levels deep"};
}

} // namespace

std::optional<ScriptError> checkPython(const std::string& code, Language language) {
    std::unique_lock<std::timed_mutex> lock(pythonMutex(), std::defer_lock);
    if (!lock.try_lock_for(kCheckWait)) { // audit #182: Check used to wait until Live was stopped
        return ScriptError{0, tr("text.python_busy", language), "the Python interpreter is used by a running program"};
    }
    if (auto nested = tooNested(code, language)) {
        return nested;
    }
    const StackBase stack;
    initialize();
    py_resetvm();
    emb_pocketpy_reset_memory_limit();
    if (!py_compile(code.c_str(), kFileName, EXEC_MODE, false)) {
        return takeError(language);
    }
    return std::nullopt;
}

namespace {

/// A fresh interpreter with the Arduino API, its output going to `state` (pythonMutex() held).
py_GlobalRef prepare(Running& state, Api& api) {
    initialize();
    py_resetvm();
    emb_pocketpy_reset_memory_limit();
    running = &state;
    py_callbacks()->print = printCallback;
    py_callbacks()->getchr = noInput;
    py_GlobalRef main = py_getmodule("__main__");
    bindApi(main, api);
    bindApi(py_newmodule("arduino"), api);
    // printError(a, b): like print, on the error output of the Live panel.
    if (!py_exec("def printError(*values):\n    _emb_error_line(' '.join([str(v) for v in values]))\n", "<emboite>",
                 EXEC_MODE, nullptr)) {
        py_clearexc(nullptr);
    }
    // json and pickle recurse in C over nested data with no limit (audit #178): a list nested
    // 200 000 times crashed the application. Programs for the board do not need them.
    for (const char* name : {"json", "pickle"}) {
        py_GlobalRef module = py_getmodule(name);
        if (module != nullptr) {
            py_bindfunc(module, "dumps", unavailableFn);
            py_bindfunc(module, "loads", unavailableFn);
        }
    }
    // pkpy.watchdog_end() turned the Stop button off.
    if (py_GlobalRef pkpy = py_getmodule("pkpy"); pkpy != nullptr) {
        py_bindfunc(pkpy, "watchdog_begin", unavailableFn);
        py_bindfunc(pkpy, "watchdog_end", unavailableFn);
    }
    // time.sleep() waits like delay(): Stop must not wait for it to end.
    if (!py_exec("import time\ntime.sleep = lambda seconds: delay(seconds * 1000)\ndel time\n", "<emboite>", EXEC_MODE,
                 nullptr)) {
        py_clearexc(nullptr); // no time module: nothing to replace
    }
    stopFlag = api.stopFlag();
    py_watchdog_begin(kWatchdogMs);
    return main;
}

void release(Running& state, Api& api) {
    if (!state.pending.empty()) {
        api.print(state.pending);
        state.pending.clear();
    }
    running = nullptr;
    stopFlag = nullptr;
    py_watchdog_end();
}

/// A Python value as a number for the blocks (True is 1, None or text is 0).
double toNumber(py_Ref value) {
    if (py_istype(value, tp_bool)) {
        return py_tobool(value) ? 1 : 0;
    }
    if (py_istype(value, tp_int)) {
        return static_cast<double>(py_toint(value));
    }
    if (py_istype(value, tp_float)) {
        return py_tofloat(value);
    }
    return 0;
}

/// Whole numbers stay integers: range(n), list indexes and print() need them ("13", not "13.0").
void newNumber(py_Ref slot, double value) {
    if (std::abs(value) < 9e15 && value == std::floor(value)) {
        py_newint(slot, static_cast<py_i64>(value));
    } else {
        py_newfloat(slot, value);
    }
}

class PythonModule final : public Module {
public:
    PythonModule(std::unique_ptr<Api> api, Language language)
        : Module(std::move(api)), lock_(pythonMutex()), language_(language) {
        state_.api = api_.get();
        state_.language = language;
        const StackBase stack;
        main_ = prepare(state_, *api_);
    }
    PythonModule(const PythonModule&) = delete;
    PythonModule& operator=(const PythonModule&) = delete;
    PythonModule(PythonModule&&) = delete;
    PythonModule& operator=(PythonModule&&) = delete;
    ~PythonModule() override { release(state_, *api_); }

    /// Runs the top-level statements of the code.
    bool start(const std::string& code, std::optional<ScriptError>& error) {
        if (auto nested = detail::tooNested(code, language_)) {
            error = std::move(nested);
            return false;
        }
        const StackBase stack;
        if (py_exec(code.c_str(), kFileName, EXEC_MODE, nullptr)) {
            return true;
        }
        if (state_.stopped || api_->stopRequested()) {
            py_clearexc(nullptr);
            return false;
        }
        error = detail::takeError(language_);
        return false;
    }

    double call(const std::string& name, const std::vector<double>& arguments) override {
        if (failed()) {
            return 0;
        }
        py_ItemRef found = py_getdict(main_, py_name(name.c_str()));
        if (found == nullptr || !py_callable(found)) {
            fail({0, tr("validation.usercode_missing", language_, {{"name", name}}), {}});
            return 0;
        }
        const StackBase stack;
        py_watchdog_begin(kWatchdogMs);
        py_Ref function = py_pushtmp();
        py_assign(function, found);
        py_Ref first = nullptr;
        for (const double argument : arguments) {
            py_Ref slot = py_pushtmp();
            newNumber(slot, argument);
            if (first == nullptr) {
                first = slot;
            }
        }
        const bool ok = py_call(function, static_cast<int>(arguments.size()), first);
        py_shrink(static_cast<int>(arguments.size()) + 1);
        if (!ok) {
            failWithException();
            return 0;
        }
        return toNumber(py_retval());
    }

    double get(const std::string& name) override {
        py_ItemRef found = failed() ? nullptr : py_getdict(main_, py_name(name.c_str()));
        return found != nullptr ? toNumber(found) : 0;
    }

    void set(const std::string& name, double value) override {
        if (failed()) {
            return;
        }
        py_Ref slot = py_pushtmp();
        newNumber(slot, value);
        py_setdict(main_, py_name(name.c_str()), slot);
        py_pop();
    }

private:
    void failWithException() {
        if (state_.stopped || api_->stopRequested()) {
            py_clearexc(nullptr);
            return;
        }
        fail(detail::takeError(language_));
    }

    std::unique_lock<std::timed_mutex> lock_;
    Language language_;
    Running state_;
    py_GlobalRef main_ = nullptr;
};

} // namespace

std::unique_ptr<Module> loadPython(const std::string& code, std::unique_ptr<Api> api, Language language,
                                   std::optional<ScriptError>& error) {
    auto module = std::make_unique<PythonModule>(std::move(api), language);
    if (!module->start(code, error)) {
        return nullptr;
    }
    return module;
}

std::optional<ScriptError> runPython(const std::string& code, Api& api, Language language) {
    if (auto nested = tooNested(code, language)) {
        return nested;
    }
    const std::lock_guard<std::timed_mutex> lock(pythonMutex());
    const StackBase stack;
    Running state;
    state.api = &api;
    state.language = language;
    py_GlobalRef main = prepare(state, api);
    struct Reset {
        Running& state;
        Api& api;
        ~Reset() { release(state, api); }
    } reset{state, api};

    bool ok = py_exec(code.c_str(), kFileName, EXEC_MODE, nullptr);
    // Arduino style: setup() once, then loop() again and again.
    if (ok) {
        py_ItemRef setup = py_getdict(main, py_name("setup"));
        if (setup != nullptr && py_callable(setup)) {
            py_Ref function = py_pushtmp();
            py_assign(function, setup);
            ok = py_call(function, 0, nullptr);
            py_pop();
        }
        py_ItemRef loop = py_getdict(main, py_name("loop"));
        while (ok && loop != nullptr && py_callable(loop) && !api.stopRequested()) {
            py_watchdog_begin(kWatchdogMs);
            py_Ref function = py_pushtmp();
            py_assign(function, loop);
            ok = py_call(function, 0, nullptr);
            py_pop();
            loop = py_getdict(main, py_name("loop"));
        }
    }
    if (!state.pending.empty()) {
        api.print(state.pending);
        state.pending.clear();
    }
    if (ok) {
        return std::nullopt;
    }
    if (state.stopped || api.stopRequested()) {
        py_clearexc(nullptr);
        return std::nullopt;
    }
    return takeError(language);
}

} // namespace emboite::script::detail
