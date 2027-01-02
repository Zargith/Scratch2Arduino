# Developer guide

How Emboîte is put together, and the recipes for the most common contributions: a block, a
component, a board, a translation, an example or a tutorial. Read [CONTRIBUTING](../CONTRIBUTING.md)
first for the setup, conventions and branches, and [Architecture](architecture.md) for the diagrams
of the parts, folders, classes and flows (Check, Upload, Live, the virtual board, the life of a
block). Developer documentation is in English (project convention); user documentation is in French
and English.

## 1. The big picture

```
frontend/ (React + scratch-blocks)  ──bridge──▶  apps/webview (C++ host)  ──▶  core/ (emb_core)
   editor, dialogs, palette            window.emb_*       binds the calls          all the logic
                                                                                       │
                                     arduino-cli (compile, upload) ◀───────────────────┤
                                     firmware/emboite_live (Live mode) ◀── serial / TCP / Bluetooth
```

- **`frontend/`** is the block editor: React 19 + Mantine (theme copied from `tools-react-components`),
  `scratch-blocks` / Blockly 12. It is built with pnpm + Vite into one offline bundle the app loads from
  disk. It never does the real work: it converts the workspace to a project and calls the host.
  `src/App.tsx` lays out the editor; the parts with a life of their own are hooks in `src/hooks/`:
  `useProjectIO` (open, save, recent projects, the autosaved copy offered at start-up, the question
  before closing), `useAutosave` (the copy taken every 15 s), `useLiveSession` (Live mode: polling the
  board, sending edited blocks, step by step) and `useUpdater` (update check and install). They read the
  latest values of the editor through `useEffectEvent` rather than `eslint-disable` comments.
- **`apps/webview/`** is the native application: a [webview](https://github.com/webview/webview) window
  that loads the bundle (`src/main.cpp`). The `emb_*` functions, mirrored by `frontend/src/bridge.ts`,
  live in the `emb_bridge` library (`bridge/bridge.cpp`), which only sees the window through
  `HostWindow` (`bridge/host_window.hpp`): `emb_bridge_tests` drives it with a fake window, without a
  webview, and checks that every function of `bridge.ts` is bound. Long tasks run on worker threads
  and answer the promise when done.
- **`core/`** (`emb_core`, C++17, no GUI) holds everything else and is unit-tested with GoogleTest.
- **`tools/emboite-cli/`** exposes the core on the command line (`generate`, `compile`, `upload`, `live`,
  `wiring`, `ports`, `setup`...): handy to test without the GUI.
- **`firmware/emboite_live/`** is the Arduino sketch used by Live mode.

The same picture as diagrams, with the classes and the order of the calls:
[Architecture](architecture.md).

### Core modules (`core/include/emboite`, `core/src`)

| Module | Role |
|---|---|
| `project` (+ `archive.cpp`) | Project model, `project.json`, `.emboite` zip read/write, format versioning (projects of older versions, kept in `core/tests/data/old-projects`, must keep opening: add one there when the format changes) |
| `blocks` | Loads `blocks/catalog/*.json` (the block catalog) |
| `boards` | Loads `resources/boards/*.json` (pins, capabilities, FQBN, drawing) |
| `validator` | Rules run **only** on Check / Upload / Live; returns localized problems tied to block ids |
| `codegen` | Block tree -> Arduino C++ sketch (`.ino`) |
| `build` | Check / Upload pipeline: validate -> generate -> compile -> upload |
| `arduino_cli` | Wrapper around the bundled `arduino-cli`; `requiredLibraries` installs libraries from the `#include`s. `arduino-cli` always runs in the application's data folder, with its own `arduino-cli.yaml` (passed by `--config-file`, empty: the settings come from the environment), so no configuration file is read from the current folder or above; its environment sets `ARDUINO_LIBRARY_ENABLE_UNSAFE_INSTALL=false`, which refuses the library install options that take a URL or a local archive |
| `board_packages` | Optional board packages (`resources/board-packages.json`): state, size to download (read from the board indexes), install at the pinned version, removal with the archives only they used (listed before the removal); `toolsInstalled` / `isPlatformReady` tell a core whose install was cut short (listed by arduino-cli, tools missing): it is shown as not installed, Build and Live install it again, and the install removes the broken core first; the indexes are read once per `packageStates` call |
| `diagnostics` | Turns compiler / uploader output into friendly messages, mapped back to blocks |
| `live` | `LiveLink` (protocol client), `Interpreter` (runs the blocks on the computer), `Session`; `Pins` is all the interpreter knows of a board, `checkWiring` the Live wiring check |
| `simulator` | The virtual board (`sim::VirtualBoard`): answers the Live protocol like the firmware, through `sim::Connection` |
| `serial`, `network` | Serial ports, the serial monitor, TCP (Wi-Fi) and Bluetooth sockets; all are a `LineTransport` for `LiveLink` |
| `script` (+ `script_python.cpp`, `script_javascript.cpp`) | Python (pocketpy) and JavaScript (QuickJS) programs run on the computer with the `arduino` API, in Live mode |
| `usercode` | The functions and variables of the "My code" file, which become blocks |
| `convert` | Converts a program between C++, Python and JavaScript (My code, expert modes) |
| `wiring` (+ `wiring_svg.cpp`, `code_wiring.cpp`) | Components and pins used by the blocks (or by text code), warnings, breadboard SVG |
| `userdata` | Recent projects, autosave (one `autosave-<process id>` pair per window, `autosaved()` and `clearAutosave()` leave the running windows' copies alone), "My blocks" library (`readLibrary()` also says what could not be read, #305), settings; its files are written by `atomic_file`; the shared files are changed under `write.lock` |
| `atomic_file` (internal, `atomic_file.cpp`) | Durable writes: temporary file beside the target, flush to disk, rename over it; links and permissions kept. Used by `archive.cpp` (save) and `userdata.cpp` |
| `process` | Runs programs (arduino-cli, compilers) with time limits and cancellation; environment paths |
| `integrity` | SHA-256 checks of downloads against a release's `SHA256SUMS.txt` |
| `rosetta` | Rosetta 2 on Macs with an Apple chip: whether it is missing, its install |
| `i18n`, `resources` | `resources/i18n/{fr,en}.json` messages; the files embedded in the library |
| `result`, `version` | `Result<T>` / `Status` / `Error` with a translated message; the version from `CMakeLists.txt` |

### What happens on...

- **Check**: the frontend converts the workspace (`frontend/src/project/convert.ts`) and calls
  `emb_build` -> `build` runs the `validator`; on problems they come back with block ids (highlighted by
  the editor); otherwise `codegen` writes the sketch and `arduino_cli` compiles it; compiler errors go
  through `diagnostics`.
- **Upload**: the same, then `arduino-cli upload` to the chosen port (`emb_upload`).
- **Live**: `emb_live_start` validates, then `live::Session` connects to the port, checks the firmware
  greeting (`kHello`, uploads `firmware/emboite_live` when it is missing or older) and runs the
  `Interpreter`; each edit is validated (`Session::update` returns the first error, and the board keeps
  its previous blocks) before it is sent (`emb_live_update`); a command the board refuses (`! D 13`) does
  not stop the blocks, the snapshot message tells which one (`LiveLink::takeRefusal`); the frontend polls
  `emb_live_state` for the running blocks, variables and sensor values. `LiveLink::request` takes
  as the answer only a line of the kind its command gets (`ok`, `r <pin> ...` for `R <pin>`...) or
  an error (`! ...`): the late answer of a command that timed out is skipped, not taken for the next one.

## 2. Build and test

```bash
cmake --preset core-only && cmake --build --preset core-only && ctest --preset core-only   # core, bridge, emboite-cli
ctest --preset core-only -L emboite-cli                                                       # emboite-cli only (exit codes, outputs)
cmake --preset debug && cmake --build --preset debug                                      # the app (WebKitGTK 4.1 on Linux)

cd frontend && pnpm install && pnpm test && pnpm dev   # editor in a browser (host calls report they need the app)
cd frontend && pnpm lint && pnpm typecheck              # ESLint (React hooks rules) and TypeScript, as in CI
```

The GoogleTest programs are run once at build time to list their tests (`gtest_discover_tests`), with
`DISCOVERY_TIMEOUT 60`: the default 5 s made a busy Windows runner fail the build. Keep it on new test targets.

CI fails on any compiler warning (`-DEMBOITE_WARNINGS_AS_ERRORS=ON`, `/WX` with MSVC) and on the clang-tidy checks
of `tools/ci/clang-tidy-gate.yml` (the bug-finding families: `bugprone-*`, `performance-*`). The wider
`.clang-tidy` at the root is a guide for editors, not a gate. To run the gate locally (the version CI uses):

```bash
cmake -S . -B build/tidy -DEMBOITE_BUILD_WEBVIEW=OFF -DEMBOITE_BUILD_TESTS=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
pipx run clang-tidy==23.1.4 -p build/tidy --config-file=tools/ci/clang-tidy-gate.yml core/src/live.cpp
```

A `// NOLINTNEXTLINE(check-name): reason` is fine for a false positive; say why on the same line.

To catch memory errors and undefined behaviour (a time computation that overflowed in the Live handshake
was only found this way), run the core tests under the sanitizers from time to time:

```bash
cmake -S . -B build/san -DEMBOITE_BUILD_WEBVIEW=OFF -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=undefined" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build/san && ctest --test-dir build/san
```

Failures that only happen with a board are tested without one: `core/tests/test_live.cpp` has fake firmwares
(garbled lines, a board that stops answering, one unplugged in the middle of a session), and
`core/tests/test_serial_pty.cpp` runs the real serial port code against a pseudo-terminal pair on Linux
and macOS (lines cut anywhere, an unplugged board, a path that is not a serial port, a port that refuses any
later open, other programs included, and is freed when closed: `TIOCEXCL` does not refuse a program that
opened the port earlier, unlike the share mode 0 of Windows; a driver without `TIOCEXCL` (`ENOTTY` / `EINVAL`)
keeps a shared port). Where no pseudo-terminal can be made these tests are skipped, unless `EMBOITE_REQUIRE_PTY=1` is set (the Linux CI sets it) which fails them instead, so the serial layer is never skipped silently.
`core/tests/test_arduino_cli_fixtures.cpp` replays real outputs of the pinned arduino-cli
(`core/tests/data/arduino-cli-1.5.1/`: compile error, missing library or core, sketch too big, missing
port, port without permission) through the diagnosis to the fr / en message: capture them again when
arduino-cli is updated (the README of that folder says how).

`core/tests/parity/` checks that Live mode and the uploaded program behave alike: the code of some examples
is generated at build time and built for the computer with a fake Arduino core (`fake_arduino/`, a virtual
clock that prints every output change), then `emb_parity_tests` runs each one next to the Live interpreter,
both reading the same inputs (`parity_inputs.hpp`), and compares the changes of each pin, buzzer, servo and
serial line, and when they happen. To check another example, add it to `EMBOITE_PARITY_EXAMPLES` in
`core/tests/CMakeLists.txt` and a `TEST` in `test_parity.cpp` (the fake core may need the functions it uses).

Rules that both sides must keep (audit #288): a division by zero gives 0 (`emb_div` in the sketch);
"set pixel" with index 0 lights nothing (only "fill" sends index 0, which the board reads as "all");
the stepper rpm is rounded, then kept between 1 and 15; an OLED line is a number cut to a whole one and
kept between 1 and 8 (1 when it is not a number); in Python / JavaScript, `tone`, `noTone` and
`servoWrite` forget the cached pin mode so that the next write sets it again.

`tools/emboite-cli/tests/` runs `emboite-cli` itself (CTest label `emboite-cli`, a `cmake -P` script, so it works on
every OS) and checks its exit code (0 done, 1 failed, 2 wrong command line), what goes to stdout and to
stderr: add one `emb_cli_test(...)` line per case. These tests need neither arduino-cli nor a board, so
`compile` and `upload` check the project (and write the sketch) before they look for arduino-cli.

`parse()` (the command line reading) lives in `tools/emboite-cli/options.cpp` and has its own unit tests
(`tools/emboite-cli/tests/test_options.cpp`, what it keeps in `Options`, not only the exit codes).

The CI job `coverage` builds the bridge tests with `--coverage` and fails under 50% of the lines of
`apps/webview/bridge/` (55% when it was added, 23% before; the Windows only code, such as the update
download, is not counted on Linux). The in-app update downloads and starts through two functions given to
`detail::installVerifiedUpdate`, so the tests check with a fake downloader that a wrong hash never starts
the installer. Raise the floor when the coverage grows.

C++ tests follow the same rule: a test that stops a running program waits until the program has started (a file it creates or a line it prints), not for a fixed delay, so a slow runner does not make it flaky.

Golden tests (`core/tests/test_golden.cpp`) keep the sketch generated for every example (and for
`all-blocks` on every board) and every call the Live interpreter makes to the board while it runs them, in
`core/tests/golden/`. A change of the code generator or of the interpreter that changes one byte fails
them: when the change is wanted, run the tests with `EMBOITE_UPDATE_GOLDEN=1` and commit the new files with it,
so that the review shows the difference.

Frontend tests run in jsdom. `frontend/src/test/setup.ts` fills what jsdom lacks; `frontend/src/test/app.tsx`
mounts the whole editor against a fake host (`defaultHost()`, `installHost()`, `mountApp()`) and waits on
conditions (`waitUntil`) rather than fixed delays. `mountApp()` replaces `getComputedStyle` with the inline
style only while the editor is mounted (jsdom takes minutes to compute the cascade for Blockly), so a test of
the whole editor cannot check a value that comes from a stylesheet; only one editor can be mounted at a time.
Use `mounted.workspace()` for the Blockly editor of that mount, not the global `Blockly.getMainWorkspace()`.
Flows of the whole editor go in `App.flows.test.tsx`.

The core-only build downloads `arduino-cli` next to `emboite-cli`
(`build/core-only/tools/emboite-cli/`), so `emboite-cli compile <project.json> --board uno` compiles locally.
CI (`.github/workflows/ci.yml`) builds and tests the three OS with warnings as errors, runs the core tests under
ASan and UBSan, runs clang-tidy on the core, validates the block catalogs against their JSON schema, checks that the version is only written in
`CMakeLists.txt` (`tools/ci/version.sh --check`, the script every CI step reads the version with), lints,
type-checks and tests the frontend, compiles every example and the firmware for every board (`boards` job:
three legs side by side on Linux, by board family; macOS and Windows compile Blink and the firmware for the
Uno only), and
builds both installers. The packages are installed where they go: the `.deb` on Ubuntu, the `.rpm` in
Fedora 44 and openSUSE Tumbleweed containers (`rpm-install` job, after `build`, with the `packages-linux`
artifact; `tools/ci/rpm-install-test.sh`: files, libraries found by `ldd`, `emboite-cli version`, then removal;
the Tumbleweed leg is advisory). `Emboite_installer.sh` and the `Makefile` run on Ubuntu and
macOS (`install-scripts` job: install, update, uninstall; on macOS with `--no-deps` and `make uninstall`
removing the whole `.app`), and `Emboite_installer.sh --deps-only` runs in Fedora and Arch Linux
containers (`install-deps` job, advisory: the release does not wait for it), so a wrong name in the dnf
or pacman package list shows in the CI. To keep it fast, it caches the pnpm store, ccache (Linux and macOS builds) and,
on Linux, the board archives (keyed on the versions in `resources/board-packages.json`: changing one
downloads them again). A stale compiler cache is harmless: ccache checks every input. It also caches the
sources CMake fetches (`.fetchcontent/`, keyed on the CMake files that pin them with their SHA256; checked
when downloaded, not again when restored: a cache is only read by its branch, the pull requests based on it
and the runs of the default branch), the apt `.deb` files of
the Linux build (renewed each month and when `APT_PACKAGES` changes), ninja and ccache on macOS (official
universal binaries, pinned with their SHA256, instead of `brew install`, which could hang for the whole
job) and the Inno Setup installer (pinned with its SHA256). To update a pinned tool, change its version,
its SHA256 and its cache key together.

Working with Claude Code: [Claude Code setup](claude-code.md) lists the review agents and skills the
project uses, and the hooks in `.claude/` that require them before a pull request. It also explains
the `graphify` knowledge graph of the repository (`graphify-out/`, ignored by git), which Claude Code
queries to understand the code and the documentation, and the `ponytail` skill (smallest change that
solves the task), both versioned in `.claude/skills/`.

## 3. Recipes

### Add a block

The catalog format and its rules are described in [docs/block-catalog.md](block-catalog.md). In short:

1. Add the block to `blocks/catalog/<category>.json` (French and English `message` and `tooltip`). If it
   uses a component, set its `component` (see below).
2. **Code generation**: write its handler in `core/src/codegen.cpp` (a `write...` method for a statement,
   a `value...` method for a reporter or a boolean) and add its `type` to `statementHandlers()` or
   `valueHandlers()`; add a test in `core/tests/test_codegen.cpp`. Arduino functions the sketch needs
   (`emb_distance`, `emb_lcd_line`...) live in `resources/sketch-helpers/<name>.inc`: the handler asks for
   one with `helpers_.insert("<name>")`, a new file is added to `kHelperOrder`. A test checks that each
   file is in a golden sketch (`core/tests/golden/codegen`), and the CI compiles these sketches for every
   board. `digits` and `stepper` repeat code of the Live firmware: change both together.
3. **Live mode**: the same in the `Interpreter` (`core/src/live.cpp`): a `run...` or `value...` method,
   declared in `core/include/emboite/live.hpp`, and its `type` in the table. A `run...` method returns
   `false` when the script must wait. The `BlockHandlers` tests fail while a block of the catalog is
   missing from one of the four tables. If the board needs a new command,
   add it to `firmware/emboite_live/emboite_live.ino` (document it in the header comment), to `LiveLink`, and
   change `kHello` (`core/include/emboite/live.hpp`) so that older firmware is uploaded again.
4. **Validation**: if it can be misused (missing input, pin without the capability...), add a rule in
   `core/src/validator.cpp` with French and English messages + hint in `resources/i18n/*.json`, and a
   test in `core/tests/test_validator.cpp`.
5. **Libraries**: when the generated code includes an Arduino library, add its header to
   `requiredLibraries` (`core/src/arduino_cli.cpp`).
6. Use it in `examples/projects/all-blocks` (compiled for every board in CI and round-tripped by the
   frontend tests); `core/tests/test_examples.cpp` fails while a catalog block is missing from it.
7. Document it in the user guide's block table if it opens a new possibility.

The editor needs no change: the palette, the menus and the tooltips are built from the catalog.

### Add a call from the editor to the program

1. Bind it in `Bridge::bind()` (`apps/webview/bridge/bridge.cpp`): `bindSync` for a quick answer,
   `window_.bind` + `async` for slow work (dialogs, arduino-cli), `bindPortCall` when it uses the
   board's port. Throw `UserError` for a message the child should read.
   All three answer through `Bridge::answer`, which turns any exception (not only `std::exception`)
   into a message: an exception that left a callback or a thread would close the editor.
2. Add it to `HostFunctions` and `bridge` in `frontend/src/bridge.ts`. When its answer carries a
   project or a state the editor builds on, check it there (`frontend/src/payloads.ts`).
3. Test it in `apps/webview/bridge/tests/test_bridge.cpp` (`window_.call("emb_...", args)`). The
   contract test fails while a function is in one file and not the other.
   The tests cover the autosave, My blocks, recent projects, a build refused with its faulty blocks (a
   stand-in file in `EMBOITE_ARDUINO_CLI` is enough, nothing runs) and the shutdown while Live runs. Calls that
   open a dialog or start a board tool are tested on real computers, not with an empty request.

### Add a component (for the wiring diagram)

1. Describe it in `resources/components.json`: `name`, the `current` it draws (mA, for the USB power
   warning), its `connections` - each leg (`pin` text, `to` = an argument name of the block such as
   `PIN` or `TRIG_PIN`, or `5V`, `VCC` (the board voltage), `GND`, `SDA`, `SCL` - an optional `via` part such as a resistor, and a
   `short` label for the drawing) - and an optional `note`.
2. Set `"component": "<id>"` on the catalog blocks that use it.
3. Check the drawing: `emboite-cli wiring <project.json> --svg out.svg`; extend `core/src/wiring_svg.cpp` if
   the part needs its own picture, and add tests in `core/tests/test_wiring.cpp`. `core/tests/test_wiring_layout.cpp`
   draws every example, and all-blocks on every board, and fails when two parts are drawn on top of each other
   or a shape leaves the picture: use the part in all-blocks so that it is checked there.

### Add a board

1. Create `resources/boards/<id>.json`: `name`, `fqbn` and `platform` (as `arduino-cli` knows them),
   `voltage`, flash and RAM sizes, `builtinLed`, `digitalPins`, `analogPins`, `pwmPins`,
   `interruptPins`, `i2c`, `spi`, `usb` vendor:product ids (port detection) and a `drawing` (size,
   colour, headers in the order printed on the board; `"name|-"` marks a pin that must not be used).
   For an HC-05 / HC-06 module (`bluetoothModule`): `serialPorts` lists the hardware serial ports on two pins
   (`{ "port": 1, "rx": "19", "tx": "18" }` on the Mega) and `softwareSerialRx` the pins where SoftwareSerial
   can receive (left out when every pin can, as on the Uno). GPIO boards name their pins with an object
   (`{ "GP0": 0, ... }`, Pico; `{ "D1": 5, ... }`, NodeMCU); an on-board LED on no header gets its own pin
   (`"LED"`, Pico). The sketches use these names (`D1` is defined by the NodeMCU core), except with
   `"sketchPinNames": false`, when the core does not know them: the pin numbers are written instead (Pico:
   `GP13` becomes `13`).
2. Give it a package in `resources/board-packages.json` (every board must belong to one, the unit tests
   check it): an existing one when the board uses the same `platform`, else a new entry with its `id`, its
   `name` (fr, en), the `platform`, the `version` installed (pinned, so that every computer gets the same
   tools), the `indexUrl` of a core that Arduino does not publish (it becomes
   `ARDUINO_BOARD_MANAGER_ADDITIONAL_URLS`) and an `estimate` in bytes (`download` and `disk`, measured by
   installing it in an empty folder: `emboite-cli board install <id>` then `emboite-cli board list`). The Windows
   installer offers it as a task (`installer/windows/board-packages.cmake`), the settings and `emboite-cli
   board` list it. Only the Arduino AVR package is `shipped`: its archives come with the Windows installer
   (`-DEMBOITE_BUNDLE_ARDUINO_CORES=arduino:avr`). The `.deb`, `.rpm` and `Emboite_installer.sh` builds
   do not pass that option and the macOS bundle does not support it: there, the package is downloaded at the
   first Check, Upload or Live.
3. Make sure `firmware/emboite_live` compiles for it, and add it to the CI compile steps. A new USB vendor goes
   into the Linux rule `resources/linux/60-emboite.rules` (a test checks every `usb` vendor is
   there), plus a `usb` subsystem line when the upload goes through a USB device that is not a serial port
   (Pico BOOTSEL).
4. Add tests in `core/tests/test_boards.cpp` and, for a new family, an example project.

### Translate

- Interface texts: `frontend/src/i18n.ts` (editor) and `resources/i18n/{fr,en}.json` (core messages:
  validator, errors, Live). A test fails when a key is missing in one language.
- Blocks: `message`, `tooltip` and dropdown `label`s in `blocks/catalog/*.json`.
- Components: `resources/components.json`. Examples: `examples/projects/gallery.json`.
- Documentation: `docs/fr` and `docs/en` (same file names in both).

A new language needs a new key in each of these places plus the language switch in the editor; open an
issue first.

### Add an example project

1. Build it in the editor and save it, or write `examples/projects/<id>/project.json`.
2. Add its card to `examples/projects/gallery.json`, in the learner progression order (variants share
   one card).
3. Give it a breadboard picture, `wiring.png`, made by `tools/wiring/wiring.py` (Pillow 10.1 or newer:
   `pip install -r tools/wiring/requirements.txt`). Either the core draws it from the blocks (the
   editor's Wiring view): add the id to `CORE_DRAWN` in `tools/wiring/from_core.py`, it needs a built
   `emboite-cli` and Firefox; or draw it by hand: one function in `wiring.py`, registered in `EXAMPLES`.
   Then `python3 tools/wiring/wiring.py <id>` writes `wiring.png` (`--list` gives the names, `--out
   <folder>` writes elsewhere). Look at it. Tests: `python3 -m unittest discover -s tools/wiring`
   (every `wiring.png` must come from one of the two). The CI also lints the Python tools: `ruff check tools`
   and `mypy --ignore-missing-imports tools/wiring tools/ci` (versions in `tools/requirements-lint.txt`).
4. Projects are written in French. If it has variable or function names, texts typed in blocks (screen,
   phone words) or a **My code** file, write `examples/projects/<id>/en.json`: `names` and `texts` map each
   French name or text to its English one, `code` holds the whole My code file in English (with the same
   English names). The editor applies it when it opens the example in English.
5. Describe it in `examples/README.md` (parts and pins table).
6. `pnpm test` (frontend) checks that every folder has a card and that the editor opens it, and that an
   example opened in English keeps no French name, text or My code comment; CI compiles it.

### Write or update a tutorial

Tutorials live in `docs/fr/tutorials` and `docs/en/tutorials` with the same file names, one per step of
the learner progression, each matching a gallery example. Quote labels, block texts and messages exactly
as the application shows them (`frontend/src/i18n.ts`, the catalog, `resources/i18n`), link the example's
`wiring.png`, and keep the structure: goal / time / parts / circuit / steps / challenges / "if it does not
work". Update both languages in the same pull request.

## 4. Principles to keep

- **No errors while editing**: the editor never shows an error or a popup while the user builds; problems
  are reported on Check / Upload / Live only, with a friendly message, a hint and the block highlighted.
- **Logic in the core**, tested without a GUI; the frontend and the host stay thin.
- **Projects are forever**: never rename a released block `type` or argument `name`; a newer project
  format is refused with an "update" message rather than misread.
- **Offline first**: the app runs without a network once the board tools are installed.
- **Read the blocks through `workspaceNow()`** (`App.tsx`), never `editor.current.save()`: while a new Editor
  is being mounted (open, new, language switch) the ref is still the old one, and saving it would put its
  blocks over those just prepared.
- **French first, English second**, for every user-facing text.
- **A board that is off fails fast**: network connections wait with `poll()` on macOS and Linux (`select()`
  cannot take a descriptor of 1024 or more, and a signal is not "no answer") and on the write set on
  Windows, where they also wait on the except set (Winsock reports a refused connect there); each address
  gets its share of the time.
- **Uninstall leaves nothing of ours**: `cmake/EmboiteUninstall.cmake.in` removes the installed files, then
  the folders below the prefix that name Emboîte once they are empty; shared folders (`bin`,
  `share/applications`) always stay. `cmake --install` also installs it with a copy of the manifest
  (`share/emboite/uninstall.cmake`, inside the `.app` on macOS; `cmake/EmboiteInstallUninstaller.cmake.in`),
  so `make uninstall` and `Emboite_installer.sh --uninstall` work once the build folder is deleted.
  Both prefer that installed copy (root-owned after `sudo make install`) to the build folder's files.
  Before removing anything, the script checks every line of its manifest (#315): an absolute path
  strictly below the prefix, without `..`, whose nearest existing folder, links resolved, is still
  below the prefix; one bad line refuses the whole uninstall. `tools/ci/uninstall-guard-test.sh` tests
  it with a fake prefix (CMake only, run by the `install-scripts` CI job on Linux and macOS).
- **`make` works offline**: plain `make` configures a new build folder with `EMBOITE_BUILD_TESTS=OFF` (no
  GoogleTest download, pinned by `URL_HASH` when `make test` needs it); `make test` turns it on for that
  folder. Other downloads (webview, file dialogs, arduino-cli) happen once, at the first configure.
- **A program never crashes the application**: QuickJS has a memory limit and a stack limit (256 KB,
  below the 1 MB of a Windows thread); a test runs endless recursion in Python and JavaScript on a 512 KB
  thread. pocketpy (Python) is compiled through `core/third_party/emb_pocketpy.c`, which counts its
  memory (a garbage collection is asked for every 32 MB more, the program is stopped above 512 MB:
  `text.python_memory`; a list or text repeated or padded past the limit, `[0] * 10**9`,
  `'a'.ljust(10**10)`, `list(range(10**9))`, is refused before it is made, since pocketpy ends the
  application when malloc fails; `str.format` with a huge width is not checked) and checks the C stack before each call
  to a C function (`RecursionError` past 256 KB, for `str()` or `==` on data nested very deeply). The
  stop (Stop button or memory limit) skips every `except`, so `try: ... except: pass` in a loop cannot
  catch it. `json` and `pickle`, which recurse in C with no limit, and `pkpy.watchdog_begin/end`,
  which turned Stop off, are replaced by a function that raises `text.python_unavailable`. `detail::pythonTooNestedLine` refuses, before compiling, a
  statement with more than 400 bracket levels and chained operators (`text.python_too_nested`), which
  would overflow the compiler's stack; a bracket left open before a `def`, `return`, `while`... line is
  left to the compiler, which reports the syntax error there. Text from the compiler is read by hand (no `std::regex`, which recurses once per character) and
  numbers without `std::stoi` (it throws). The readers of "My code" (`core/src/usercode.cpp`) cut each
  value after `=` to 64 characters before their regexes, and skip a statement still longer than 2 000
  characters (a picture array of 20 000 bytes crashed them). The converter (`core/src/convert.cpp`)
  follows at most 100 levels of nesting and keeps expression trees at most 500 deep: deeper, the
  statement stays as a comment to convert by hand.
- **Live mode leaves the board quiet**: whatever ends a Live run (Stop, Ctrl+C, `SIGTERM`, a closed
  terminal, an error or an exception), the outputs are reset: `emboite-cli live` holds its `LiveLink` with a
  guard that calls `reset()` on every return.
- **Several windows share one user data folder**: each window writes only its own autosave, and changes
  the shared files (recent projects, "My blocks" library) only under `write.lock` (`FolderLock` in
  `core/src/userdata.cpp`). A new read-modify-write of a file of that folder takes the lock too. The bridge
  numbers the autosave, clear and save calls (`autosaveTicket_`, `autosaveApplied_` in `bridge.cpp`), so a late
  autosave never brings back a copy that a save already cleared. Tests: `core/tests/test_userdata.cpp`.
  No single-instance guard is needed: the per-window copies replace it. A copy that cannot be removed
  (a locked file) is told to the user by `useAutosave` (`status.autosave_clear_failed`).
- **Never replace a file without asking**: save dialogs go through `chooseSaveFile`
  (`apps/webview/bridge/bridge.cpp`), which asks again when it adds the extension to the typed name.
- **The page never chooses a file to read or write**: a path sent by the editor is used only when it is a
  recent project (`emb_open_recent`, and `emb_save` for an `.emboite` file, `detail::isSavableWithoutAsking`:
  an absolute path without `.` or `..`); any other file goes through a native dialog, so a bug in the
  page cannot overwrite a file. A project restored from the autosave whose file left the 10 recent
  projects is saved through the dialog the first time.
- **No markup reaches the page unsanitized**: what goes through `dangerouslySetInnerHTML` (the
  documentation rendered by `marked`, the simulator's board drawing) is cleaned by DOMPurify first
  (`frontend/src/sanitize.ts`: `safeHtml`, `safeSvg`), even though both come from us today. Text shown
  to the user goes through React (escaped); never build HTML from a project or library string.
- **The page checks what the host answers**: answers that carry a project or the Live state go
  through `frontend/src/payloads.ts` (`checkOpened`, `checkAutosaved`, `checkLiveSnapshot`) in
  `bridge.ts` (the project itself only loosely, with `isProject`: the core reads and checks it in full);
  an answer of another shape becomes a `HostAnswerError`, shown as "The application sent
  an unexpected answer" with the function's name, instead of breaking the editor further on.
- **Only the bundled script runs in the page**: the build adds a Content-Security-Policy to
  `dist/index.html` (`frontend/src/csp.ts`, plugin in `vite.config.ts`) whose `script-src` holds only the
  SHA-256 hash of the inlined bundle: HTML injected by mistake (an `onerror` attribute, a `<script>`)
  cannot run code and reach the bridge. A new network call, image source or font needs its origin added
  there. The webview's own scripts (bridge functions, answers) are not concerned.
- **The CI cannot leak the signing certificate or release the wrong commit** (#314): the Windows signing step
  runs only on a push to `main`, which keeps normal pull requests from signing. A pull request of this repository
  that edits `ci.yml` could still read the secrets: before a certificate is added, put it in an environment
  limited to `main` with required reviewers (repository settings, to do then). On `main` each commit has its own concurrency group, so the run of the commit that bumps `VERSION`
  is never replaced by a newer pending one, and the release job fails when the tag of `VERSION` exists on
  another commit (a push to `main` without a bump). `ctest` has `--timeout 300` on every OS, and the
  pinned tools are `check-jsonschema==0.40.0` and `pillow==12.1.1`. The bridge coverage floor job already existed.
- **Signing** (prepared, inactive): the `windows-installer` job has two alternatives, both only on a push to
  `main`: a certificate (`WINDOWS_CERTIFICATE`, `signtool`) and the free SignPath Foundation service
  (`HAS_SIGNPATH`: the unsigned installer is uploaded as an artifact of the run, SignPath signs it and the
  step "Use the signed installer" checks `Get-AuthenticodeSignature` is Valid before it replaces the built
  file, so the tests and the release use the signed one). It is not tested until the project is accepted.
  The policy page SignPath asks for is `docs/code-signing-policy.md`. Linux packages and the other files
  are not signed by a key: their build provenance attestation (below) is their proof.
- **Nothing downloaded runs unchecked**: each release publishes `SHA256SUMS.txt` (release job of
  `ci.yml`), and the in-app update checks the installer against it (`emboite::integrity::verifyFile`)
  in a new temporary folder before Windows runs it as administrator. A source build without Node.js
  checks the prebuilt frontend archive against the same list (or `-DEMBOITE_FRONTEND_SHA256=<hash>`,
  `cmake/EmboiteFrontend.cmake`). That list proves the download is intact, not who made it: the release
  files and `SHA256SUMS.txt` carry a build provenance attestation for that
  (`gh attestation verify <file> -R Zargith/Scratch2Arduino`). The repository is to be renamed `Emboite`: the
  update and the links accept both names (`bridge_helpers.cpp`), and no new repository may take the old name,
  which would break GitHub's redirection. The update (#308) also: installs only a release
  strictly newer than the running version (`isNewerRelease`, so a crafted request cannot install an older
  one), allows one update at a time, only removes `Emboite-update*` folders older than a day, holds
  the installer and the list (no write or delete) and checks them again just before the start, treats a
  refused administrator prompt as "cancelled" (a message, no browser download), and lets the editor close
  the program with `emb_quit` after asking again about changes made during the download (the installer
  waits for the program to close). Still accepted: no signature (#174).
- **Every downloaded dependency is pinned**: FetchContent archives have a `URL_HASH`, actions are pinned by
  commit SHA (Dependabot updates them), Inno Setup by version, and every board package of
  `resources/board-packages.json` has a `version`, the shipped Arduino AVR core included (the seed installs
  exactly that one). A computer without the seed (macOS, or a build without it) installs that version from
  Arduino's index the first time: bump the pins by hand when a new core is wanted, and check that the
  version is still in the index (`arduino-cli core search arduino:avr --all`).
- **Accessible to every child**: the page language follows the chosen one (`<html lang>`), a state is never
  told by colour only (the status message has an icon and a title word, Problem, Done or Info; the LEDs of the
  virtual board say "on" or "off" in their name and have an outline when off), text that keeps arriving is a live region (the serial monitor is a `role="log"`), and the virtual board has one polite `role="status"` region that tells the LEDs that changed, at most every 1.5 s (#325). Reduced motion is honoured (`respectReducedMotion` in the Mantine theme, the simulator transition under `prefers-reduced-motion: no-preference`); the toolbar is a `role="toolbar"`; the dark theme keeps 3:1 for the Blockly flyout buttons and scrollbars.
- **Tutorial locks hold**: locking a block clears Blockly's undo history (`frontend/src/locks.ts`), since
  undo replays edits whatever the locks.
- **Generated code computes in `double`**, as Scratch does: an `int` is 16 bits on AVR boards (Uno, Nano,
  Mega), so `analogRead(A0) * 100` would wrap to a negative number. Add, subtract and multiply cast their
  first operand to `double`, divide already did. Python and JavaScript translated to C++ (`convert.cpp`)
  follow the same rule (#289): their whole numbers become `long`, `*` of two `int` is computed in `long`
  and `/` divides exactly (`(float)`), as in Live.
- **Stopping a program stops what it started** (#294): arduino-cli runs avrdude, esptool and the compilers as
  children, so killing it alone left an avrdude holding the serial port after the upload timeout. When
  `process::run` stops a program (timeout, `Canceller`, `stopAllPrograms`) it first kills the programs that
  descend from it: on Linux and macOS from one snapshot of `ps`, on Windows through a Job object the program is
  put in (`TerminateJobObject`; no kill-on-close, a program that ends on its own leaves what it started).
  The Windows part is only compiled by the CI; `StopsWhatAStoppedProgramStarted` tests the POSIX one.
- **Failed builds keep the block warnings** (#302): `BuildResult::warnings` and `warningBlockIds` are also filled when
  the compiler fails. Known limit: an error reported in `<name>.ino.cpp` (the prototypes arduino-cli generates)
  has no block, since that file has no `#line` mapping to the blocks; the message still reaches the child.
- **Findings of the Copilot review of the 1.4.0 release PR** (#420 to #424): a text argument is saved by the editor
  as an input (`inputs.NAME.value`), never a field, so the board Wi-Fi password is read with
  `live::boardPasswordOf` (input first, then the old field) by the validator and Live; a test converts the My
  code of every example variant to C++ and refuses a C++ keyword as a name (`short` in the English advanced Blink);
  `AutosaveTracker.beginSave/endSave` hold the autosaves while a manual save runs, then the edits made meanwhile
  are copied; `detectedBoard(current, found, port)` takes the board of the chosen port, not of the first one
  listed; `run-installer.ps1` ends the whole process tree on a timeout (`taskkill /T`).
- **Libraries without a network** (#301): `listLibraries(fqbn)` runs `lib list --fqbn <board>`, because without a
  board arduino-cli leaves out the libraries of the board package (Servo, LiquidCrystal of `arduino:avr`), and
  Check, Upload and Live pass the project's board, so a servo project builds in a room without internet.
  `installLibraries` goes on to `lib install` when `update-index` fails but `library_index.json` is already
  there, as `installPlatform` does for the board index.
- **The project given at start-up** (#309): `startupFileFrom` (`apps/webview/bridge`) takes the first argument that is
  not an option (`--help`, the `-psn_...` of old macOS versions) as an absolute path, and `fileUrl` writes a Windows
  network install (`//server/share/...`) as `file://server/share/...`. On macOS the Info.plist
  (`apps/webview/macos/Info.plist.in`) declares the `.emboite` document type and `macos_open_files.mm` receives
  the Apple Event of a double click in Finder (registered before the window is created, because the webview library starts the application inside its constructor; a file that arrives before the bridge exists is held until it does).
  The file is kept like the start-up one; when the editor already runs, the host calls `eval` to send it the
  `emb-open-file` event and the editor asks for the project (and asks before replacing unsaved changes).
  Not tested on a Mac yet (listed in the README hardware section).
- **The main window never leaves the page** (#311): every page loaded there gets the `window.emb_*` bridge. The
  sanitizer drops the `href` of any link to another site (`frontend/src/sanitize.ts`, so the docs keep no
  clickable external link), and `installNavigationGuard` (`frontend/src/navigationGuard.ts`, started in
  `main.tsx`) cancels a click, a middle click or Enter on a link that is not a fragment of the page. No
  filter exists in the native host: webview/webview has no navigation callback, and WebKitGTK `decide-policy`
  or WebView2 `NavigationStarting` would each need platform code that CI cannot exercise.
- **A shared project can bring code** (#312): opening a project that has "My code" or a text program shows an
  info notice (`status.opened_with_code`, `hasUserCode` in `frontend/src/project/convert.ts`), and Check and Upload
  refuse a C++ file whose `#include` (or `__has_include`) reaches outside the sketch, with an absolute
  path or `..` (`usercode::unsafeIncludeLine`: it also reads `#embed`, `__has_include`, `.incbin`, continued lines and comments, and refuses an operand built by a macro; a careful guard, not a sandbox; `text.unsafe_include`), so that the compiler's messages cannot
  show a file of the computer.
- **Files the user opens are untrusted**: read JSON with `emboite::detail::parseUntrustedJson`
  (`core/src/json_input.hpp`, refuses text nested too deep), and read each field with `find` plus a type
  check, never `json::value()`, which throws when a field has another type. What can be repaired is repaired
  rather than refused: a second variable or function with the same id is dropped (the first is kept), a
  thumbnail too large is left out of the saved file. A file a user opens may start with a UTF-8 byte order mark
  (Windows Notepad adds one to `project.json`): `archive.cpp` drops it before parsing.
- **Saves never leave a half-written file**: write saved files only through `emboite::detail::writeFileAtomically`
  (`core/src/atomic_file.hpp`: temporary file, `fsync`, rename), never through a plain stream on the final path.
  `project.json` numbers are finite: infinity and NaN are saved as 0 (JSON has no such numbers).
- **No `std::regex` on text of unknown size**: it recurses once per character in libstdc++ and MSVC, so
  a long compiler message or a minified sketch overflowed the stack. Compiler messages and typed sketches
  are read by hand (`parseCompilerLine`, `explainCompilerMessage`, `definesFunction` in `build.cpp`, which
  also skips comments and strings).
- **Every validator rule has a test**: rules loop up to `Rule::Count`, so a new rule without French and
  English messages fails `EveryRuleHasMessagesInBothLanguages`.
- **The child gets a friendly message, the helper gets the reason**: a bridge call that fails with a
  core `Error` goes through `failWith` / `userErrorFor` (`apps/webview/bridge/bridge.cpp`), which writes
  the detail (path, system message, arduino-cli text) to stderr (for `ProcessFailed`, whose causes the
  child cannot guess, its first line is also shown in parentheses after the message). The bridge language follows
  `emb_save_settings` at once (`language_` is atomic), so calls that do not send it answer in the new one.
- **No call from the editor may end the program**: a synchronous bind goes through `Bridge::bindSync`
  (`apps/webview/bridge/bridge.cpp`), which turns any exception into a rejected promise with a friendly
  message (details on stderr); a call that can take a while (opening a port, starting or stopping Live)
  goes through `Bridge::bindPortCall`: one thread runs these calls one after the other, in call order. A stopped Live session is torn down off the UI thread, and whatever
  needs its port again (new Live session, upload, serial monitor) waits for that teardown.
  The worker threads (`Bridge::async`) and the Live session thread (`Session::runGuarded`, `core/src/live.cpp`) catch every exception, not only the standard ones: an exception that leaves a thread ends the whole program. A worker answers with the generic error message; a Live session goes to the Failed state with it.
- **Closing the app never hangs**: a `detail::ShutdownWatchdog` started at the top of `~Bridge` ends the process
  (`std::_Exit(1)`, with a message) when the workers are still not joined after 60 s (a download, a Wi-Fi setup or a Bluetooth
  search cannot be cancelled); the user's data is written as it changes. `~Bridge` sets `closing_`, which closes the open file dialogs (each one
  is waited for with `detail::waitForAnswer`, never with a bare `pfd::...::result()`). Once the Live
  outputs are switched off, it calls `emboite::process::stopAllPrograms()`, which stops the programs started
  by `process::run` (a compile, a query) and makes `run` start no new one; their `Output` has `cancelled`
  set. A `Command` with `mustFinish` (arduino-cli upload, board package or library install, Rosetta
  install) is left to finish: a half-flashed board or a half-installed package would be broken.
  The index updates (`core update-index`, `lib update-index`) are not `mustFinish`: they are done again
  next time, and they have 5 minutes at most (`kIndexTimeout`, `arduino_cli.cpp`); after a stopped index
  update, `installPlatform` starts no install.
  A caller that must stop its own programs gives them a `process::Canceller` (`Command::canceller`):
  `Canceller::cancel()` ends them the same way, and `run` then starts none of them, not even a
  `mustFinish` one. Stop in Live mode uses it while the firmware is uploaded (`Session::stop`): the
  compile stops at once (arduino-cli is killed; the compilers it started end on their own), an
  upload already started finishes, and the session ends as Stopped.
  A connection to a board always has a time limit: a call that the system only offers as blocking (the
  Bluetooth `connect()` of Windows) runs through `network::detail::finishBefore`, which stops waiting at
  the deadline and lets its helper thread close the socket when the call returns. The name lookup of a
  Wi-Fi address (`getaddrinfo`, which can take 5 to 30 s for a `.local` name) counts in the same time limit:
  `network::detail::resolveBefore` runs it on a helper thread that is left behind at the deadline.
  A board package install is a `mustFinish` command with `Command::cancellable` set and its canceller given:
  `process::Canceller::cancel()` stops it (the bridge call `emb_board_package_cancel` does this for the install
  under way; `Bridge::bind` keeps that canceller in `packageCanceller_`), while stopAllPrograms() still leaves it
  alone. `toolchain::installBoardPackage` removes a platform the cancelled install created (nothing was there
  before) and keeps one that was already installed (an update); the bridge answers `cancelled: true`, which the
  editor shows calmly, not as an error.
  `ArduinoCli::installPlatform` runs `core install` with a watch (`runInstallWatched`): a thread measures the bytes
  written under the downloads and `packages` folders every 5 s, fills `InstallProgress` (read by
  `emb_board_package_progress`, shown under the Cancel button), relays the user's Cancel to the command, and stops an
  install that wrote nothing for 10 minutes (`timedOut`, diagnosed as a time limit) instead of a fixed 30 minutes.
  `setInstallWatch` shortens both delays for the tests.
- **No question is left unanswered**: one question at a time in the editor (`frontend/src/promptSlot.ts`):
  showing another one answers the open one with "cancel". A second request while one is asked (unsaved
  changes before an update) waits for the same answer, and module-level handlers are only cleared by the
  editor that set them.
- **Text that is not UTF-8 never throws**: JSON written for files or for the editor is dumped with
  `error_handler_t::replace` (a Latin-1 name, board output or compiler text becomes U+FFFD). Environment
  paths are read with `emboite::process::environmentPath` (UTF-16 on Windows, so an accented user name works).
