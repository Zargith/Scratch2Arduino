# s2a-cli

`s2a-cli` gives the Scratch2Arduino core on the command line: the same bundled `arduino-cli`, the same
code generator, validator, Live mode and friendly messages as the application. It is installed next
to the application and is handy to check a computer before a workshop, or to drive the toolchain
from a script. Examples of use: [README](../../README.md#check-the-toolchain-with-s2a-cli).

## Commands

```text
s2a-cli boards                                   supported boards
s2a-cli ports                                    plugged-in boards
s2a-cli bluetooth                                Bluetooth boards around (ESP32), as bt:<address> ports
s2a-cli setup [--board <id>]                     install the tools for a board (by default: the shipped boards)
s2a-cli board list|install <package>...|remove <package>   optional board packages (ESP32, ESP8266...)
s2a-cli generate <project>                       print the Arduino code of a project
s2a-cli wiring <project> [--svg <file>]          components to wire, their pins and the warnings
s2a-cli compile <folder|project> [--board <id>]  compile a sketch folder or a project
s2a-cli upload <folder|project> --port <port> [--board <id>]
s2a-cli live <project> --port <port> [--seconds <n>]   run the blocks live (Ctrl+C stops)
s2a-cli convert <file> --to cpp|python|javascript      rewrite a .ino/.cpp, .py or .js program
s2a-cli lib list|search <words>|install <name>[@<version>]|remove <name>   Arduino libraries
s2a-cli version
```

A project is a `.s2a` file or a `project.json` (the extension in any case); its board is used unless
`--board` is given. `compile` and `upload` run the validator on the blocks first, as Check and Upload
do in the application.

## Options

- `--board <id>` (`-b`), `--port <port>` (`-p`), `--lang fr|en`, `--to <language>`, `--svg <file>`,
  `--seconds <n>`, `--verbose` (`-v`).
- An option with a value also takes the `--board=uno` form. An empty or wrong value (`--board=`,
  `--seconds abc`) is refused and the message names the option.
- An argument that starts with `-` and is not an option (`--bord`, `--verbos`) is refused: it is
  never taken as the command or as a file name. `--` ends the options, so a file whose name starts
  with `-` goes after it: `s2a-cli generate -- -draft.s2a`.
- Messages are in the system language unless `--lang` is given; errors about the command line use
  the `--lang` given before them.

## Exit codes

| Code | Meaning |
|------|---------|
| 0 | done (`help` too) |
| 1 | the work failed: unreadable project, project whose own board is unknown, mistake in the blocks, file that cannot be read or written, compilation, upload, board that does not answer |
| 2 | wrong command line: unknown command or option, missing argument or option value, unknown `--board` |

On exit code 2 the usage goes to the error output; normal output goes to the standard output only.
A command that succeeds but cannot write its output (full disk, closed pipe) exits with 1.

## Live mode

The outputs of the board are turned off on every way out of `live`: the end of the blocks, Ctrl+C,
the end of `--seconds`, `SIGTERM`, a closed terminal (`SIGHUP`), a closed console on Windows, a link
error or an unexpected exception. When the board does not answer that reset, `live` says so and exits
with 1. A second Ctrl+C quits at once.

## Tests

`tests/` runs `s2a-cli` with good and bad arguments and checks the exit code and both outputs
(CTest label `s2a-cli`, no arduino-cli or board needed): `ctest --preset core-only -L s2a-cli`.
