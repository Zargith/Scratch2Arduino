#include "emboite/usercode.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <set>
#include <sstream>
#include <string_view>
#include <vector>

namespace emboite::usercode {

namespace {

using project::ProgramLanguage;

std::string trim(std::string_view text) {
    const auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string_view::npos) {
        return {};
    }
    const auto end = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(begin, end - begin + 1));
}

/// Whitespace runs (newlines included) become one space.
std::string squeeze(std::string_view text) {
    std::string result;
    bool space = false;
    for (const char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) != 0) {
            space = true;
            continue;
        }
        if (space && !result.empty()) {
            result += ' ';
        }
        space = false;
        result += c;
    }
    return result;
}

/// Splits on top-level commas (not inside brackets).
std::vector<std::string> splitCommas(std::string_view text) {
    std::vector<std::string> parts;
    int depth = 0;
    std::string current;
    for (const char c : text) {
        if (c == '(' || c == '[' || c == '{') {
            ++depth;
        } else if (c == ')' || c == ']' || c == '}') {
            --depth;
        }
        if (c == ',' && depth == 0) {
            parts.push_back(trim(current));
            current.clear();
        } else {
            current += c;
        }
    }
    if (!trim(current).empty() || !parts.empty()) {
        parts.push_back(trim(current));
    }
    return parts;
}

/// C-like code (C++, JavaScript) with comments, strings and (C++) preprocessor lines blanked
/// out by spaces: line numbers and positions are kept.
std::string blankComments(std::string_view code, bool preprocessor, bool templates) {
    std::string out(code);
    std::size_t i = 0;
    bool lineStart = true;
    while (i < out.size()) {
        const char c = out[i];
        if (c == '\n') {
            lineStart = true;
            ++i;
            continue;
        }
        if (preprocessor && lineStart && c == '#') {
            while (i < out.size() && out[i] != '\n') {
                // A backslash at the end of a line continues the directive.
                if (out[i] == '\\' && i + 1 < out.size() && out[i + 1] == '\n') {
                    out[i] = ' ';
                    i += 2;
                    continue;
                }
                out[i++] = ' ';
            }
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c)) == 0) {
            lineStart = false;
        }
        if (c == '/' && i + 1 < out.size() && out[i + 1] == '/') {
            while (i < out.size() && out[i] != '\n') {
                out[i++] = ' ';
            }
            continue;
        }
        if (c == '/' && i + 1 < out.size() && out[i + 1] == '*') {
            out[i] = out[i + 1] = ' ';
            i += 2;
            while (i < out.size() && !(out[i] == '*' && i + 1 < out.size() && out[i + 1] == '/')) {
                if (out[i] != '\n') {
                    out[i] = ' ';
                }
                ++i;
            }
            if (i < out.size()) {
                out[i] = ' ';
                if (i + 1 < out.size()) {
                    out[i + 1] = ' ';
                }
                i += 2;
            }
            continue;
        }
        if (c == '"' || c == '\'' || (templates && c == '`')) {
            const char quote = c;
            ++i; // the quotes stay: "x = 'a'" is still an assignment
            while (i < out.size() && out[i] != quote) {
                if (out[i] == '\\' && i + 1 < out.size()) {
                    out[i++] = ' ';
                    if (out[i] != '\n') {
                        out[i] = ' ';
                    }
                    ++i;
                    continue;
                }
                if (out[i] == '\n') {
                    if (quote != '`') {
                        break; // unterminated string: it ends with its line
                    }
                    ++i;
                    continue;
                }
                out[i++] = ' ';
            }
            if (i < out.size() && out[i] == quote) {
                ++i;
            }
            continue;
        }
        ++i;
    }
    return out;
}

/// What the declaration regexes may read of a statement (audit #178): std::regex recurses once per
/// character it matches, so a long statement (a picture of 1 024 bytes in "My code") overflowed
/// the stack. Longer statements, even with their values cut, declare nothing usable.
constexpr std::size_t kMaxStatement = 2000;
/// Characters kept of a value: enough to see "lambda", "function" or "=>".
constexpr std::size_t kValueKept = 64;

bool isBracketOpen(char c) { return c == '(' || c == '[' || c == '{'; }
bool isBracketClose(char c) { return c == ')' || c == ']' || c == '}'; }
char closing(char open) { return open == '(' ? ')' : (open == '[' ? ']' : (open == '{' ? '}' : open)); }

/// A plain "=" (not "==", "!=", "<=", ">=", "=>", "+=").
bool isPlainEquals(std::string_view text, std::size_t at) {
    const char before = at > 0 ? text[at - 1] : ' ';
    const char after = at + 1 < text.size() ? text[at + 1] : ' ';
    return after != '=' && after != '>' && std::string_view("=!<>+-*/%&|^:").find(before) == std::string_view::npos;
}

/// `text` with each value given to a name at the top level ("x = ...") cut to its first
/// kValueKept characters, its brackets and quotes closed so that the commas still split it right.
std::string clipValues(std::string_view text) {
    std::string out;
    std::vector<char> open; // brackets and quote open in `text`
    std::vector<char> kept; // ... in the part of the value kept
    bool inValue = false;
    bool cut = false;
    std::size_t length = 0;
    // Adds `c` unless the value is already long enough; true when added.
    const auto emit = [&](char c) {
        if (!inValue) {
            out += c;
            return true;
        }
        if (length == 0 && (c == ' ' || c == '\t')) {
            return true; // spaces before the value are dropped: "x =    lambda: 1" stays a lambda
        }
        if (!cut && length < kValueKept) {
            out += c;
            ++length;
            return true;
        }
        cut = true;
        return false;
    };
    const auto finishValue = [&] {
        for (auto it = kept.rbegin(); cut && it != kept.rend(); ++it) {
            out += closing(*it);
        }
        inValue = false;
        cut = false;
        kept.clear();
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const bool quoted = !open.empty() && (open.back() == '"' || open.back() == '\'' || open.back() == '`');
        if (quoted) {
            if (c == '\\' && i + 1 < text.size()) {
                const char escaped = text[++i];
                if (inValue && !cut && length + 2 > kValueKept) {
                    cut = true; // never cut between "\" and what it escapes: the quote added would be escaped
                } else {
                    (void)emit(c);
                    (void)emit(escaped);
                }
            } else if (c == open.back()) {
                open.pop_back();
                if (emit(c) && inValue && !kept.empty()) {
                    kept.pop_back();
                }
            } else {
                (void)emit(c);
            }
        } else if (open.empty() && c == ',' && inValue) {
            finishValue();
            out += c;
        } else if (open.empty() && !inValue && c == '=' && isPlainEquals(text, i)) {
            out += c;
            inValue = true;
            length = 0;
        } else if (c == '"' || c == '\'' || c == '`' || isBracketOpen(c)) {
            open.push_back(c);
            if (emit(c) && inValue) {
                kept.push_back(c);
            }
        } else if (isBracketClose(c) && !open.empty()) {
            open.pop_back();
            if (emit(c) && inValue && !kept.empty()) {
                kept.pop_back();
            }
        } else {
            (void)emit(c);
        }
    }
    finishValue();
    return out;
}

/// "return" followed by a value in a JavaScript function body (by hand: a regex would recurse
/// over a long run of spaces).
bool returnsAValue(std::string_view body) {
    const auto isNameChar = [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
    };
    constexpr std::string_view kWord = "return";
    for (std::size_t at = body.find(kWord); at != std::string_view::npos; at = body.find(kWord, at + 1)) {
        std::size_t next = at + kWord.size();
        if ((at > 0 && isNameChar(body[at - 1])) || (next < body.size() && isNameChar(body[next]))) {
            continue; // part of another name ("returned")
        }
        while (next < body.size() && std::isspace(static_cast<unsigned char>(body[next])) != 0) {
            ++next;
        }
        if (next < body.size() && body[next] != ';' && body[next] != '}') {
            return true;
        }
    }
    return false;
}

struct Statement {
    std::string text; ///< Squeezed.
    int line = 0;
    bool block = false;  ///< Ended by '{' (its body follows).
    std::string body;    ///< Text inside the braces, for blocks.
};

/// Top-level statements of C-like code: ended by ';' or by a '{ ... }' body. With `newlines`,
/// a line break at the top level also ends a statement (JavaScript without semicolons).
std::vector<Statement> topLevel(const std::string& code, bool newlines) {
    std::vector<Statement> statements;
    std::string current;
    int line = 1;
    int startLine = 1;
    int parens = 0;
    std::size_t i = 0;
    const auto finish = [&](bool block, std::string body) {
        Statement statement{squeeze(current), startLine, block, std::move(body)};
        if (!statement.text.empty() || block) {
            statements.push_back(std::move(statement));
        }
        current.clear();
    };
    while (i < code.size()) {
        const char c = code[i];
        if (current.find_first_not_of(" \t\r\n") == std::string::npos) {
            startLine = line;
        }
        if (c == '\n') {
            ++line;
            if (newlines && parens == 0) {
                // "let x = 1\nlet y" ends here, "function f(a,\n b)" does not (parens).
                finish(false, {});
                ++i;
                continue;
            }
        }
        if (c == '(') {
            ++parens;
        } else if (c == ')') {
            parens = std::max(0, parens - 1);
        }
        if (c == ';' && parens == 0) {
            finish(false, {});
            ++i;
            continue;
        }
        if (c == '{' && parens == 0) {
            const auto last = current.find_last_not_of(" \t\r\n");
            const bool value = last != std::string::npos && std::string_view("=,:([").find(current[last]) != std::string_view::npos;
            int depth = 1;
            std::size_t j = i + 1;
            while (j < code.size() && depth > 0) {
                if (code[j] == '{') {
                    ++depth;
                } else if (code[j] == '}') {
                    --depth;
                } else if (code[j] == '\n') {
                    ++line;
                }
                ++j;
            }
            if (value) { // an object or initializer list: part of the statement ("b = { x: 2 }")
                current += code.substr(i, j - i);
            } else {
                finish(true, code.substr(i + 1, j >= i + 2 ? j - i - 2 : 0));
            }
            i = j;
            continue;
        }
        current += c;
        ++i;
    }
    finish(false, {});
    return statements;
}

void add(std::vector<Declaration>& found, std::set<std::string>& names, Declaration declaration) {
    // "__x" names are reserved (C++, Python); "_x" ones are the user's like any other.
    if (declaration.name.empty() || declaration.name.rfind("__", 0) == 0 || !names.insert(declaration.name).second) {
        return;
    }
    found.push_back(std::move(declaration));
}

// --- C++ ---------------------------------------------------------------------------------

const char* const kCppNumber =
    R"((?:unsigned\s+long|unsigned\s+int|unsigned\s+char|unsigned|long\s+long|long|int|short|float|double|bool|boolean|byte|char|word|u?int(?:8|16|32|64)_t|size_t))";

/// A number or an Arduino String: what a "My code" variable or result block can hold.
const std::string kCppValue = std::string("(?:String|") + kCppNumber + ")";

std::vector<Declaration> cppDeclarations(std::string_view code) {
    static const std::regex function(std::string(R"(^(?:(?:static|inline)\s+)*(void|)") + kCppValue +
                                     R"()\s+([A-Za-z_]\w*)\s*\(([^()]*)\)$)");
    static const std::regex parameter(std::string(R"(^(?:const\s+)?)") + kCppNumber +
                                      R"(\s+([A-Za-z_]\w*)(?:\s*=.*)?$)");
    static const std::regex variable(std::string(R"(^((?:(?:static|volatile|const)\s+)*))") + kCppValue +
                                     R"(\s+(.+)$)");
    static const std::regex name(R"(^([A-Za-z_]\w*)\s*(?:=.*)?$)");
    std::vector<Declaration> found;
    std::set<std::string> names{"setup", "loop"};
    for (const Statement& statement : topLevel(blankComments(code, true, false), false)) {
        const std::string clipped = clipValues(statement.text);
        if (clipped.size() > kMaxStatement) {
            continue;
        }
        std::smatch match;
        if (statement.block) {
            if (!std::regex_match(clipped, match, function)) {
                continue;
            }
            Declaration declaration;
            declaration.kind = Declaration::Kind::Function;
            declaration.name = match[2].str();
            declaration.returnsValue = match[1].str() != "void";
            declaration.text = match[1].str() == "String";
            declaration.line = statement.line;
            bool usable = true;
            const std::string list = trim(match[3].str());
            if (list != "" && list != "void") {
                for (const std::string& part : splitCommas(list)) {
                    std::smatch argument;
                    if (!std::regex_match(part, argument, parameter)) {
                        usable = false;
                        break;
                    }
                    declaration.parameters.push_back(argument[1].str());
                }
            }
            if (usable && declaration.parameters.size() <= kMaxParameters) {
                add(found, names, std::move(declaration));
            }
            continue;
        }
        if (!std::regex_match(clipped, match, variable)) {
            continue;
        }
        const bool constant = match[1].str().find("const") != std::string::npos;
        static const std::regex textType(R"(^(?:(?:static|volatile|const)\s+)*String\s)");
        const bool text = std::regex_search(clipped, textType);
        for (const std::string& part : splitCommas(match[2].str())) {
            std::smatch each;
            if (std::regex_match(part, each, name)) {
                Declaration declaration;
                declaration.kind = Declaration::Kind::Variable;
                declaration.name = each[1].str();
                declaration.readOnly = constant;
                declaration.text = text;
                declaration.line = statement.line;
                add(found, names, std::move(declaration));
            }
        }
    }
    return found;
}

// --- JavaScript --------------------------------------------------------------------------

std::vector<Declaration> javascriptDeclarations(std::string_view code) {
    static const std::regex function(R"(^(?:async\s+)?function\s*\*?\s*([A-Za-z_$][\w$]*)\s*\(([^()]*)\)$)");
    static const std::regex variable(R"(^(let|var|const)\s+(.+)$)");
    static const std::regex name(R"(^([A-Za-z_$][\w$]*)\s*(?:=\s*(.*))?$)");
    static const std::regex parameterName(R"(^([A-Za-z_$][\w$]*)(?:\s*=.*)?$)");
    std::vector<Declaration> found;
    std::set<std::string> names;
    for (const Statement& statement : topLevel(blankComments(code, false, true), true)) {
        const std::string clipped = clipValues(statement.text);
        if (clipped.size() > kMaxStatement) {
            continue;
        }
        std::smatch match;
        if (statement.block) {
            if (!std::regex_match(clipped, match, function)) {
                continue;
            }
            Declaration declaration;
            declaration.kind = Declaration::Kind::Function;
            declaration.name = match[1].str();
            declaration.line = statement.line;
            declaration.returnsValue = returnsAValue(statement.body);
            bool usable = true;
            for (const std::string& part : splitCommas(trim(match[2].str()))) {
                std::smatch argument;
                if (!std::regex_match(part, argument, parameterName)) {
                    usable = false; // ...rest or {destructuring}
                    break;
                }
                declaration.parameters.push_back(argument[1].str());
            }
            if (usable && declaration.parameters.size() <= kMaxParameters) {
                add(found, names, std::move(declaration));
            }
            continue;
        }
        if (!std::regex_match(clipped, match, variable)) {
            continue;
        }
        for (const std::string& part : splitCommas(match[2].str())) {
            std::smatch each;
            if (!std::regex_match(part, each, name)) {
                continue;
            }
            const std::string value = each[2].str();
            if (value.rfind("function", 0) == 0 || value.find("=>") != std::string::npos) {
                continue; // a function in a variable: not a number
            }
            Declaration declaration;
            declaration.kind = Declaration::Kind::Variable;
            declaration.name = each[1].str();
            declaration.readOnly = match[1].str() == "const";
            declaration.line = statement.line;
            add(found, names, std::move(declaration));
        }
    }
    return found;
}

// --- Python ------------------------------------------------------------------------------

/// "    return something": an indented line returning a value (no std::regex: audit #178).
bool returnsAValueInPython(std::string_view line) {
    std::size_t at = 0;
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) {
        ++at;
    }
    if (at == 0 || line.compare(at, 6, "return") != 0) {
        return false;
    }
    at += 6;
    if (at >= line.size() || std::isspace(static_cast<unsigned char>(line[at])) == 0) {
        return false;
    }
    while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at])) != 0) {
        ++at;
    }
    return at < line.size();
}

std::vector<Declaration> pythonDeclarations(std::string_view code) {
    static const std::regex function(R"(^(?:async\s+)?def\s+([A-Za-z_]\w*)\s*\((.*)\)\s*(?:->\s*[^:]+)?:.*$)");
    static const std::regex assignment(R"(^([A-Za-z_]\w*)\s*(?::[^=]*)?=(?!=)\s*(.*)$)");
    static const std::regex parameterName(R"(^([A-Za-z_]\w*)\s*(?::[^=]*)?(?:=.*)?$)");
    std::vector<std::string> lines;
    {
        std::size_t start = 0;
        while (start <= code.size()) {
            std::size_t end = code.find('\n', start);
            if (end == std::string_view::npos) {
                end = code.size();
            }
            std::string line(code.substr(start, end - start));
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            lines.push_back(std::move(line));
            start = end + 1;
        }
    }
    std::vector<Declaration> found;
    std::set<std::string> names;
    bool inString = false; // inside a """ ... """ string
    for (std::size_t index = 0; index < lines.size(); ++index) {
        const std::string& raw = lines[index];
        // Triple-quoted strings (docstrings) can hold anything.
        std::size_t quotes = 0;
        for (std::size_t at = raw.find("\"\"\""); at != std::string::npos; at = raw.find("\"\"\"", at + 3)) {
            ++quotes;
        }
        for (std::size_t at = raw.find("'''"); at != std::string::npos; at = raw.find("'''", at + 3)) {
            ++quotes;
        }
        const std::string line = clipValues(raw);
        const bool wasInString = inString;
        if (quotes % 2 == 1) {
            inString = !inString;
        }
        if (wasInString || line.empty() || line.size() > kMaxStatement || std::isspace(static_cast<unsigned char>(line[0])) != 0 || line[0] == '#') {
            continue;
        }
        std::smatch match;
        if (std::regex_match(line, match, function)) {
            Declaration declaration;
            declaration.kind = Declaration::Kind::Function;
            declaration.name = match[1].str();
            declaration.line = static_cast<int>(index) + 1;
            bool usable = true;
            for (const std::string& part : splitCommas(trim(match[2].str()))) {
                std::smatch argument;
                if (!std::regex_match(part, argument, parameterName)) {
                    usable = false; // *args, **kwargs
                    break;
                }
                declaration.parameters.push_back(argument[1].str());
            }
            // Its body: the indented (or blank) lines below.
            for (std::size_t body = index + 1; body < lines.size(); ++body) {
                const std::string& inner = lines[body];
                if (!inner.empty() && std::isspace(static_cast<unsigned char>(inner[0])) == 0 && inner[0] != '#') {
                    break;
                }
                if (returnsAValueInPython(inner)) {
                    declaration.returnsValue = true;
                }
            }
            if (usable && declaration.parameters.size() <= kMaxParameters) {
                add(found, names, std::move(declaration));
            }
        } else if (std::regex_match(line, match, assignment)) {
            const std::string value = trim(match[2].str());
            if (value.rfind("lambda", 0) == 0) {
                continue;
            }
            Declaration declaration;
            declaration.kind = Declaration::Kind::Variable;
            declaration.name = match[1].str();
            declaration.line = static_cast<int>(index) + 1;
            add(found, names, std::move(declaration));
        }
    }
    return found;
}

} // namespace

namespace {

bool isNameStart(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
}

bool isNameChar(char c) {
    return isNameStart(c) || std::isdigit(static_cast<unsigned char>(c)) != 0;
}

/// Names a C++ or JavaScript function body changes: "x = ", "x += ", "x <<= ", "x++", "++x"...
/// Read by hand: std::regex recursed once per character of a long name or space (audit #178).
void changedNames(std::string_view body, std::set<std::string>& names) {
    const auto skipSpaces = [&](std::size_t at) {
        while (at < body.size() && std::isspace(static_cast<unsigned char>(body[at])) != 0) {
            ++at;
        }
        return at;
    };
    const auto steps = [&](std::size_t at) { // "++" or "--" at `at`
        return at + 1 < body.size() && (body[at] == '+' || body[at] == '-') && body[at + 1] == body[at];
    };
    std::size_t i = 0;
    while (i < body.size()) {
        if (std::isdigit(static_cast<unsigned char>(body[i])) != 0) { // a number, not a name
            while (i < body.size() && isNameChar(body[i])) {
                ++i;
            }
            continue;
        }
        if (!isNameStart(body[i])) {
            ++i;
            continue;
        }
        const std::size_t start = i;
        while (i < body.size() && isNameChar(body[i])) {
            ++i;
        }
        const std::string_view name = body.substr(start, i - start);
        // Before it: "++" or "--".
        std::size_t before = start;
        while (before > 0 && std::isspace(static_cast<unsigned char>(body[before - 1])) != 0) {
            --before;
        }
        if (before >= 2 && steps(before - 2)) {
            names.insert(std::string(name));
            continue;
        }
        // After it: "++", "--", "=" (not "=="), or an operator and "=".
        std::size_t after = skipSpaces(i);
        if (steps(after)) {
            names.insert(std::string(name));
            continue;
        }
        if (after + 1 < body.size() && (body.compare(after, 2, "<<") == 0 || body.compare(after, 2, ">>") == 0)) {
            after += 2;
        } else if (after < body.size() && std::string_view("-+*/%&|^").find(body[after]) != std::string_view::npos) {
            ++after;
        }
        if (after < body.size() && body[after] == '=' && (after + 1 >= body.size() || body[after + 1] != '=')) {
            names.insert(std::string(name));
        }
    }
}

/// The global variables the code's own functions change. Python: the names a function declares
/// "global" (needed to change one). C++ and JavaScript: the names assigned in a function body.
std::set<std::string> changedByFunctions(ProgramLanguage language, std::string_view code) {
    std::set<std::string> names;
    if (language == ProgramLanguage::Python) {
        static const std::regex global(R"(^\s+global\s+([^#]+))");
        std::istringstream lines{std::string(code)};
        std::string line;
        while (std::getline(lines, line)) {
            std::smatch match;
            if (line.size() <= kMaxStatement && std::regex_search(line, match, global)) {
                for (const std::string& name : splitCommas(match[1].str())) {
                    names.insert(trim(name));
                }
            }
        }
        return names;
    }
    const bool cpp = language == ProgramLanguage::Cpp;
    for (const Statement& statement : topLevel(blankComments(code, cpp, !cpp), !cpp)) {
        if (statement.block) {
            changedNames(statement.body, names);
        }
    }
    return names;
}

std::vector<Declaration> scan(ProgramLanguage language, std::string_view code) {
    switch (language) {
    case ProgramLanguage::Cpp:
        return cppDeclarations(code);
    case ProgramLanguage::Python:
        return pythonDeclarations(code);
    case ProgramLanguage::JavaScript:
        return javascriptDeclarations(code);
    case ProgramLanguage::Blocks:
        break;
    }
    return {};
}

} // namespace

std::vector<Declaration> declarations(ProgramLanguage language, std::string_view code) {
    std::vector<Declaration> found = scan(language, code);
    const std::set<std::string> changed = changedByFunctions(language, code);
    for (Declaration& declaration : found) {
        if (declaration.kind == Declaration::Kind::Variable && changed.count(declaration.name) != 0) {
            declaration.changedByCode = true;
        }
    }
    return found;
}

std::vector<Declaration> declarations(const project::Project& project) {
    if (!project.userCode) {
        return {};
    }
    return declarations(project.userCode->language, project.userCode->code);
}

const Declaration* find(const std::vector<Declaration>& declarations, std::string_view name, Declaration::Kind kind) {
    const auto it = std::find_if(declarations.begin(), declarations.end(), [&](const Declaration& declaration) {
        return declaration.kind == kind && declaration.name == name;
    });
    return it != declarations.end() ? &*it : nullptr;
}

bool isUserCodeBlock(std::string_view type) noexcept {
    return type == kCallBlock || type == kValueBlock || type == kGetBlock || type == kSetBlock;
}

namespace {

/// True when the path of an include reaches outside the sketch.
bool leavesTheSketch(std::string_view path) {
    if (path.empty()) {
        return false;
    }
    const bool drive = path.size() >= 2 && std::isalpha(static_cast<unsigned char>(path[0])) != 0 && path[1] == ':';
    if (path.front() == '/' || path.front() == '\\' || drive) {
        return true;
    }
    for (std::size_t at = path.find(".."); at != std::string_view::npos; at = path.find("..", at + 1)) {
        const bool startsSegment = at == 0 || path[at - 1] == '/' || path[at - 1] == '\\';
        const bool endsSegment = at + 2 == path.size() || path[at + 2] == '/' || path[at + 2] == '\\';
        if (startsSegment && endsSegment) {
            return true;
        }
    }
    return false;
}

bool isBlank(char c) {
    return c == ' ' || c == '\t';
}

/// What follows a directive keyword (`rest`) names a file outside the sketch, or cannot be read
/// as a plain "file" or <file>: a macro could hide any path behind it.
bool operandLeaves(std::string_view rest) {
    std::size_t at = 0;
    while (at < rest.size() && (isBlank(rest[at]) || rest[at] == '(')) {
        ++at;
    }
    if (at == rest.size()) {
        return false; // nothing to read: the compiler reports it
    }
    const char open = rest[at];
    if (open != '"' && open != '<') {
        return true;
    }
    const std::size_t close = rest.find(open == '"' ? '"' : '>', at + 1);
    return close == std::string_view::npos || leavesTheSketch(rest.substr(at + 1, close - at - 1));
}

/// A logical line of the code: backslash continuations joined, comments blanked out.
struct LogicalLine {
    int number = 0; ///< 1-based physical line where it starts.
    std::string text;
};

std::vector<LogicalLine> logicalLines(std::string_view code) {
    std::vector<LogicalLine> lines;
    LogicalLine current;
    current.number = 1;
    int physical = 1;
    enum class State { Code, String, Character, LineComment, BlockComment } state = State::Code;
    const auto endLine = [&]() {
        lines.push_back(std::move(current));
        current = LogicalLine{};
        current.number = physical;
    };
    for (std::size_t i = 0; i < code.size(); ++i) {
        const char c = code[i];
        if (c == '\r') {
            continue;
        }
        if (c == '\\' && i + 1 < code.size() && (code[i + 1] == '\n' || (code[i + 1] == '\r' && i + 2 < code.size() && code[i + 2] == '\n'))) {
            i += code[i + 1] == '\r' ? 2 : 1; // continuation: the next line is part of this one
            ++physical;
            continue;
        }
        if (c == '\n') {
            ++physical;
            if (state == State::BlockComment) {
                continue; // a comment replaced by a space: the directive goes on after it
            }
            state = State::Code; // a string or a line comment ends with its line
            endLine();
            continue;
        }
        const char next = i + 1 < code.size() ? code[i + 1] : '\0';
        switch (state) {
        case State::Code:
            if (c == '/' && next == '/') {
                state = State::LineComment;
                ++i;
            } else if (c == '/' && next == '*') {
                state = State::BlockComment;
                current.text += ' ';
                ++i;
            } else {
                state = c == '"' ? State::String : c == '\'' ? State::Character : State::Code;
                current.text += c;
            }
            break;
        case State::String:
        case State::Character:
            current.text += c;
            if (c == '\\' && next != '\n' && next != '\0') {
                current.text += next;
                ++i;
            } else if ((state == State::String && c == '"') || (state == State::Character && c == '\'')) {
                state = State::Code;
            }
            break;
        case State::LineComment:
            break;
        case State::BlockComment:
            if (c == '*' && next == '/') {
                state = State::Code;
                ++i;
            }
            break;
        }
    }
    lines.push_back(std::move(current));
    return lines;
}

/// The directive of a line ("include", "embed", "pragma"...) and what follows it, if the line is one.
bool directiveOf(std::string_view text, std::string_view& name, std::string_view& rest) {
    std::size_t at = 0;
    while (at < text.size() && isBlank(text[at])) {
        ++at;
    }
    if (at < text.size() && text[at] == '#') {
        ++at;
    } else if (text.substr(at, 2) == "%:") { // the digraph of #
        at += 2;
    } else {
        return false;
    }
    while (at < text.size() && isBlank(text[at])) {
        ++at;
    }
    const std::size_t start = at;
    while (at < text.size() && (std::isalnum(static_cast<unsigned char>(text[at])) != 0 || text[at] == '_')) {
        ++at;
    }
    name = text.substr(start, at - start);
    rest = text.substr(at);
    return true;
}

/// Does this line read a file through a directive or a __has_include style test?
bool linePointsOutside(std::string_view text) {
    std::string_view name;
    std::string_view rest;
    if (directiveOf(text, name, rest)) {
        if ((name == "include" || name == "include_next" || name == "import" || name == "embed") && operandLeaves(rest)) {
            return true;
        }
        if (name == "pragma" && rest.find("dependency") != std::string_view::npos) {
            return true; // #pragma GCC dependency "file"
        }
    }
    for (const std::string_view test : {"__has_include", "__has_embed"}) { // also matches the _next forms
        for (std::size_t at = text.find(test); at != std::string_view::npos; at = text.find(test, at + 1)) {
            std::size_t after = at + test.size();
            while (after < text.size() && (std::isalnum(static_cast<unsigned char>(text[after])) != 0 || text[after] == '_')) {
                ++after; // __has_include_next
            }
            if (operandLeaves(text.substr(after))) {
                return true;
            }
        }
    }
    return text.find("incbin") != std::string_view::npos; // asm(".incbin \"file\"")
}

} // namespace

int unsafeIncludeLine(std::string_view code) {
    for (const LogicalLine& line : logicalLines(code)) {
        if (linePointsOutside(line.text)) {
            return line.number;
        }
    }
    return 0;
}

bool usesUserCode(const project::Project& project) {
    bool used = false;
    project::forEachBlock(project, [&used](const project::Block& block) { used = used || isUserCodeBlock(block.type); });
    return used;
}

} // namespace emboite::usercode
