# Architecture

Diagrams of how Emboîte is put together: the parts of the application, the folders and files
that hold them, the main classes, and what happens on Check, Upload and Live. The
[developer guide](developer-guide.md) gives the recipes (add a block, a board, a component...) and the
principles; this page is the map to read first. The diagrams are written in
[Mermaid](https://mermaid.js.org/), which GitHub draws; in another viewer they read as plain text.

Names in the diagrams are the real ones: a box such as `live::Session` is a class of the code, a box
such as `core/src/build.cpp` is a file.

## Contents

1. [The parts of the application](#1-the-parts-of-the-application)
2. [The repository](#2-the-repository)
3. [Core modules](#3-core-modules)
4. [Main classes](#4-main-classes)
5. [Check and Upload](#5-check-and-upload)
6. [Live mode](#6-live-mode)
7. [The virtual board](#7-the-virtual-board)
8. [The life of a block](#8-the-life-of-a-block)
9. [Text languages: My code and the expert modes](#9-text-languages-my-code-and-the-expert-modes)
10. [Project files](#10-project-files)
11. [The editor (frontend)](#11-the-editor-frontend)
12. [The bridge and its threads](#12-the-bridge-and-its-threads)
13. [Tests](#13-tests)
14. [CI and releases](#14-ci-and-releases)
15. [Installation](#15-installation)

## 1. The parts of the application

One native program (`apps/webview`) opens a window with a system webview. The window shows the block
editor (`frontend/`), bundled offline inside the program. The editor does no real work: it calls the
C++ program through the bridge (`window.emb_*` functions), and the C++ program does everything with
the core library (`core/`, `emb_core`). The core drives `arduino-cli` to compile and upload, and talks
to the *Emboîte live* firmware (`firmware/emboite_live`) in Live mode, over USB, Wi-Fi or Bluetooth, or to a
virtual board drawn on the screen. `arduino-cli` always runs from the application's data folder, with its own
configuration file, never from the folder of the project (details in the developer guide, `process` and `arduino_cli`).

```mermaid
flowchart LR
    subgraph app["Emboîte (one program)"]
        direction LR
        fe["Block editor<br/>frontend/ (React, scratch-blocks)"]
        host["Webview host<br/>apps/webview/src/main.cpp"]
        bridge["Bridge<br/>apps/webview/bridge (emb_bridge)"]
        core["Core library<br/>core/ (emb_core, C++17)"]
        fe -- "window.emb_* calls (promises)" --> bridge
        host -- "loads the bundle, owns the window" --> fe
        host --> bridge
        bridge --> core
    end
    cli["emboite-cli<br/>tools/emboite-cli"] --> core
    core -- "compile, upload, libraries, board packages" --> acli["arduino-cli<br/>(bundled)"]
    acli -- "flashes the sketch" --> board[("Arduino board")]
    core -- "Live protocol: USB serial, Wi-Fi (TCP), Bluetooth" --> fw["Emboîte live firmware<br/>firmware/emboite_live"]
    fw --- board
    core -- "same protocol, in memory" --> vb["Virtual board<br/>sim::VirtualBoard"]
```

- **Upload** turns the blocks into an Arduino sketch, compiles it and flashes it: the board then runs
  alone.
- **Live** keeps the program on the computer: the core runs the blocks and sends each pin change to the
  firmware, so a change of the blocks takes effect at once.
- **Simulation** is Live mode with the virtual board in place of the firmware.
- **emboite-cli** gives the same core on the command line (generate, compile, upload, live, wiring, ports,
  board packages): handy to test without the window, and used by the CI.

## 2. The repository

```mermaid
flowchart TB
    root(("Emboite/"))
    root --> apps["apps/webview<br/>native program: window (src/) and bridge (bridge/)"]
    root --> core["core/<br/>emb_core: include/emboite, src, tests, third_party"]
    root --> fe["frontend/<br/>block editor: src/, built by Vite into one bundle"]
    root --> blocks["blocks/<br/>catalog/*.json (the blocks), schema/"]
    root --> res["resources/<br/>boards/, board-packages.json, components.json,<br/>i18n/, sketch-helpers/, icons/, linux/"]
    root --> fw["firmware/emboite_live<br/>Live mode sketch"]
    root --> ex["examples/projects<br/>example projects, gallery.json, wiring.png"]
    root --> tools["tools/<br/>emboite-cli, wiring (pictures), ci (scripts)"]
    root --> inst["installer/windows, Emboite_installer.sh,<br/>Makefile, cmake/"]
    root --> docs["docs/<br/>fr/ and en/ (users), developer docs"]
```

| Folder | What it holds | Read by |
|---|---|---|
| `apps/webview/src` | `main.cpp`: the window (`WebviewWindow`), loading `index.html` | the program |
| `apps/webview/bridge` | `Bridge` (every `emb_*` call), `HostWindow` (what the bridge needs from a window), its tests | the program, `emb_bridge_tests` |
| `core/include/emboite`, `core/src` | the core modules (section 3) | the program, emboite-cli, tests |
| `core/tests` | GoogleTest suites, golden files, parity tests, test data (old projects, arduino-cli outputs) | `ctest` |
| `core/third_party` | pocketpy glue (`emb_pocketpy.c`) | the core |
| `frontend/src` | React components, hooks, `bridge.ts`, `project/convert.ts`, `blocks/` (Blockly definitions), `tour/`, `theme/` | the bundle |
| `blocks/catalog` | one JSON file per block category: shape, arguments, fr/en texts, component | core and frontend (one source of truth) |
| `resources/boards` | one JSON file per board: pins, capabilities, FQBN, drawing | core and frontend |
| `resources/board-packages.json` | board packages (Arduino AVR shipped by the Windows installer, the others optional), pinned versions | core, installers |
| `resources/components.json` | parts for the wiring diagram: legs, current, resistors | core (`wiring`) |
| `resources/i18n` | core messages, fr and en | core (`i18n`) |
| `resources/sketch-helpers` | Arduino functions written into sketches (`emb_distance`...) | core (`codegen`) |
| `firmware/emboite_live` | the Live mode firmware and its protocol (header comment) | core (embedded, uploaded when missing) |
| `examples/projects` | example projects, `gallery.json`, `en.json` names, `wiring.png` | frontend, tests, CI |
| `tools/wiring` | `wiring.py` (hand-drawn pictures), `from_core.py` (core-drawn pictures) | maintainers, CI |
| `installer/windows` | Inno Setup script and its CMake helpers | CI (`windows-installer` job) |
| `cmake/` | frontend bundle, resources embedding, arduino-cli download, uninstall | CMake |

The JSON data of `blocks/` and `resources/`, the sketch helpers and the firmware are compiled into
`emb_core` (`emb_embed_resources` in `core/CMakeLists.txt`): the program needs no data folder next to
it.

Each main folder has its own README with its layout, its build and test commands and its entry
points: [core](../core/README.md), [apps/webview](../apps/webview/README.md),
[frontend](../frontend/README.md), [firmware/emboite_live](../firmware/emboite_live/README.md) and
[tools/emboite-cli](../tools/emboite-cli/README.md).

## 3. Core modules

Each module is a header in `core/include/emboite` and a source in `core/src`. An arrow means "uses"
(includes the header of). The modules at the bottom know nothing about the others.

```mermaid
flowchart TB
    subgraph flows["Flows"]
        build["build<br/>Check / Upload pipeline"]
        live["live<br/>LiveLink, Interpreter, Session"]
    end
    subgraph program["Program"]
        validator["validator<br/>rules, friendly problems"]
        codegen["codegen<br/>blocks to sketch"]
        convert["convert<br/>C++ / Python / JavaScript"]
        usercode["usercode<br/>My code declarations"]
        script["script<br/>Python and JavaScript runtimes"]
        wiring["wiring (+ wiring_svg, code_wiring)<br/>parts, pins, breadboard SVG"]
    end
    subgraph boardside["Boards and tools"]
        acli["arduino_cli<br/>compile, upload, libraries"]
        pkgs["board_packages<br/>optional packages"]
        diag["diagnostics<br/>compiler output to messages"]
        sim["simulator<br/>virtual board"]
        net["network<br/>TCP, Bluetooth"]
        serial["serial<br/>ports, line transport, monitor"]
        rosetta["rosetta<br/>Rosetta 2 on Apple chips"]
    end
    subgraph base["Data and base"]
        project["project (+ archive)<br/>model, .emboite files"]
        blocks["blocks<br/>block catalog"]
        boards["boards<br/>board database"]
        userdata["userdata<br/>recent, autosave, My blocks, settings"]
        process["process<br/>runs programs"]
        integrity["integrity<br/>SHA-256 checks"]
        resources["resources<br/>embedded files"]
    end
    build --> validator & codegen & usercode & script & diag & acli & pkgs
    live --> validator & codegen & usercode & script & wiring & sim & net & serial & diag & pkgs
    validator --> blocks & usercode & live
    codegen --> convert & usercode & resources & blocks
    wiring --> blocks & resources
    script --> boards & project
    acli --> process & pkgs
    pkgs --> resources
    rosetta --> process & pkgs
    sim --> serial & boards
    net --> serial & process
    userdata --> process & project
    blocks --> boards & resources
    boards --> resources
    project --> boards
```

`result` (the `Result<T>`, `Status` and `Error` types with their translated messages), `i18n` and
`version` are used almost everywhere and are left out of the arrows. Three headers live in `core/src`
rather than in the public folder: `json_input.hpp` (`parseUntrustedJson`, for every file a user opens),
`project_format.hpp` (format details shared by `project.cpp` and `archive.cpp`) and `atomic_file.hpp`
(`writeFileAtomically`, the durable write used by `archive.cpp` and `userdata.cpp`).

| Module | Role | Main types and functions |
|---|---|---|
| `project` (+ `archive.cpp`) | project model, `project.json`, `.emboite` files, format versions | `Project`, `Block`, `Script`, `Variable`, `Function`, `UserCode`, `toJson`, `fromJson`, `toArchive`, `fromArchive` |
| `blocks` | block catalog loaded from `blocks/catalog` | `BlockCatalog`, `BlockDefinition`, `HandledBlocks` |
| `boards` | board database loaded from `resources/boards` | `BoardDatabase`, `Board`, `Pin` |
| `validator` | rules run on Check, Upload and Live only | `validation::validate`, `Issue`, `Rule` |
| `codegen` | block tree to Arduino sketch | `codegen::generate`, `Sketch`, `Generator` (internal class of `codegen.cpp`, with its handler tables) |
| `build` | Check / Upload pipeline | `toolchain::buildProject`, `BuildOptions`, `BuildResult`, `BuildStep` |
| `arduino_cli` | wrapper around the bundled arduino-cli | `ArduinoCli`, `requiredLibraries`, `DetectedPort` |
| `board_packages` | optional board packages: state, size, install, removal, repair of an interrupted install | `BoardPackages`, `BoardPackage`, `PackageState` |
| `diagnostics` | compiler / uploader output to friendly messages, mapped to blocks | `diagnoseInstall`, `diagnoseCompile`, `diagnoseUpload`, `Diagnosis` |
| `live` | Live mode: protocol client, interpreter, session | `LiveLink`, `Interpreter`, `Session`, `Pins`, `checkWiring` |
| `simulator` | the virtual board, answering like the firmware | `sim::VirtualBoard`, `sim::Connection` |
| `serial` | serial ports (later opens by other programs refused; a port held elsewhere gives `PortBusy`), line transport, serial monitor | `LineTransport`, `SerialPort`, `Monitor`, `LineBuffer` |
| `network` | Wi-Fi (TCP) and Bluetooth sockets | `SocketConnection`, `BluetoothDevice` |
| `script` (+ `script_python.cpp`, `script_javascript.cpp`) | Python (pocketpy) and JavaScript (QuickJS) runtimes with the `arduino` API | `script::Module`, `Api`, `Host`, `script::check` |
| `usercode` | functions and variables of the My code file, which become blocks | `usercode::declarations`, `Declaration`, `usesUserCode` |
| `convert` | converts programs between C++, Python and JavaScript | `convert::convert`, `Converted` |
| `wiring` (+ `wiring_svg.cpp`, `code_wiring.cpp`) | parts and pins used by blocks or by text code, warnings, breadboard SVG | `wiring::plan`, `Plan`, `Component`, `Warning` |
| `userdata` | recent projects, autosave (one pair per window), My blocks library, settings | `userdata::Store`, `SavedBlocks`, `LibraryContents`, `Settings` |
| `i18n` | fr / en messages of the core | `Translator`, `tr` |
| `resources` | files embedded at build time | `resources::find`, `resources::list` |
| `process` | runs programs, cancellation, environment | `process::run`, `Command`, `Output`, `Canceller` |
| `integrity` | SHA-256 and `SHA256SUMS.txt` checks of downloads | `integrity::verifyFile`, `sha256File` |
| `rosetta` | Rosetta 2 state and install on Apple chips | `rosetta::missing`, `rosetta::install` |
| `result` | errors with a translated message | `Result<T>`, `Status`, `Error`, `ErrorCode` |
| `version` | version from `CMakeLists.txt` (`version.hpp.in`) | `version::kString`, `kMajor`, `kMinor` |

## 4. Main classes

### Live mode: one interpreter, any board

The interpreter only knows the board through `Pins`. `LiveLink` implements `Pins` by sending the
firmware protocol over a `LineTransport`, and a transport can be a serial port, a socket (Wi-Fi or
Bluetooth) or the virtual board. The same interpreter therefore drives a real board, a board over the
air and the simulation; emboite-cli (`live` command) and the tests use it too, the tests with fake `Pins`
or fake firmwares.

```mermaid
classDiagram
    direction LR
    class Pins {
        <<interface>>
        +setMode(pin, mode)
        +digitalWrite(pin, high)
        +analogWrite(pin, value)
        +digitalRead(pin)
        +analogRead(pin)
    }
    class LiveLink {
        +handshake(timeout, cancel)
        +request(command)
        +takeError()
    }
    class LineTransport {
        <<interface>>
        +writeLine(line)
        +readLine(timeout)
    }
    class SerialPort
    class SocketConnection {
        +openTcp(address, port, timeout)
        +openBluetooth(address, timeout)
    }
    class SimConnection["sim::Connection"]
    class VirtualBoard["sim::VirtualBoard"] {
        +answer(command)
        +state()
        +press(pin, down)
        +setAnalog(pin, value)
    }
    class Interpreter {
        +step(now)
        +setPaused(paused)
        +statementHandlers()
        +valueHandlers()
    }
    class UserCode {
        <<interface>>
    }
    class Module["script::Module"]
    class Session {
        +snapshot() Snapshot
        +stop()
        +opener() Opener
        +arduinoCliFlasher() Flasher
    }
    Pins <|.. LiveLink
    LineTransport <|.. SerialPort
    LineTransport <|.. SocketConnection
    LineTransport <|.. SimConnection
    LiveLink --> LineTransport : sends the protocol over
    SimConnection --> VirtualBoard : answers with
    Interpreter --> Pins : drives
    Interpreter --> UserCode : My code blocks
    UserCode <|.. Module
    Session --> LiveLink : creates
    Session --> Interpreter : creates and steps
    Session --> LineTransport : opens with its Opener
```

`Pins` has one method per kind of output or sensor (servo, tone, screens, NeoPixel, matrix, stepper,
DHT, ultrasonic...); only the first ones are drawn above. `checkWiring` (`core/src/live.cpp`) also takes
a `Pins`: before the interpreter starts, it samples the inputs the blocks use and warns about a button
or a sensor that looks unplugged (Live wiring check).

### The window and the bridge

```mermaid
classDiagram
    direction LR
    class HostWindow {
        <<interface>>
        +bind(name, callback)
        +resolve(id, ok, result)
        +dispatch(work)
    }
    class WebviewWindow["WebviewWindow (src/main.cpp)"]
    class FakeWindow["fake window (bridge tests)"]
    class Bridge {
        +bind()
        -bindSync(name, handler)
        -bindPortCall(name, handler)
        -async(id, work)
    }
    class Session["live::Session"]
    class VirtualBoard["sim::VirtualBoard"]
    class Monitor["serial::Monitor"]
    class Store["userdata::Store"]
    HostWindow <|.. WebviewWindow
    HostWindow <|.. FakeWindow
    Bridge --> HostWindow : binds every emb_* call on
    Bridge --> Session : live_
    Bridge --> VirtualBoard : simBoard_
    Bridge --> Monitor : monitor_
    Bridge --> Store : user_
```

### The program pipeline

```mermaid
classDiagram
    direction LR
    class Project["project::Project"] {
        board
        scripts
        variables
        functions
        userCode
        library
    }
    class BlockCatalog {
        +builtin()
        +find(type)
    }
    class Board {
        pins
        fqbn
        platform
        drawing
    }
    class Generator["codegen Generator (internal, codegen.cpp)"] {
        +statementHandlers()
        +valueHandlers()
        +assemble() Sketch
    }
    class ArduinoCli {
        +compile(sketch, board, build)
        +upload(sketch, board, build, port)
        +installLibraries(names)
        +detectPorts()
    }
    class Diagnosis {
        problem
        messages
    }
    Generator --> Project : reads
    Generator --> BlockCatalog : block definitions
    Generator --> Board : pin names
    ArduinoCli --> Board : FQBN
    ArduinoCli ..> Diagnosis : output read by diagnostics
```

## 5. Check and Upload

Check validates the blocks, writes the sketch and compiles it; Upload does the same, then flashes the
board (`toolchain::buildProject`, with a port for Upload). Problems found by the validator come back
tied to block ids, which the editor highlights; the editor itself never shows an error while the child
builds. Compiler errors are mapped back the same way (`blocksAt` in `build.cpp`): a line is the block whose
code starts there, and on a line shared by a hat (or "forever") and its first block, it is that inner block.

```mermaid
sequenceDiagram
    autonumber
    actor Child
    participant Editor as Editor (App.tsx)
    participant Conv as project/convert.ts
    participant Bridge as Bridge (bridge.cpp)
    participant Build as build.cpp
    participant Val as validator
    participant Gen as codegen
    participant CLI as ArduinoCli
    participant Diag as diagnostics
    Child->>Editor: Check (or Upload)
    Editor->>Conv: workspaceToProject()
    Conv-->>Editor: project.json
    Editor->>Bridge: emb_build(project) or emb_upload(project, port)
    Bridge->>Build: buildProject (worker thread)
    Build->>Val: validate(project, catalog, board)
    alt problems
        Val-->>Build: issues (block ids, fr/en message, hint)
        Build-->>Editor: BuildResult with problems
        Editor-->>Child: message, faulty block highlighted
    else no problem
        Build->>Gen: generate(project, catalog, board)
        Gen-->>Build: sketch (.ino) and block lines
        Build->>CLI: core install (first build of a family), libraries (from the #includes)
        Build->>CLI: compile(sketch, board)
        CLI-->>Diag: compiler output
        Diag-->>Build: Diagnosis, mapped back to blocks
        opt Upload
            Build->>CLI: upload(sketch, board, port)
            CLI-->>Diag: uploader output
        end
        Build-->>Editor: BuildResult ok, memory use, warnings
        Editor-->>Child: Done
    end
```

- The progress steps (`BuildStep`: installing tools, installing libraries, compiling, uploading) are
  reported to the editor while they run.
- A project written as text: C++ is compiled as typed (only `setup` and `loop` are checked first);
  Python and JavaScript run on the computer, so Check only reads them (`script::check`) and Upload
  refuses them.
- A My code file in Python or JavaScript beside the blocks is converted to C++
  (`codegen::withCppUserCode`) and compiled with the blocks; compiler errors in it point at its lines.

## 6. Live mode

```mermaid
sequenceDiagram
    autonumber
    actor Child
    participant Editor as Editor (useLiveSession)
    participant Bridge
    participant Session as live::Session (its thread)
    participant LL as LiveLink
    participant FW as Emboîte live firmware
    participant Interp as Interpreter
    Child->>Editor: Live
    Editor->>Bridge: emb_live_start(project, port)
    Bridge->>Session: checks the board and port, then starts it
    Session->>Session: Opener: serial port, TCP, Bluetooth or virtual board
    Session->>LL: handshake()
    LL->>FW: ?
    alt no greeting or an older protocol
        Session-->>Editor: state needs_firmware
        Editor-->>Child: replace the board's program with the Live firmware?
        Child->>Editor: yes
        Editor->>Bridge: emb_live_start(..., mayUploadFirmware)
        Session->>Session: Flasher: arduino-cli uploads firmware/emboite_live (state flashing)
    end
    FW-->>LL: Emboîte protocol version
    Session->>Session: checkWiring() samples the inputs (wiring hints)
    Session->>Interp: new Interpreter(project, catalog, board, link, My code module)
    loop about every 10 ms
        Session->>Interp: step(now)
        Interp->>LL: digitalWrite, analogRead, servo...
        LL->>FW: D 13 1, A 0, S 9 90...
        FW-->>LL: ok, a 0 512...
    end
    loop while Live runs
        Editor->>Bridge: emb_live_state()
        Bridge-->>Editor: snapshot: running blocks, variables, readings, output, wiring hints
        Editor->>Bridge: emb_live_update(project) when a block changes
        Bridge->>Session: validates it (refused: the board keeps the previous blocks, the editor is told why), then the next project is taken between two steps
    end
    Child->>Editor: Stop
    Editor->>Bridge: emb_live_stop()
    Bridge->>Session: stop (torn down off the UI thread), every output off (X)
```

- **The protocol** is plain text, one command per line at 115200 baud: `M` pin mode, `D` digital
  write, `P` PWM, `R` / `A` reads, `T` tone, `S` servo, `U` ultrasonic, `H` DHT, `L` / `C` / `O` screens,
  `N` NeoPixel, `G` LED matrix, `F` 4-digit display, `Q` stepper, `X` all off. ESP boards add `W`
  (Wi-Fi), `V` and `Z` (board password), `I` (network state), and the phone lines `B` and `Y`;
  boards with an HC-05 / HC-06 module add `J` and `K` (module pins and settings).
  Stop is felt at once whatever the board is doing: `LiveLink::setStop` makes the wait for an
  answer end within 100 ms, a long `Q` move is sent in pieces of half a second (the firmware turns
  the motor in a blocking loop and cannot hear even `X` meanwhile), and the wiring check looks at the
  stop flag between samples. The full list is the
  header comment of `firmware/emboite_live/emboite_live.ino`. The greeting `kHello` (`EMB 12`, in
  `core/include/emboite/live.hpp`) is checked at the handshake: a command change must bump it, so that an
  older firmware is uploaded again.
- **`uploadFirmware`** installs the board tools and libraries, compiles and uploads the Live firmware.
  A failed step gives a generic error code and, in `details`, the diagnosis in the user's language
  (no network, port busy, ...) followed by a blank line and the raw tool output; the dialogs that
  install the firmware show the first paragraph.
- **`LiveLink::request`** takes as the answer only a line of the kind its command gets, or an error
  (`! ...`): the late answer of a command that timed out is skipped. A `! <command letter><pin>...` answer
  (the board refused, e.g. `! D 13` for a pin it does not have) is kept by `LiveLink::takeRefusal`: the
  blocks go on, and the snapshot message says which command was refused.
- **Edits are validated**: `Session::update` runs the same validation as Live start (not for Python or
  JavaScript) and returns the first error in words instead of queuing the project; the editor then shows
  it and the board keeps its previous blocks. The same checks as the start are shared in
  `Session::startRefusal` (C++ program, My code in C++, phone blocks over Bluetooth, board password);
  `emb_live_update` answers `{ok:false, message, blockIds}` and the editor highlights those blocks.
- **One owner per port**: under `liveMutex_` the bridge keeps the ports an upload or the flash of the Live
  firmware (`PortMark`, used by `emb_upload` and `openLiveOverUsb`) is using; Live start, the serial monitor
  and another upload answer "port busy" there, and only the Live session holding that port is stopped. A
  session on the virtual board or on another board goes on.
- **Step by step**: `emb_live_pause` and `emb_live_step` make the interpreter run one block at a time
  (`Interpreter::setPaused`, `stepOnce`); paused is a flag of the snapshot, not a state.
- **Over the air**: ESP32 / ESP8266 boards are reached over Wi-Fi (TCP, port `network::kLivePort`,
  3333), other boards through an HC-05 / HC-06 module (Bluetooth serial). On the ESP boards, the
  firmware header says that a Wi-Fi or Bluetooth computer must send `Z <password>` first (after `?`)
  before any other command is taken.

The states of a session (`Session::State`), as the snapshot reports them to the editor:

```mermaid
stateDiagram-v2
    [*] --> Connecting : emb_live_start
    Connecting --> NeedsFirmware : no Live firmware, not agreed yet
    NeedsFirmware --> [*] : the editor asks the child
    Connecting --> NeedsPasswordConfirm : project sets the board's Wi-Fi password, over USB, not agreed yet
    NeedsPasswordConfirm --> [*] : the editor asks the user to confirm
    Connecting --> Flashing : firmware missing or older, agreed
    Flashing --> Connecting : uploaded
    Connecting --> Running : greeting received
    Running --> Running : emb_live_update (new blocks, refused blocks keep the old ones)
    Running --> Finished : every script ended
    Finished --> Running : an edit starts the blocks again
    Connecting --> Failed : port busy, no answer, wrong password
    Flashing --> Failed : upload failed
    Running --> Failed : board unplugged
    Finished --> Failed : board unplugged (a probe every 2 s notices it)
    Running --> Stopped : emb_live_stop
    Finished --> Stopped : emb_live_stop
    Failed --> [*]
    Stopped --> [*]
```

## 7. The virtual board

```mermaid
flowchart LR
    subgraph editor["Editor"]
        simui["Simulator.tsx, SimBoard.tsx<br/>draws the board, buttons, sliders"]
        simts["simulation.ts<br/>state to drawing"]
    end
    subgraph bridge["Bridge"]
        start["emb_live_start on the virtual board"]
        state["emb_sim_state"]
        input["emb_sim_input"]
    end
    subgraph core["Core"]
        session["live::Session"]
        link["LiveLink"]
        conn["sim::Connection<br/>(a LineTransport)"]
        vb["sim::VirtualBoard<br/>pins, servos, screens, sounds"]
    end
    start --> session --> link --> conn --> vb
    vb -- "VirtualBoard::State as JSON" --> state --> simts --> simui
    simui -- "press, analog value, distance" --> input --> vb
```

The virtual board answers each protocol line as the firmware would (`VirtualBoard::answer`), so the
blocks, step by step and the Python / JavaScript programs run on it with no special case in the
interpreter. The bridge makes a new `VirtualBoard` for each simulated session and gives the session an
Opener that returns a `sim::Connection` to it.

## 8. The life of a block

A block is described once, in the catalog. Four places then handle it, and tests fail when one of them
forgets it.

```mermaid
flowchart TB
    cat["blocks/catalog/category.json<br/>type, shape, arguments, fr/en texts, component"]
    schema["blocks/schema/catalog.schema.json<br/>checked by the CI data job"]
    cat -. validated by .-> schema
    cat --> fecat["frontend/src/catalog.ts<br/>import.meta.glob of the catalog"]
    fecat --> defs["frontend/src/blocks/definitions.ts<br/>Blockly blocks, toolbox, menus"]
    defs --> ws["Blockly workspace"]
    ws --> conv["project/convert.ts<br/>workspace to project.json"]
    cat --> bc["emboite::BlockCatalog<br/>embedded in emb_core"]
    conv --> pj["project.json"]
    pj --> val["validator<br/>rules per block"]
    pj --> gen["codegen: statementHandlers(), valueHandlers()"]
    gen --> helpers["resources/sketch-helpers/*.inc<br/>Arduino functions the sketch needs"]
    gen --> ino["sketch (.ino)"]
    pj --> interp["Interpreter: statementHandlers(), valueHandlers()"]
    interp --> fwcmd["firmware command<br/>a new one: emboite_live.ino and kHello"]
    pj --> wir["wiring: resources/components.json<br/>parts, pins, breadboard"]
    bc --> val & gen & interp & wir
    subgraph tests["Tests that catch a forgotten block"]
        t1["test_block_handlers.cpp<br/>codegen and Live handle every catalog block"]
        t2["test_examples.cpp<br/>all-blocks uses every block"]
        t3["test_golden.cpp<br/>sketches and Live traces unchanged"]
        t4["parity tests<br/>sketch and Live behave alike"]
        t5["test_resources.cpp<br/>every helper is in a golden sketch"]
    end
    gen -.-> t1 & t3 & t5
    interp -.-> t1 & t3 & t4
    cat -.-> t2
```

## 9. Text languages: My code and the expert modes

```mermaid
flowchart LR
    subgraph proj["Project"]
        blocksP["blocks"]
        mycode["My code file<br/>C++, Python or JavaScript"]
        whole["whole-program text mode<br/>(expert)"]
    end
    mycode --> decl["usercode::declarations()<br/>functions and variables"]
    decl -- "emb_code_declarations" --> mcblocks["My code blocks in the palette<br/>call, result, read, set"]
    mcblocks --> blocksP
    subgraph upload["Upload"]
        cpp["C++ My code: compiled with the sketch"]
        tocpp["Python / JavaScript My code:<br/>codegen::withCppUserCode (convert)"]
    end
    subgraph livem["Live mode"]
        mod["script::Module<br/>pocketpy (Python), QuickJS (JavaScript)"]
        api["script::Api: arduino.digitalWrite()...<br/>calls the Interpreter's Pins"]
    end
    mycode --> cpp & tocpp
    mycode --> mod --> api
    whole -- "C++" --> cpp
    whole -- "Python / JavaScript: Live only" --> mod
    blocksP -- "read-only C++ view" --> view["emb_generate: CodeView.tsx"]
    conv2["convert: emb_convert<br/>C++ to Python / JavaScript and back"] --- whole
```

The runtimes are boxed in: memory and stack limits, a stop that no `except` catches, and readers that
refuse text nested too deeply before compiling (see "A program never crashes the application" in the
[developer guide](developer-guide.md#4-principles-to-keep)).

## 10. Project files

```mermaid
flowchart LR
    subgraph emboite["project.emboite (zip)"]
        pjson["project.json<br/>format scratch2arduino-project, formatVersion"]
        code["code file named in project.json<br/>for example program.py"]
        thumb["thumbnail (PNG, size-capped)"]
    end
    pjson --> model["project::Project<br/>read with parseUntrustedJson, each field type-checked"]
    code --> model
    thumb --> model
    model -- "toArchive" --> emboite
    emboite -- "fromArchive" --> model
```

- `formatVersion` 1 is a blocks-only project, 2 holds the code inline, 3 (`kFormatVersion`) names a code
  file in the archive. A project of a newer format is refused (`ErrorCode::UnsupportedVersion`); the
  editor then asks the user whether to open it anyway. Older projects (kept in
  `core/tests/data/old-projects`) must keep opening.
- What can be repaired is repaired when reading rather than refused: a second variable or function
  with the same id is dropped and the first kept (`project.cpp`), a thumbnail over the size limit is
  left out (`archive.cpp`, `kMaxThumbnailSize`).
- The thumbnail shown in the recent projects list is read straight from the file (`thumbnailOf`): miniz
  reads the zip directory and that one entry through a callback, so the whole project is not loaded.
- Saves are durable: `archive.cpp` and `userdata.cpp` write through `atomic_file.cpp` (a temporary file of
  its own beside the target, flushed to the disk, F_FULLFSYNC on macOS, then renamed over the old file), so a
  crash or a power cut during a save keeps the previous file. A symbolic link is followed and kept, the
  permissions of the old file are kept (POSIX), and a project save needs its folder to exist (only user data
  creates folders).
- Numbers in `project.json` are written finite: infinity and NaN become 0. A `null` number is read as its
  default, so files written before that change still open. A `project.json` that starts with a UTF-8 byte
  order mark (Windows Notepad) is read without it.
- Autosave (every 15 s) and the recent projects list are kept by `userdata::Store` in the user's data
  folder (`defaultDirectory()`: `EMBOITE_USER_DIR` when set, else `%APPDATA%\Emboite`,
  `~/Library/Application Support/Emboite`, or `$XDG_CONFIG_HOME/emboite` (`~/.config/emboite`)).
  A `recent.json` that cannot be read is renamed to `recent.json.bad` before the next project is added, so a
  damaged list is kept for a look instead of being overwritten; a failed update is logged, never an error for the save.
- Each window (process) has its own autosave pair, `autosave-<process id>.emboite` and `autosave-<process id>.json`.
  The info file holds the owner, the path of the original file and a fingerprint (FNV-1a) of the project file
  written just before, so the path is restored only with the exact file it was written with. The old single
  `autosave.emboite` is still read. At start-up a copy is offered only when its owner is no longer running
  (`processRunning`: `kill(pid, 0)` on POSIX, `OpenProcess` on Windows): another open window's copies are left
  alone by `autosaved()` and `clearAutosave()`. `clearAutosave()` returns an error when a file cannot be
  removed, and the copy is then offered again.
- The shared files (recent projects, "My blocks" library) are read, changed and written back under
  `write.lock`, a lock folder created atomically in the user data folder (`FolderLock`): a lock older than
  10 s is taken over (left by a crashed window), and after 3 s the write goes on without it.
- Recent project paths are compared without case on Windows and macOS (`samePath`), where one file can be
  written with different letter cases.

## 11. The editor (frontend)

```mermaid
flowchart TB
    main["main.tsx"] --> app["App.tsx<br/>layout, toolbar, dialogs"]
    app --> hooks
    subgraph hooks["hooks/"]
        io["useProjectIO<br/>open, save, recent, closing"]
        auto["useAutosave<br/>copy every 15 s"]
        livehook["useLiveSession<br/>polls the board, sends edits, step by step"]
        upd["useUpdater<br/>update check and install"]
    end
    app --> views
    subgraph views["Views and dialogs"]
        editor["Editor.tsx<br/>Blockly workspace"]
        codeview["CodeView.tsx, CodeEditor.tsx<br/>code views (CodeMirror)"]
        sim["Simulator.tsx, SimBoard.tsx"]
        wiringv["ProjectWiring.tsx, LiveWiring.tsx"]
        monitor["SerialMonitor.tsx"]
        gallery["Gallery.tsx, Tutorials.tsx, tour/"]
        settings["Settings.tsx, BoardPackages.tsx,<br/>ArduinoLibraries.tsx"]
        lib["Library.tsx (My blocks)"]
        dialogs["BluetoothDialog, WifiDialog,<br/>FunctionDialog, UnsavedChanges"]
    end
    editor --> blocksdef["blocks/definitions.ts, functions.ts"]
    editor --> convert["project/convert.ts<br/>workspace and project.json"]
    hooks --> bridge["bridge.ts<br/>HostFunctions, typed emb_* calls"]
    views --> bridge
    bridge --> payloads["payloads.ts<br/>checks the host's answers"]
    bridge -- "window.emb_*" --> host(["C++ bridge"])
    app --> i18n["i18n.ts (fr / en texts)"]
    app --> theme["theme/ (Mantine theme, brand colours, fonts, icons, logo)"]
    gallery --> docs["docs.ts: renders docs/fr, docs/en<br/>with marked and DOMPurify"]
```

- `bridge.ts` is the only door to the host; a test checks that every function it declares is bound in
  `bridge.cpp`.
- The bundle is built by Vite into one `index.html`, with a Content-Security-Policy that only allows its
  own inlined script (`csp.ts`).
- The user guides and tutorials (`docs/fr`, `docs/en`) are shown inside the application by `docs.ts`,
  which renders Markdown but not Mermaid: keep the diagrams in the developer documentation.

## 12. The bridge and its threads

```mermaid
flowchart LR
    page(["Page, webview UI thread"]) -- "emb_* call" --> kind{"bound with"}
    kind -- "bindSync: quick answers" --> ui["runs on the UI thread<br/>an exception becomes a rejected promise"]
    kind -- "window.bind and async:<br/>dialogs, arduino-cli" --> worker["worker thread<br/>answers the promise when done,<br/>an exception of any type becomes a rejected promise"]
    kind -- "bindPortCall: open a port, start or stop Live,<br/>Live edits, serial monitor sends" --> port["one port thread<br/>calls run in call order"]
    ui --> answer(["promise resolved or rejected"])
    worker --> answer
    port --> answer
```

An exception that leaves a worker or port thread would end the whole program, so each one catches
every exception: the worker answers with the generic error message, and the Live session thread
(`live::Session`, `runGuarded`) moves to the Failed state with that message while the editor stays open.
If the system cannot start a worker thread (low memory), the call is answered with the same message.

`~Bridge` closes open file dialogs, switches the Live outputs off and stops the programs started by
`process::run` (a compile, a query), except those marked `mustFinish` (an upload, a package install),
so closing the window never hangs and never leaves a half-flashed board.

## 13. Tests

```mermaid
flowchart TB
    subgraph cpp["C++, ctest"]
        unit["emb_core_tests<br/>core/tests/test_*.cpp"]
        golden["golden files: core/tests/golden<br/>sketches and Live traces"]
        parity["emb_parity_tests<br/>generated sketch on a fake Arduino core vs Live"]
        bridgeT["emb_bridge_tests<br/>bridge with a fake window, bridge.ts contract"]
        pty["serial port tests on a pseudo-terminal (POSIX only: not on Windows)"]
        fixtures["arduino-cli output fixtures"]
    end
    subgraph front["Frontend, vitest in jsdom"]
        ut["*.test.ts(x) next to each file"]
        flows["App.flows.test.tsx<br/>whole editor against a fake host"]
    end
    subgraph py["Python"]
        wt["tools/wiring/test_wiring.py"]
    end
    subgraph ci["CI only"]
        compile["every example and the firmware compiled for every board"]
        san["ASan and UBSan run of the core tests"]
        coverage["coverage<br/>bridge tests, floor of 50% of the lines"]
    tidy["clang-tidy gate"]
        schema["catalog JSON schema"]
        lint["ESLint, tsc, ruff, mypy"]
        inst["installers built and smoke-tested"]
    end
    golden --- unit
```

## 14. CI and releases

`.github/workflows/ci.yml` runs on every push and pull request.

```mermaid
flowchart LR
    trigger(["push or pull request"]) --> build & data & sanitizers & coverage & tidy & frontend & scripts & deps & wininst & version
    build --> rpm
    build["build<br/>Ubuntu, macOS arm64, macOS Intel, Windows:<br/>configure, build, test, install,<br/>compile examples and firmware, packages"]
    data["data<br/>version only in CMakeLists.txt,<br/>catalog schema, wiring tool tests, ruff, mypy"]
    sanitizers["sanitizers<br/>core tests under ASan and UBSan"]
    tidy["clang-tidy<br/>bug-finding checks on the core"]
    frontend["frontend<br/>typecheck, lint, tests, bundle"]
    scripts["install-scripts<br/>Emboite_installer.sh, Makefile<br/>Ubuntu and macOS"]
    deps["install-deps, advisory<br/>installer.sh --deps-only<br/>Fedora, Arch Linux containers"]
    rpm["rpm-install<br/>.rpm installed on Fedora 44<br/>and openSUSE Tumbleweed (advisory)"]
    wininst["windows-installer<br/>Inno Setup installer.exe"]
    version["version<br/>VERSION bumped, PR to main"]
    build & data & sanitizers & coverage & tidy & frontend & scripts & rpm & wininst --> release
    release["release, push to main only<br/>vX.Y.Z: installer.exe, .deb, .rpm, .dmg,<br/>frontend archive, SHA256SUMS.txt,<br/>build provenance attestation"]
```

Branches: one branch per change, pull requests to `dev`; `dev` goes to `main` through a release pull
request, and a push to `main` with a new `VERSION` in `CMakeLists.txt` publishes the release.

## 15. Installation

```mermaid
flowchart TB
    subgraph win["Windows"]
        exe["Emboite_installer.exe (Inno Setup)"]
        exe --> lang["language, simple or advanced"]
        lang --> tasks["board packages with sizes, expert build option, icons"]
        tasks --> copy["copies the prebuilt program and the Arduino AVR core"]
        tasks -. expert .-> srcbuild["installs prerequisites, CMake configure, build, install"]
    end
    subgraph unix["Linux and macOS"]
        sh["Emboite_installer.sh or make install"] --> cm["CMake build and install"]
        deb[".deb and .rpm packages"]
        dmg[".dmg per processor: arm64, x86_64"]
    end
    copy & srcbuild & cm & deb & dmg --> app["Emboîte installed"]
    app --> first["optional board packages from the settings<br/>Rosetta offered on Apple chips"]
    app --> update["update check: downloads the new installer,<br/>checked against SHA256SUMS.txt before it runs"]
```

The details of each installer are in the [README](../README.md) and in
[installer/windows/README.md](../installer/windows/README.md).
