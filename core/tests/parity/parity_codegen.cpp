// Writes the Arduino code of a project for the parity test: <project.json> <out.cpp>.
#include "emboite/codegen.hpp"
#include "emboite/project.hpp"

#include <exception>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) try {
    if (argc != 3) {
        std::cerr << "usage: " << argv[0] << " <project.json> <out.cpp>\n";
        return 2;
    }
    const auto project = emboite::project::load(argv[1]);
    if (!project.ok()) {
        std::cerr << argv[1] << ": " << project.error().detail << "\n";
        return 1;
    }
    std::ofstream out(argv[2], std::ios::binary);
    out << "#include \"Arduino.h\"\n" << emboite::codegen::generate(project.value()).source;
    return out ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << "\n";
    return 1;
}
