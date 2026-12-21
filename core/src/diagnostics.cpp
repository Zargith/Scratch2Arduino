#include "s2a/diagnostics.hpp"

#include <optional>
#include <charconv>
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>

namespace s2a::toolchain {

namespace {

bool contains(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

bool containsAny(std::string_view text, std::initializer_list<std::string_view> needles) {
    return std::any_of(needles.begin(), needles.end(), [&](std::string_view needle) { return contains(text, needle); });
}

/// True when one line of `text` contains one of `needles` and one of `context`.
bool lineContains(std::string_view text, std::initializer_list<std::string_view> needles,
                  std::initializer_list<std::string_view> context) {
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string_view line = text.substr(start, end - start);
        if (containsAny(line, needles) && containsAny(line, context)) {
            return true;
        }
        start = end + 1;
    }
    return false;
}

std::string allText(const CommandOutcome& outcome) {
    return outcome.error + "\n" + outcome.err + "\n" + outcome.out;
}

/// Problems shared by every command (downloads, timeouts, missing core).
Problem commonProblem(const CommandOutcome& outcome, std::string_view text) {
    if (outcome.timedOut) {
        return Problem::Timeout;
    }
    // macOS: "fork/exec .../avr-g++: bad CPU type in executable" (x86_64 tools without Rosetta on
    // an Apple chip). Linux: "exec format error" (x86_64 tools on an ARM computer).
    if (containsAny(text, {"bad CPU type in executable", "exec format error"})) {
        return Problem::ToolWrongProcessor;
    }
    // Windows: tool archives with deep folders do not fit in 260 characters when the user name is long.
    if (containsAny(text, {"filename or extension is too long", "path, file name, or both are too long",
                           "Path too long", "path too long", "File name too long", "file name too long"})) {
        return Problem::PathTooLong;
    }
    if (containsAny(text, {"platform not installed", "Platform '", "platform not found"}) &&
        containsAny(text, {"not installed", "not found"})) {
        return Problem::PlatformMissing;
    }
    // "Error downloading" / "Error updating index" name the operation, not the cause (a full
    // disk or a permission problem gives them too): only network causes count.
    if (containsAny(text, {"dial tcp", "no such host", "connection refused", "connection reset", "i/o timeout",
                           "network is unreachable", "TLS handshake timeout", "Temporary failure in name resolution",
                           "server misbehaving", "context deadline exceeded"})) {
        return Problem::NetworkUnavailable;
    }
    return Problem::None;
}

Diagnosis make(Problem problem, const CommandOutcome& outcome) {
    Diagnosis diagnosis;
    diagnosis.problem = problem;
    diagnosis.technical = allText(outcome);
    return diagnosis;
}

} // namespace

namespace {

// The explanations below read the compiler's words by hand, like parseCompilerLine: std::regex
// recursed once per character and overflowed the stack on long messages (audit #297).

bool startsWith(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

bool endsWith(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

/// GCC quotes names with ' (or with the UTF-8 quotes U+2018 and U+2019 when the locale allows it).
constexpr std::string_view kOpenQuote = "\xE2\x80\x98";
constexpr std::string_view kCloseQuote = "\xE2\x80\x99";

/// Where the text after an opening quote at `at` starts, or 0 when there is no quote there.
std::size_t openingQuote(std::string_view text, std::size_t at) {
    const std::string_view rest = text.substr(std::min(at, text.size()));
    if (startsWith(rest, "'")) {
        return at + 1;
    }
    return startsWith(rest, kOpenQuote) ? at + kOpenQuote.size() : 0;
}

/// Where the text after a closing quote at `at` starts, or 0 when there is no quote there.
std::size_t closingQuote(std::string_view text, std::size_t at) {
    const std::string_view rest = text.substr(std::min(at, text.size()));
    if (startsWith(rest, "'")) {
        return at + 1;
    }
    return startsWith(rest, kCloseQuote) ? at + kCloseQuote.size() : 0;
}

/// The first closing quote from `from` that `words` follow, or npos.
std::size_t closingQuoteBefore(std::string_view text, std::size_t from, std::string_view words) {
    std::size_t best = std::string_view::npos;
    for (const std::string_view quote : {std::string_view("'"), kCloseQuote}) {
        const std::string needle = std::string(quote) + std::string(words);
        const std::size_t at = text.find(needle, from);
        if (at != std::string_view::npos && (best == std::string_view::npos || at < best)) {
            best = at;
        }
    }
    return best;
}

bool isWordChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

/// "Servo.h: No such file or directory" -> "Servo": the library of a missing header.
std::optional<std::string> missingHeader(std::string_view text) {
    constexpr std::string_view kMissing = ": No such file or directory";
    if (!endsWith(text, kMissing)) {
        return std::nullopt;
    }
    std::string_view file = text.substr(0, text.size() - kMissing.size());
    if (endsWith(file, ".hpp")) {
        file.remove_suffix(4);
    } else if (endsWith(file, ".h")) {
        file.remove_suffix(2);
    } else {
        return std::nullopt;
    }
    const bool plain = !file.empty() && std::all_of(file.begin(), file.end(), [](char c) {
        return isWordChar(c) || c == '.' || c == '/' || c == '+' || c == '-';
    });
    return plain ? std::optional<std::string>(file) : std::nullopt;
}

/// A word ([A-Za-z0-9_]+) from `at`, or empty.
std::string_view wordAt(std::string_view text, std::size_t at) {
    std::size_t end = at;
    while (end < text.size() && isWordChar(text[end])) {
        ++end;
    }
    return text.substr(std::min(at, text.size()), end - std::min(at, end));
}

/// "'class Servo' has no member named 'writ'..." -> {"Servo", "writ"}.
std::optional<std::pair<std::string, std::string>> noMember(std::string_view text) {
    constexpr std::string_view kClass = "class ";
    constexpr std::string_view kNoMember = " has no member named ";
    std::size_t at = openingQuote(text, 0);
    if (at == 0 || !startsWith(text.substr(at), kClass)) {
        return std::nullopt;
    }
    at += kClass.size();
    const std::string_view object = wordAt(text, at);
    at = object.empty() ? 0 : closingQuote(text, at + object.size());
    if (at == 0 || !startsWith(text.substr(at), kNoMember)) {
        return std::nullopt;
    }
    at = openingQuote(text, at + kNoMember.size());
    const std::string_view name = at == 0 ? std::string_view{} : wordAt(text, at);
    if (name.empty() || closingQuote(text, at + name.size()) == 0) {
        return std::nullopt;
    }
    return std::make_pair(std::string(object), std::string(name));
}

/// "file:12:5: error: text" read by hand: std::regex recurses once per character in libstdc++
/// and MSVC, and a long compiler line overflowed a small thread stack (audit #178).
std::optional<CompilerMessage> parseCompilerLine(const std::string& line) {
    // The first marker of the line: the text after it may contain another one.
    static const char* const kKinds[] = {"fatal error", "error", "warning", "note"};
    std::size_t at = std::string::npos;
    std::string kind;
    for (const char* candidate : kKinds) {
        const std::size_t found = line.find(std::string(": ") + candidate + ": ");
        if (found < at) {
            at = found;
            kind = candidate;
        }
    }
    if (at != std::string::npos) {
        const std::string marker = ": " + kind + ": ";
        // Before the marker: "<file>:<line>:<column>".
        const std::size_t columnStart = at == 0 ? std::string::npos : line.rfind(':', at - 1);
        if (columnStart == std::string::npos || columnStart == 0) {
            return std::nullopt;
        }
        const std::size_t lineStart = line.rfind(':', columnStart - 1);
        if (lineStart == std::string::npos || lineStart == 0) {
            return std::nullopt;
        }
        const auto number = [&line](std::size_t from, std::size_t to, int& value) {
            if (from >= to) {
                return false;
            }
            const auto [last, failure] = std::from_chars(line.data() + from, line.data() + to, value);
            return failure == std::errc{} && last == line.data() + to;
        };
        int lineNumber = 0;
        int column = 0;
        if (!number(lineStart + 1, columnStart, lineNumber) || !number(columnStart + 1, at, column)) {
            return std::nullopt;
        }
        return CompilerMessage{line.substr(0, lineStart), lineNumber, column, kind, line.substr(at + marker.size())};
    }
    return std::nullopt;
}

} // namespace

std::vector<CompilerMessage> parseCompilerMessages(std::string_view output) {
    // /path/sketch.ino:12:5: error: 'pinMod' was not declared in this scope
    // C:\path\sketch.ino:12:5: fatal error: Servo.h: No such file or directory
    std::vector<CompilerMessage> messages;
    std::size_t start = 0;
    while (start < output.size()) {
        std::size_t end = output.find('\n', start);
        if (end == std::string_view::npos) {
            end = output.size();
        }
        std::string line(output.substr(start, end - start));
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (auto message = parseCompilerLine(line)) {
            messages.push_back(std::move(*message));
        }
        start = end + 1;
    }
    return messages;
}

Diagnosis diagnoseInstall(const CommandOutcome& outcome) {
    if (outcome.success) {
        return {};
    }
    const std::string text = allText(outcome);
    const Problem common = commonProblem(outcome, text);
    return make(common != Problem::None ? common : Problem::Unknown, outcome);
}

Diagnosis diagnoseCompile(const CompileOutcome& outcome) {
    if (outcome.success) {
        return {};
    }
    const std::string text = allText(outcome);
    if (const Problem common = commonProblem(outcome, text); common != Problem::None) {
        return make(common, outcome);
    }
    // Memory problems are reported by arduino-cli after a successful compilation.
    // ... or by the AVR linker when it overflows: "region `text' overflowed by 4096 bytes",
    // "section `.bss' is not within region `data'".
    if (containsAny(text, {"Sketch too big", "text section exceeds available space", "region `text' overflowed",
                           "will not fit in region `text'"})) {
        return make(Problem::SketchTooBig, outcome);
    }
    if (containsAny(text, {"Not enough memory", "data section exceeds available space", "region `data' overflowed",
                           "is not within region `data'", "will not fit in region `data'"})) {
        return make(Problem::NotEnoughMemory, outcome);
    }

    Diagnosis diagnosis = make(Problem::Unknown, outcome);
    auto messages = parseCompilerMessages(outcome.err);
    // fatal error: Servo.h: No such file or directory -> library "Servo" is missing.
    for (const auto& message : messages) {
        if (message.severity != "fatal error") {
            continue;
        }
        if (const auto library = missingHeader(message.text)) {
            diagnosis.problem = Problem::LibraryMissing;
            diagnosis.params = {{"library", *library}};
            diagnosis.messages = {message};
            return diagnosis;
        }
    }
    messages.erase(std::remove_if(messages.begin(), messages.end(),
                                  [](const CompilerMessage& message) {
                                      return message.severity != "error" && message.severity != "fatal error";
                                  }),
                   messages.end());
    if (!messages.empty()) {
        diagnosis.problem = Problem::CompilerError;
        diagnosis.params = {{"count", std::to_string(messages.size())}};
        diagnosis.messages = std::move(messages);
    }
    return diagnosis;
}

Diagnosis diagnoseUpload(const CommandOutcome& outcome, std::string_view port) {
    if (outcome.success) {
        return {};
    }
    const std::string text = allText(outcome);
    Problem problem = commonProblem(outcome, text);
    if (problem == Problem::None) {
        if (containsAny(text, {"Permission denied", "permission denied"})) {
            problem = Problem::PortPermissionDenied;
        } else if (containsAny(text, {"Device or resource busy", "Resource busy", "Access is denied",
                                      "Accès refusé", "port is busy", "port busy"})) {
            problem = Problem::PortBusy;
        } else if (containsAny(text, {"could not open port", "cannot open port", "unable to open port",
                                      "port not found", "Port not found", "no such port"}) ||
                   // A missing file is a missing port only when the line is about the port, not
                   // e.g. "avrdude: can't open input file sketch.ino.hex: No such file or directory".
                   lineContains(text, {"No such file or directory", "cannot find the file specified"},
                                {port.empty() ? std::string_view("\x01") : port, "ser_open", "serial port"})) {
            problem = Problem::PortNotFound;
        } else if (containsAny(text, {"not responding", "not in sync", "stk500_recv", "stk500v2_ReceiveMessage",
                                      "stk500v2_getsync", "attempt 10 of 10", "programmer is not responding"})) {
            problem = Problem::BoardNotResponding;
        } else {
            problem = Problem::Unknown;
        }
    }
    Diagnosis diagnosis = make(problem, outcome);
    diagnosis.params = {{"port", std::string(port)}};
    return diagnosis;
}

std::string_view problemMessageKey(Problem problem) noexcept {
    switch (problem) {
    case Problem::None:
        return "toolchain.none";
    case Problem::PlatformMissing:
        return "toolchain.platform_missing";
    case Problem::LibraryMissing:
        return "toolchain.library_missing";
    case Problem::CompilerError:
        return "toolchain.compiler_error";
    case Problem::SketchTooBig:
        return "toolchain.sketch_too_big";
    case Problem::NotEnoughMemory:
        return "toolchain.not_enough_memory";
    case Problem::PortNotFound:
        return "toolchain.port_not_found";
    case Problem::PortBusy:
        return "toolchain.port_busy";
    case Problem::PortPermissionDenied:
        return "toolchain.port_permission_denied";
    case Problem::BoardNotResponding:
        return "toolchain.board_not_responding";
    case Problem::NetworkUnavailable:
        return "toolchain.network_unavailable";
    case Problem::Timeout:
        return "toolchain.timeout";
    case Problem::ToolWrongProcessor:
#if defined(__APPLE__) && (defined(__aarch64__) || defined(__arm64__))
        return "toolchain.rosetta_missing";
#else
        return "toolchain.tool_wrong_cpu";
#endif
    case Problem::PathTooLong:
        return "toolchain.path_too_long";
    case Problem::Unknown:
        return "toolchain.unknown";
    }
    return "toolchain.unknown";
}

std::string explainCompilerMessage(const CompilerMessage& message, Language language) {
    const std::string_view text = message.text;
    // 'led' was not declared in this scope
    if (const std::size_t open = openingQuote(text, 0)) {
        const std::size_t at = closingQuoteBefore(text, open, " was not declared in this scope");
        if (at != std::string_view::npos && at > open) {
            return tr("text.unknown_name", language, {{"name", std::string(text.substr(open, at - open))}});
        }
    }
    // expected ';' before '}' token / expected '}' at end of input
    constexpr std::string_view kExpected = "expected ";
    if (startsWith(text, kExpected)) {
        if (const std::size_t open = openingQuote(text, kExpected.size()); open != 0 && open < text.size()) {
            const std::string symbol(1, text[open]);
            const std::size_t close = closingQuote(text, open + 1);
            const std::string_view rest = close != 0 ? text.substr(close) : std::string_view{};
            if (close != 0 && (startsWith(rest, " before") || startsWith(rest, " at end of input"))) {
                if (symbol == ";") {
                    return tr("text.missing_semicolon", language);
                }
                if (symbol == "}" || symbol == ")" || symbol == "]") {
                    return tr("text.missing_closing", language, {{"symbol", symbol}});
                }
            }
        }
    }
    // 'class Servo' has no member named 'writ'
    if (const auto member = noMember(text)) {
        return tr("text.unknown_member", language, {{"name", member->second}, {"object", member->first}});
    }
    return message.text;
}

std::string describe(const Diagnosis& diagnosis, Language language) {
    return tr(problemMessageKey(diagnosis.problem), language, diagnosis.params);
}

} // namespace s2a::toolchain
