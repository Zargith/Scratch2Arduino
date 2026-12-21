#pragma once

#include "s2a/arduino_cli.hpp"

#include <filesystem>
#include <string>
#include <vector>

/// Private folders for tests that use a fake arduino-cli: ArduinoCli creates its data folder before
/// every command, so they must be somewhere writable.
inline s2a::toolchain::Directories testDirectories() {
    const auto root = std::filesystem::temp_directory_path() / "s2a-test-arduino";
    return {root / "data", root / "downloads", root / "user"};
}

/// The arguments of a command without the trailing `--config-file <path>` that ArduinoCli adds.
inline std::vector<std::string> withoutConfigFile(std::vector<std::string> args) {
    if (args.size() >= 2 && args[args.size() - 2] == "--config-file") {
        args.resize(args.size() - 2);
    }
    return args;
}
