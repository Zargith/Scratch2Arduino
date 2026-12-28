#include "options.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>

namespace emboite::cli {

namespace {

/// Options followed by a value ("--board uno" or "--board=uno").
bool takesValue(const std::string& name) {
    return name == "--board" || name == "-b" || name == "--port" || name == "-p" || name == "--lang" ||
           name == "--to" || name == "--svg" || name == "--seconds";
}

/// "--help" and "--version" in place of the command ("emboite-cli --help").
bool isCommandOption(const std::string& arg) {
    return arg == "--help" || arg == "-h" || arg == "--version";
}

/// Stores the value of an option of takesValue(); false when it is wrong (not a number of seconds).
bool setOption(Options& options, const std::string& name, const std::string& value) {
    if (name == "--board" || name == "-b") {
        options.boardId = value;
        options.boardGiven = true;
    } else if (name == "--port" || name == "-p") {
        options.port = value;
    } else if (name == "--lang") {
        options.language = emboite::languageFromLocale(value);
    } else if (name == "--to") {
        options.to = value;
    } else if (name == "--svg") {
        options.svg = value;
    } else { // --seconds
        char* end = nullptr;
        options.seconds = std::strtod(value.c_str(), &end);
        if (end == value.c_str() || *end != '\0' || !std::isfinite(options.seconds) || options.seconds < 0) {
            return false;
        }
    }
    return true;
}

} // namespace

/// A missing, empty or wrong option value is kept in badOption, an unknown option ("--bord",
/// "--verbos") in unknownOption, to be refused: never taken as the command or a file name.
/// "--" ends the options.
Options parse(const std::vector<std::string>& args) {
    Options options;
    bool optionsEnded = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        const bool looksLikeOption = !optionsEnded && arg.size() > 1 && arg[0] == '-';
        const auto equals = arg.rfind("--", 0) == 0 ? arg.find('=') : std::string::npos;
        const std::string name = looksLikeOption ? arg.substr(0, equals) : arg;
        if (looksLikeOption && takesValue(name)) {
            const bool hasValue = equals != std::string::npos || i + 1 < args.size();
            const std::string value = !hasValue ? std::string{}
                                      : equals != std::string::npos ? arg.substr(equals + 1)
                                                                    : args[++i];
            if ((value.empty() || !setOption(options, name, value)) && options.badOption.empty()) {
                options.badOption = name;
            }
        } else if (looksLikeOption && arg == "--") {
            optionsEnded = true;
        } else if (looksLikeOption && (arg == "--verbose" || arg == "-v")) {
            options.verbose = true;
        } else if (looksLikeOption && !(options.command.empty() && isCommandOption(arg))) {
            if (options.unknownOption.empty()) {
                options.unknownOption = arg;
            }
        } else if (options.command.empty()) {
            options.command = arg;
        } else {
            options.positional.push_back(arg);
        }
    }
    return options;
}

} // namespace emboite::cli
