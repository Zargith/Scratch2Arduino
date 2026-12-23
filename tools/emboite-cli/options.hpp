#pragma once

#include "emboite/boards.hpp"
#include "emboite/i18n.hpp"

#include <string>
#include <vector>

/// Command line of emboite-cli, read apart from the commands so that the tests can call it (audit #326).
namespace emboite::cli {

struct Options {
    std::string command;
    std::vector<std::string> positional;
    std::string boardId{emboite::BoardDatabase::kDefaultBoardId};
    std::string port;
    Language language = emboite::detectSystemLanguage();
    bool verbose = false;
    bool boardGiven = false;
    double seconds = 0; ///< live: stop after this many seconds (0 = until Ctrl+C).
    std::string svg;    ///< wiring: also write the diagram to this SVG file.
    std::string to;     ///< convert: target language (cpp, python, javascript).
    std::string unknownOption; ///< first argument starting with "-" that is not an option (refused).
    std::string badOption;     ///< first option whose value is missing, empty or wrong (refused).
};

/// A missing, empty or wrong option value is kept in badOption, an unknown option ("--bord",
/// "--verbos") in unknownOption, to be refused: never taken as the command or a file name.
/// "--" ends the options.
[[nodiscard]] Options parse(const std::vector<std::string>& args);

} // namespace emboite::cli
