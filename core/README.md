# core (emb_core)

`emb_core` is the C++17 static library that holds all the logic of Emboîte: the project model
and `.emboite` files, the block catalog, the validator, the Arduino code generator, the toolchain wrapper
around arduino-cli, the board database, the Live mode (protocol, interpreter, session), the virtual
board and the text-language runtimes. It has no GUI code: the application (`apps/webview`) and the
command line tool (`tools/emboite-cli`) both call it, and the tests run it without a window.

For the modules and the flows see [docs/architecture.md](../docs/architecture.md). For how to add a
block, a board or a component, see [docs/developer-guide.md](../docs/developer-guide.md).

## Layout

| Path | Role |
|---|---|
| `include/emboite/` | public headers, one per module (`build.hpp`, `live.hpp`, `project.hpp`...). The namespace is `emboite::<module>` |
| `src/` | the sources of the modules, one `.cpp` per header; `json_input.hpp`, `project_format.hpp` and `atomic_file.hpp` are internal |
| `src/script_python.cpp`, `script_javascript.cpp` | the Python (pocketpy) and JavaScript (QuickJS) runtimes of `script` |
| `third_party/` | `emb_pocketpy.c`, the glue for the embedded pocketpy interpreter |
| `tests/` | GoogleTest suites (`test_*.cpp`), `golden/` (expected sketches and Live traces), `parity/` (generated sketch against a fake Arduino core), `data/` (old project files, arduino-cli output fixtures) |
| `CMakeLists.txt` | the `emb_core` target (alias `emboite::core`) and the embedding of the data files |

The JSON data of the project (`blocks/`, `resources/`, the sketch helpers and the Live firmware) is
compiled into the library by `emb_embed_resources` (`core/CMakeLists.txt`), so the program needs no
data folder next to it. Third-party libraries used by the target: nlohmann/json, miniz, reproc++,
pocketpy and QuickJS.

## Build and test

The presets are in the root `CMakePresets.json`. The `core-only` preset turns off the application
(`EMBOITE_BUILD_WEBVIEW=OFF`), so it needs no GUI library:

```bash
cmake --preset core-only
cmake --build --preset core-only
ctest --preset core-only
```

Tests are GoogleTest targets: `emb_core_tests` (from `tests/test_*.cpp`, found by
`gtest_discover_tests`), `emb_parity_tests` (sketch against Live behaviour) and `emb_process_helper`.
The CI also runs them under ASan and UBSan and checks the sources with clang-tidy (see the CI job
list in [docs/architecture.md](../docs/architecture.md#14-ci-and-releases)).

## Entry points

- `include/emboite/project.hpp`: `project::Project`, `project::load` and `project::save`, `kFormatVersion`.
  (The `.emboite` zip is in `src/archive.cpp`; `save` writes it through `src/atomic_file.cpp`.)
- `include/emboite/build.hpp`: `toolchain::buildProject` (the Check and Upload pipeline), `BuildOptions`, `BuildResult`.
- `include/emboite/validator.hpp`: `validation::validate`, the rules run on Check, Upload and Live only.
- `include/emboite/codegen.hpp`: `codegen::generate`, which turns the blocks into a `Sketch`.
- `include/emboite/live.hpp`: `live::LiveLink` (protocol client), `live::Interpreter` (runs the blocks),
  `live::Session` (one Live run, with its `State`).
- `include/emboite/arduino_cli.hpp`: `toolchain::ArduinoCli` (compile, upload, libraries, ports).
- `include/emboite/simulator.hpp`: `sim::VirtualBoard`, the Live firmware answered in memory.
- `include/emboite/convert.hpp`: `convert::convert` between C++, Python and JavaScript.

## Rules that matter here

- Functions that can fail return `Result<T>` or `Status` (`result.hpp`) with a translated message
  (`i18n`, fr and en); the caller decides how to show it.
- Project and user data files are read with `parseUntrustedJson` (`src/json_input.hpp`), which is
  used by `project.cpp` and `userdata.cpp`.
- Every external program and network call has a time limit, and a stop from the app (`process::stopAllPrograms`)
  ends the ones that are not `mustFinish`. The index updates of arduino-cli are not `mustFinish` (5 minutes at
  most); a Wi-Fi address is looked up within the connection time limit (`network::detail::resolveBefore`).
  The "Closing the app never hangs" rule of the developer guide lists the details.
- Files are saved with `emboite::detail::writeFileAtomically` (`src/atomic_file.hpp`): a temporary file of
  its own beside the target, flushed to the disk, then renamed over it. `archive.cpp` (`project::save`)
  and `userdata.cpp` both use it; never write a saved file through a plain stream on its final path.
  Symbolic links are followed and kept, and the permissions of the old file are kept (POSIX).
- `project.json` numbers must be finite: infinity and NaN are saved as 0 (`finite()` in `project.cpp`), and
  a `null` number is read as its default, so files written before that fix still open.
- Block and board data come from `blocks/` and `resources/`: add a block there, not in the code only.
  The developer guide lists the other places a block needs (validator, codegen, Live, tests).
