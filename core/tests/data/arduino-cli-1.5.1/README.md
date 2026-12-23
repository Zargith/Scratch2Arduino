# Captured outputs of arduino-cli 1.5.1

Real runs of the pinned arduino-cli (`cmake/EmboiteArduinoCli.cmake`) with the core `arduino:avr` 1.8.8, with
the flags the app passes (`--json --no-color`, `--fqbn arduino:avr:uno`, `--build-path` / `--input-dir`).
`core/tests/test_arduino_cli_fixtures.cpp` replays them. For each run: `<name>.out` (stdout), `<name>.err`
(stderr) and `<name>.code` (exit code).

| Run | Sketch or port |
|---|---|
| `compile-typo` | `pinMod(13, OUTPUT);` |
| `compile-missing-library` | `#include <NoSuchLibrary.h>` |
| `compile-sketch-too-big` | a 31000-byte `PROGMEM` array on an Uno |
| `compile-missing-core` | an empty data directory (no `arduino:avr`) |
| `upload-port-missing` | a port that does not exist |
| `upload-port-denied` | a port the user cannot open (Linux, not in the `dialout` group) |

Paths were replaced by `/home/eleve/...` and `/dev/ttyACM0`; `builder_result` keeps only
`executable_sections_size`, the one part the app reads. When the pinned version changes, capture
them again the same way (an isolated `ARDUINO_DIRECTORIES_DATA`) and rename the folder.
