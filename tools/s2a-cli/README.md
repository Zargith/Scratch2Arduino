# s2a-cli (command line tool)

`s2a-cli` gives the core library (`core/`) on the command line: list the boards and the ports, install
the tools of a board, print the Arduino code of a project, compile or upload a project or a sketch, run
the blocks in Live mode, and print the wiring a project needs. It is the same code the application
runs, so it is handy to test a project without the window. The CI uses it to compile every example and
the Live firmware for every board.

For the place of the tool in the whole program see
[docs/architecture.md](../../docs/architecture.md#1-the-parts-of-the-application). For the core
modules it calls, see [core/README.md](../../core/README.md).

## Build

The target `s2a-cli` is added when the root option `S2A_BUILD_CLI` is on (it is on by default):

```bash
cmake --preset debug
cmake --build --preset debug --target s2a-cli
```

The binary is produced in the build folder of the preset (`build/debug/...`). Run `s2a-cli help` (or
`s2a-cli --version`) to print the usage text of your build.

## Commands

A project is a `.s2a` file or a `project.json`; its board is used unless `--board` is given.

| Command | What it does |
|---|---|
| `boards` | the supported boards and their ids (for `--board`) |
| `ports` | the boards plugged in, with their ports |
| `bluetooth` | the Bluetooth boards around (ESP32), as `bt:<address>` ports |
| `setup [--board <id>]` | installs the tools of a board (by default: the boards shipped with the application, Arduino AVR; the optional packages come with `board install`) |
| `generate <project>` | prints the Arduino code of a project |
| `convert <file> --to <cpp\|python\|javascript>` | converts a program between the text languages |
| `wiring <project> [--svg <file>]` | the components to wire, their pins and the warnings; `--svg` writes the diagram |
| `compile <sketch\|project> [--board <id>]` | compiles a sketch folder or a project |
| `upload <sketch\|project> --port <port> [--board <id>]` | compiles and uploads |
| `live <project> --port <port> [--seconds <n>]` | runs the blocks live on the board (Ctrl+C stops) |
| `lib list`, `lib search <text>`, `lib install <name>`, `lib remove <name>` | the Arduino libraries |
| `board list`, `board install <id>...`, `board remove <id>` | the optional board packages |
| `version` | the version of the tool |

Options: `--board` (or `-b`), `--port` (or `-p`), `--lang fr|en` (the language of the messages),
`--verbose` (or `-v`).

The usage comment at the top of `main.cpp` lists the first commands only; the dispatch in `Cli::run`
(near the end of the file) has the full list above.

## Layout

| Path | Role |
|---|---|
| `main.cpp` | the whole tool: argument parsing (`parse`), one function per command (`*Command`), the messages |
| `CMakeLists.txt` | the `s2a-cli` executable, linked with `s2a_core` |

## Examples

```bash
s2a-cli boards
s2a-cli ports
s2a-cli generate examples/projects/blink/project.json
s2a-cli compile examples/projects/blink/project.json --board uno
s2a-cli upload examples/projects/blink/project.json --port /dev/ttyACM0 --board uno
s2a-cli wiring examples/projects/blink/project.json --svg wiring.svg
```

The example folders are in `examples/projects` (each holds a `project.json`). Serial port names
depend on the system.
