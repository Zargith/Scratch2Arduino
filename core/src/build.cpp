#include "emboite/build.hpp"

#include "emboite/blocks.hpp"
#include "emboite/board_packages.hpp"
#include "emboite/codegen.hpp"
#include "emboite/diagnostics.hpp"
#include "emboite/script.hpp"
#include "emboite/usercode.hpp"
#include "emboite/validator.hpp"

#include <algorithm>
#include <string>
#include <cctype>
#include <fstream>
#include <map>

namespace emboite::toolchain {

namespace {

namespace fs = std::filesystem;

void notify(const BuildOptions& options, BuildStep step) {
    if (options.progress) {
        options.progress(step);
    }
}

BuildResult failure(std::string message, std::string details = {}) {
    BuildResult result;
    result.message = std::move(message);
    result.details = std::move(details);
    return result;
}

BuildResult explain(const Diagnosis& diagnosis, Language language) {
    std::string details = diagnosis.technical;
    for (const CompilerMessage& message : diagnosis.messages) {
        details += "\n" + std::to_string(message.line) + ": " + message.text;
    }
    return failure(describe(diagnosis, language), std::move(details));
}

/// A header of typed code that no installed library provides: the libraries that may provide
/// it, to add in the library manager.
std::string libraryMissingMessage(const ArduinoCli& cli, const Diagnosis& diagnosis, Language language) {
    const auto& params = diagnosis.params;
    const auto header = std::find_if(params.begin(), params.end(), [](const auto& param) { return param.first == "library"; });
    std::string message = tr("text.cpp_library_missing", language, params);
    if (header != params.end()) {
        if (const auto found = librariesProviding(cli, header->second + ".h"); found.ok() && !found.value().empty()) {
            std::string names;
            for (const std::string& name : found.value()) {
                names += (names.empty() ? "\"" : ", \"") + name + "\"";
            }
            message += " " + tr("text.cpp_library_suggestion", language, {{"names", names}});
        }
    }
    return message;
}

/// Block whose code starts at, or closest before, each compiler error line of the sketch. On a
/// line shared by a hat (or "forever") and the first block inside it, the inner block wins, not
/// the one with the smaller id (audit #302).
std::vector<std::string> blocksAt(const std::vector<CompilerMessage>& messages, const codegen::Sketch& sketch,
                                  const std::string& inoName) {
    std::vector<std::string> ids;
    for (const CompilerMessage& message : messages) {
        if (fs::u8path(message.file).filename().u8string() != inoName || message.line <= 0) {
            continue;
        }
        const std::string* best = nullptr;
        int bestLine = 0;
        for (const auto& [id, line] : sketch.blockLines) {
            const bool inner = best != nullptr && line == bestLine && sketch.wrapperBlocks.count(*best) != 0 &&
                               sketch.wrapperBlocks.count(id) == 0;
            if (line <= message.line && (line > bestLine || inner)) {
                best = &id;
                bestLine = line;
            }
        }
        if (best != nullptr && std::find(ids.begin(), ids.end(), *best) == ids.end()) {
            ids.push_back(*best);
        }
    }
    return ids;
}

/// The errors of the compiler in the user's sketch, by line, explained when possible.
std::vector<CodeProblem> problemsAt(const std::vector<CompilerMessage>& messages, const std::string& fileName,
                                    const std::string& file, Language language) {
    std::vector<CodeProblem> problems;
    for (const CompilerMessage& message : messages) {
        // Errors inside a library are reported in the status bar only (no line of the user's code).
        if (fs::u8path(message.file).filename().u8string() != fileName) {
            continue;
        }
        problems.push_back({message.line, message.column, explainCompilerMessage(message, language), file});
    }
    return problems;
}

bool isIdentifierChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

/// True when the R at `at` starts a raw string: alone, or after an encoding prefix (u8R, uR, UR,
/// LR), and not at the end of a name ("FOOR").
bool rawStringStart(const std::string& code, std::size_t at) {
    std::size_t start = at;
    for (const char* prefix : {"u8", "u", "U", "L"}) {
        const std::size_t length = std::char_traits<char>::length(prefix);
        if (at >= length && code.compare(at - length, length, prefix) == 0) {
            start = at - length;
            break;
        }
    }
    return start == 0 || !isIdentifierChar(code[start - 1]);
}

/// True when the ' at `at` is inside a number literal (1'000, 0xFF'FF): the run of word
/// characters before it starts with a digit.
bool startsANumber(const std::string& code, std::size_t at) {
    std::size_t start = at;
    while (start > 0 && (isIdentifierChar(code[start - 1]) || code[start - 1] == '\'')) {
        --start;
    }
    return std::isdigit(static_cast<unsigned char>(code[start])) != 0;
}

/// True when the ' at `at` is a digit separator (1'000'000, 0xFF'FF), not a character literal.
bool isDigitSeparator(const std::string& code, std::size_t at) {
    const auto hexDigit = [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; };
    return at > 0 && at + 1 < code.size() && hexDigit(code[at - 1]) && hexDigit(code[at + 1]) &&
           startsANumber(code, at);
}

/// `code` with its comments, strings and character literals blanked out (same length, line
/// breaks kept), so that a "void setup(" written in them is not taken for the function.
std::string withoutCommentsAndStrings(const std::string& code) {
    std::string result = code;
    const auto blank = [&](std::size_t from, std::size_t to) {
        for (std::size_t i = from; i < to && i < result.size(); ++i) {
            if (result[i] != '\n') {
                result[i] = ' ';
            }
        }
    };
    std::size_t i = 0;
    while (i < code.size()) {
        const char c = code[i];
        const char next = i + 1 < code.size() ? code[i + 1] : '\0';
        std::size_t end = i + 1;
        if (c == '/' && next == '/') {
            // To the end of the line, and on to the next one after a backslash (line continuation).
            end = i;
            do {
                end = code.find('\n', end + 1);
            } while (end != std::string::npos && end > 0 && code[end - 1] == '\\');
            end = end == std::string::npos ? code.size() : end;
        } else if (c == '/' && next == '*') {
            end = code.find("*/", i + 2);
            end = end == std::string::npos ? code.size() : end + 2;
        } else if (c == 'R' && next == '"' && rawStringStart(code, i)) {
            // Raw string R"delimiter( ... )delimiter"
            const std::size_t open = code.find('(', i + 2);
            if (open != std::string::npos) {
                const std::string close = ")" + code.substr(i + 2, open - i - 2) + "\"";
                end = code.find(close, open + 1);
                end = end == std::string::npos ? code.size() : end + close.size();
            }
        } else if (c == '"' || (c == '\'' && !isDigitSeparator(code, i))) {
            end = i + 1;
            while (end < code.size() && code[end] != c && code[end] != '\n') {
                end += code[end] == '\\' ? 2 : 1;
            }
            end = std::min(end + 1, code.size());
        } else {
            ++i;
            continue;
        }
        blank(i, end);
        i = end;
    }
    return result;
}

/// True when `code` defines function `name` ("void setup(" with any spacing), outside comments
/// and strings. Read by hand: std::regex recursed once per character (audit #297).
bool definesFunction(const std::string& code, const std::string& name) {
    const std::string text = withoutCommentsAndStrings(code);
    const auto isSpace = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    for (std::size_t at = text.find("void"); at != std::string::npos; at = text.find("void", at + 1)) {
        if (at > 0 && isIdentifierChar(text[at - 1])) {
            continue;
        }
        std::size_t i = at + 4;
        const std::size_t spaces = i;
        while (i < text.size() && isSpace(text[i])) {
            ++i;
        }
        if (i == spaces || text.compare(i, name.size(), name) != 0) {
            continue;
        }
        i += name.size();
        if (i < text.size() && isIdentifierChar(text[i])) {
            continue; // "void setupLeds("
        }
        while (i < text.size() && isSpace(text[i])) {
            ++i;
        }
        if (i < text.size() && text[i] == '(') {
            return true;
        }
    }
    return false;
}

/// A C++ file that includes something outside the sketch is refused before the compiler reads it
/// (audit #312): a shared project must not show the content of a file of the computer.
BuildResult unsafeInclude(int line, const char* file, Language language) {
    BuildResult result = failure(tr("text.unsafe_include", language, {{"line", std::to_string(line)}}));
    result.problems.push_back({line, 0, tr("text.unsafe_include_line", language), file});
    return result;
}

/// Python and JavaScript run on the computer (Live mode): Check only reads them.
BuildResult checkScript(const project::Project& project, Language language, bool upload) {
    if (upload) {
        return failure(tr("text.script_upload", language));
    }
    if (const auto error = script::check(project.language, project.code, language)) {
        BuildResult result = failure(script::describe(*error, language), error->details);
        if (error->line > 0) { // no line ("a Python program already runs"): nothing to highlight
            result.problems.push_back({error->line, 0, error->message, ""});
        }
        return result;
    }
    BuildResult result;
    result.ok = true;
    result.message = tr("text.script_ok", language);
    return result;
}

} // namespace

BuildResult buildProject(const ArduinoCli& cli, const project::Project& input, Language language,
                         const BuildOptions& options) {
    // "My code" in Python or JavaScript runs on the computer in Live mode; to build and upload
    // the blocks using it, it is converted to C++ and compiled with them.
    std::vector<int> toCheck;
    const bool convertUserCode = input.language == project::ProgramLanguage::Blocks && input.userCode &&
                                 script::isScript(input.userCode->language) && usercode::usesUserCode(input);
    const project::Project project = convertUserCode ? codegen::withCppUserCode(input, &toCheck) : input;
    const Board* board = BoardDatabase::builtin().find(project.boardId);
    if (board == nullptr) {
        return failure(tr("build.unknown_board", language, {{"board", project.boardId}}));
    }

    std::vector<std::string> warnings;
    std::vector<std::string> warningBlockIds;
    std::string source;
    std::string userSource; ///< "My code" in C++, compiled with the blocks.
    codegen::Sketch blockMap; // its source is moved out: only the block lines are used
    const bool text = project.language != project::ProgramLanguage::Blocks;
    if (project.language == project::ProgramLanguage::Python ||
        project.language == project::ProgramLanguage::JavaScript) {
        return checkScript(project, language, !options.port.empty());
    }
    if (project.language == project::ProgramLanguage::Cpp) {
        // The sketch is compiled as typed; only what the compiler would say badly is checked first.
        if (project.code.find_first_not_of(" \t\r\n") == std::string::npos) {
            return failure(tr("text.cpp_empty", language));
        }
        for (const char* function : {"setup", "loop"}) {
            if (!definesFunction(project.code, function)) {
                return failure(tr("text.cpp_missing_function", language, {{"name", function}}));
            }
        }
        if (const int line = usercode::unsafeIncludeLine(project.code); line > 0) {
            return unsafeInclude(line, "", language);
        }
        source = project.code;
    } else {
        if (!toCheck.empty()) {
            std::string lines;
            for (const int line : toCheck) {
                lines += (lines.empty() ? "" : ", ") + std::to_string(line);
            }
            BuildResult result = failure(tr("text.usercode_convert_lines", language,
                                            {{"language", input.userCode.value().language == project::ProgramLanguage::Python
                                                              ? "Python"
                                                              : "JavaScript"},
                                             {"lines", lines}}));
            for (const int line : toCheck) {
                result.problems.push_back({line, 0, tr("text.usercode_convert_line", language), "user"});
            }
            return result;
        }
        if (project.userCode && project.userCode->language == project::ProgramLanguage::Cpp) {
            userSource = project.userCode->code;
            if (const int line = usercode::unsafeIncludeLine(userSource); line > 0) {
                return unsafeInclude(line, "user", language);
            }
        }
        // Mistakes in the blocks are reported here, never while the user edits.
        const auto issues = validation::validate(project, BlockCatalog::builtin(), board, language);
        for (const validation::Issue& issue : issues) {
            if (issue.severity == validation::Severity::Warning) {
                warnings.push_back(validation::describe(issue, language));
                warningBlockIds.push_back(issue.blockId);
            }
        }
        if (validation::hasErrors(issues)) {
            BuildResult result;
            std::size_t errors = 0;
            for (const validation::Issue& issue : issues) {
                if (issue.severity == validation::Severity::Error) {
                    if (errors++ == 0) {
                        result.message = validation::describe(issue, language);
                    }
                    if (!issue.blockId.empty()) {
                        result.blockIds.push_back(issue.blockId);
                    }
                }
            }
            result.details = tr("validation.blocked", language, {{"count", std::to_string(errors)}});
            for (const validation::Issue& issue : issues) {
                result.details += "\n- " + validation::describe(issue, language);
            }
            result.warnings = std::move(warnings);
            result.warningBlockIds = std::move(warningBlockIds);
            return result;
        }
        auto generated = codegen::generate(project, BlockCatalog::builtin(), board);
        source = std::move(generated.source);
        blockMap.blockLines = std::move(generated.blockLines);
        blockMap.wrapperBlocks = std::move(generated.wrapperBlocks);
    }

    // Write the sketch. The folder and the .ino must have the same name.
    const std::string name = codegen::identifier(project.name.empty() ? "projet" : project.name);
    const fs::path sketch = options.workDirectory / "sketches" / name;
    std::error_code error;
    fs::create_directories(sketch, error);
    {
        std::ofstream file(sketch / (name + ".ino"), std::ios::binary | std::ios::trunc);
        file << source;
        if (!file) {
            return failure(tr(errorMessageKey(ErrorCode::WriteFailed), language), sketch.u8string());
        }
    }
    const fs::path userFile = sketch / std::string(codegen::kUserCodeFile);
    if (project.userCode && project.userCode->language == project::ProgramLanguage::Cpp && !text) {
        std::ofstream file(userFile, std::ios::binary | std::ios::trunc);
        file << userSource;
        if (!userSource.empty() && userSource.back() != '\n') {
            file << '\n';
        }
        if (!file) {
            return failure(tr(errorMessageKey(ErrorCode::WriteFailed), language), userFile.u8string());
        }
    } else {
        fs::remove(userFile, error); // left by an earlier build of the same project
    }

    // Board tools, downloaded once per board family.
    const auto installed = toolchain::isPlatformReady(cli, board->platform);
    if (!installed.ok()) {
        return failure(tr(errorMessageKey(installed.error().code), language), installed.error().detail);
    }
    if (!installed.value()) {
        notify(options, BuildStep::InstallingTools);
        const auto outcome = toolchain::installPackageOf(cli, *board);
        if (!outcome.ok()) {
            return failure(tr(errorMessageKey(outcome.error().code), language), outcome.error().detail);
        }
        if (const Diagnosis diagnosis = diagnoseInstall(outcome.value()); diagnosis.problem != Problem::None) {
            return explain(diagnosis, language);
        }
    }

    // Component libraries (Servo...), downloaded the first time a block needs them, and the
    // libraries chosen for the project in the library manager.
    const std::vector<std::string> required = requiredLibraries(source + "\n" + userSource);
    std::vector<std::string> missing;
    if (!required.empty() || !project.libraries.empty()) {
        const auto installedLibraries = cli.listLibraries(board->fqbn);
        if (!installedLibraries.ok()) {
            return failure(tr(errorMessageKey(installedLibraries.error().code), language),
                           installedLibraries.error().detail);
        }
        missing = librariesToInstall(required, project.libraries, installedLibraries.value());
    }
    if (!missing.empty()) {
        notify(options, BuildStep::InstallingLibraries);
        const auto outcome = cli.installLibraries(missing);
        if (!outcome.ok()) {
            return failure(tr(errorMessageKey(outcome.error().code), language), outcome.error().detail);
        }
        if (const Diagnosis diagnosis = diagnoseInstall(outcome.value()); diagnosis.problem != Problem::None) {
            return explain(diagnosis, language);
        }
    }

    notify(options, BuildStep::Compiling);
    const fs::path build = options.workDirectory / "build" / (name + "-" + board->id);
    const auto compiled = cli.compile(sketch, *board, build);
    if (!compiled.ok()) {
        return failure(tr(errorMessageKey(compiled.error().code), language), compiled.error().detail);
    }
    if (const Diagnosis diagnosis = diagnoseCompile(compiled.value()); diagnosis.problem != Problem::None) {
        BuildResult result = explain(diagnosis, language);
        result.sketch = sketch;
        // The warnings of the blocks are still worth reading when the compiler fails (audit #302).
        result.warnings = warnings;
        result.warningBlockIds = warningBlockIds;
        for (const std::string& warning : warnings) {
            result.details = "- " + warning + "\n" + result.details; // same as a build that succeeds
        }
        if (text && diagnosis.problem == Problem::LibraryMissing) {
            // Typed code can include any library: point to the library manager.
            result.message = libraryMissingMessage(cli, diagnosis, language);
        }
        if (!text) {
            result.blockIds = blocksAt(diagnosis.messages, blockMap, name + ".ino");
            result.problems = problemsAt(diagnosis.messages, std::string(codegen::kUserCodeFile), "user", language);
            if (diagnosis.problem == Problem::LibraryMissing && !userSource.empty()) {
                result.message = libraryMissingMessage(cli, diagnosis, language);
            }
            if (diagnosis.problem == Problem::CompilerError && !result.problems.empty()) {
                const CodeProblem& first = result.problems.front();
                result.message = tr("text.usercode_errors", language,
                                    {{"count", std::to_string(result.problems.size())},
                                     {"line", std::to_string(first.line)},
                                     {"message", first.message}});
            }
            return result;
        }
        result.problems = problemsAt(diagnosis.messages, name + ".ino", "", language);
        if (diagnosis.problem == Problem::CompilerError && !result.problems.empty()) {
            const CodeProblem& first = result.problems.front();
            result.message = tr("text.cpp_errors", language,
                                {{"count", std::to_string(result.problems.size())},
                                 {"line", std::to_string(first.line)},
                                 {"message", first.message}});
        }
        return result;
    }

    BuildResult result;
    result.sketch = sketch;
    result.details = compiled.value().out;
    result.warnings = warnings;
    result.warningBlockIds = warningBlockIds;
    for (const std::string& warning : warnings) {
        result.details = "- " + warning + "\n" + result.details;
    }
    TranslationParams params{{"board", board->name}};
    bool sized = false; // the ESP8266 tools do not report the size of the program
    for (const MemoryUsage& section : compiled.value().memory) {
        params.emplace_back(section.section + "_percent",
                            section.max > 0 ? std::to_string(section.size * 100 / section.max) : "?");
        sized = sized || section.section == "text";
    }
    if (options.port.empty()) {
        result.ok = true;
        result.message = tr(sized ? "build.compiled" : "build.compiled_no_size", language, params);
        return result;
    }

    notify(options, BuildStep::Uploading);
    const auto uploaded = cli.upload(sketch, *board, build, options.port);
    if (!uploaded.ok()) {
        return failure(tr(errorMessageKey(uploaded.error().code), language), uploaded.error().detail);
    }
    if (const Diagnosis diagnosis = diagnoseUpload(uploaded.value(), options.port);
        diagnosis.problem != Problem::None) {
        BuildResult failed = explain(diagnosis, language);
        failed.sketch = sketch;
        return failed;
    }
    result.ok = true;
    result.message = tr("build.uploaded", language, params);
    result.details += uploaded.value().out;
    return result;
}

} // namespace emboite::toolchain
