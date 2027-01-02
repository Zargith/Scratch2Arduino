<p align="center">
  <img src="resources/icons/emboite.png" alt="Emboîte logo" width="160">
</p>

# Emboîte

> Program real Arduino boards with Scratch-style blocks - no coding experience required.

**Status: every phase of the [roadmap](docs/roadmap.md) is built**; phases 2, 6, 8 and 10 wait for their acceptance on real boards and with newcomers. Blocks, Live mode, simulation without a board, wiring diagrams, wireless boards, C++ / Python / JavaScript, tutorials and installers for the three systems are all in place. Uno and Mega 2560 are tested on real hardware; other boards and components are checked by CI and still waiting for a real-board test (see [Tested on real hardware](#tested-on-real-hardware)).

---

## Overview

Emboîte is a cross-platform desktop application (Windows, Linux, macOS) that lets young people and beginners build interactive electronics projects by snapping together visual code blocks, just like in Scratch. Projects are compiled and uploaded to an Arduino board in one click, or driven live from the computer for instant feedback.

It bridges the gap between visual programming and physical computing: LEDs blink, motors spin and sensors report values as soon as the blocks are placed.

### Goals

- **Accessible**: designed for children, classrooms and workshops; French by default, English available.
- **Forgiving**: the editor never shows errors while you build. Problems are reported only when you click **Build** or **Run**, with clear, friendly messages that point to the block involved.
- **Native and offline**: a C/C++ application built with CMake, like the Arduino IDE. No website, no account, no internet needed once installed and once the board tools are there (the Windows installer ships the Arduino AVR ones; elsewhere they are downloaded at the first Check, Upload or Live).
- **Open**: community-driven, with contributions, bug reports and feature requests welcome.

## Features

| Area | What you get |
|---|---|
| Programming | Drag-and-drop blocks; **Code** view with the Arduino C++ made from the blocks; **My code**: functions written in C++, Python or JavaScript that become blocks; expert mode for a whole program as text; conversion between the three languages |
| Boards | Arduino Uno, Nano, Mega 2560, Leonardo, Micro (included); optional board packages, downloaded only when wanted (installer, Settings, or when such a board is chosen) with their size shown, and removable: Arduino Nano Every, Uno R4 Minima / WiFi, Raspberry Pi Pico / Pico W, ESP32 (DevKit), ESP8266 (NodeMCU) |
| Hardware | LEDs, RGB LED, buttons, potentiometers, light sensor, joystick, PIR and infrared obstacle sensors, ultrasonic & temperature sensors, servos, DC and stepper motors, LCD / OLED / TM1637 displays, NeoPixels, LED matrix, buzzers... |
| Live mode | Control the board in real time, watch sensor values, see which block is running; **step by step** (Pause / Next block); a wiring check at start-up |
| Simulation | No board at hand: run the program on a virtual board, the project's wiring diagram brought to life (LEDs, screens, servos, sounds...); press its buttons and move its sensors with the mouse |
| Wiring | Wiring diagram drawn for every project (from the blocks or from the code), parts table, warnings, PNG export |
| Debugging | Serial monitor, live variable/sensor view with graphs, block highlighting, friendly build errors pointing to the block or the line |
| Wireless | Live mode over Wi-Fi and Bluetooth (ESP32, ESP8266) or through an HC-05 / HC-06 module (Uno, Nano, Mega); Phone blocks talking to a Bluetooth terminal app |
| Reuse | Functions with inputs; save groups of blocks to **My blocks** and reuse them in any project |
| Projects | Save, export and re-import projects as a single `.emboite` file; gallery of example projects (beginner and advanced levels); autosave and recovery (one copy per open window) |
| Libraries | **Arduino libraries** window: search, install, update the libraries of the Arduino registry, saved with the project |
| Learning | User guide, 8 step-by-step tutorials, an interactive tutorial inside the editor and a teacher / workshop kit, in French and English |
| Settings | French (default) or English, light or dark appearance, check for new versions, *Report a problem* |

## Screenshots

<table>
  <tr>
    <td><img src="docs/images/en/editor-blink.png" alt="The block editor with the Blink example: top bar, palette of block categories and the program in the workspace" width="420"><br>The block editor (Blink example)</td>
    <td><img src="docs/images/en/live-virtual-board.png" alt="Live mode on the virtual board: the push button of the diagram is held down and the LED is on" width="420"><br>Live mode on the virtual board, no hardware needed</td>
  </tr>
  <tr>
    <td><img src="docs/images/en/wiring-diagram.png" alt="Wiring diagram drawn from the blocks: Arduino Uno, breadboard, push button, resistor and LED" width="420"><br>Wiring diagram drawn from the blocks</td>
    <td><img src="docs/images/en/gallery.png" alt="The New project gallery with the blank project and the example projects" width="420"><br>Gallery of example projects</td>
  </tr>
  <tr>
    <td><img src="docs/images/en/check-error.png" alt="A Check error: the if block missing its condition is framed in red and the status bar explains how to fix it" width="420"><br>Friendly errors that point to the block</td>
    <td><img src="docs/images/en/dark-code-view.png" alt="The Code view with the dark appearance, showing the Arduino C++ made from the blocks" width="420"><br>The Arduino C++ made from the blocks (dark appearance)</td>
  </tr>
</table>

More screenshots, in English and in French, are in the user guide ([English](docs/en/guide.md), [French](docs/fr/guide.md)).

## How it is built

Emboîte is a **native C++ application embedding the system webview** (WebKitGTK on Linux,
WKWebView on macOS, WebView2 on Windows). The block editor - [scratch-blocks](https://github.com/scratchfoundation/scratch-blocks)
(Blockly 12) with the `tools-react-components` theme (React + Mantine) - is bundled **offline** inside the
application: no server, no browser, no internet needed. All the logic (projects, blocks, code generation,
`arduino-cli`, serial port, Live mode) lives in the C++ core.

A Qt variant drawing its own block canvas was prototyped up to version 0.3 and then dropped, to keep a single
editor with the same look as the other tools.

## Architecture

```
                          ┌─────────────────────┐
                          │ apps/webview        │
                          │ webview + scratch-  │
                          │ blocks + React UI   │
                          └──────────┬──────────┘
                          ┌──────────▼──────────┐
                          │  core/ (emb_core)   │
                          │ project (.emboite)  │
                          │  block catalog      │
                          │  validator          │
                          │  code generator     │
                          │  arduino-cli wrapper│
                          │  serial / BT / Wi-Fi│
                          │  live protocol      │
                          │  i18n (fr, en)      │
                          └──────────┬──────────┘
                                     │ USB / Bluetooth / Wi-Fi
                          ┌──────────▼──────────┐
                          │ Arduino board       │
                          │ user sketch, or     │
                          │ Emboîte firmware    │
                          └─────────────────────┘
```

- **Upload mode**: blocks -> validated -> Arduino C++ -> compiled and uploaded with the bundled `arduino-cli`. The board runs on its own.
- **Live mode**: a small *Emboîte live* firmware (Firmata-like) is flashed once, after the user agrees; the computer then drives the pins in real time and streams sensor values back.

Diagrams of the parts, the core modules, the main classes and the flows (Check, Upload, Live, the virtual board, the life of a block, CI, installation): [docs/architecture.md](docs/architecture.md).

## Repository layout

```
Emboite/
├── CMakeLists.txt          # top-level build, option EMBOITE_BUILD_WEBVIEW (ON by default; OFF builds the core only)
├── CMakePresets.json
├── Makefile                # Linux/macOS convenience wrapper around CMake
├── Emboite_installer.sh    # Linux/macOS one-command installer
├── cmake/                  # CMake modules and toolchain helpers
├── core/                   # emb_core: shared C++17 library + unit tests
├── blocks/                 # block catalog (JSON, fr/en labels) and its JSON schema
├── apps/
│   └── webview/            # the application: C++ host embedding the web UI
├── frontend/               # block editor UI: scratch-blocks + React (built with pnpm)
├── firmware/               # Emboîte live firmware for Arduino / ESP boards
├── tools/emboite-cli/      # command-line access to the toolchain
├── installer/
│   └── windows/            # Emboite_installer.exe script (Inno Setup, emboite.iss)
├── resources/              # boards, translations (fr/en), Arduino helpers of the sketches, icons, Linux .desktop template
├── examples/               # sketches (Blink); example projects with their wiring diagrams
└── docs/                   # user guide, tutorials and teacher kit (fr, en), roadmap, developer guide, architecture
```

## Getting started

**Documentation for users, in French and English**: the [user guide](docs/en/guide.md) and
[8 step-by-step tutorials](docs/en/README.md) - *en français : [guide d'utilisation](docs/fr/guide.md) et
[tutoriels](docs/fr/README.md)*.

Each [release](https://github.com/Zargith/Scratch2Arduino/releases) has an installer or a package for each
system (step by step, with troubleshooting: part 1 of the [guide](docs/en/guide.md)):

| System | File | How |
|---|---|---|
| Windows 10 / 11 | `Emboite_installer.exe` | run it (*More info > Run anyway*: not signed yet) |
| macOS, Apple chip (M1 to M4) | `Emboite-<version>-macos-arm64.dmg` | drag the app to Applications; first time: *System Settings > Privacy & Security > Open Anyway* (signed ad hoc, not by Apple); the board compilers need Rosetta, the app offers to install it |
| macOS, Intel processor | `Emboite-<version>-macos-x86_64.dmg` | same as above (no Rosetta needed) |
| Ubuntu 24.04+, Debian 13, Mint 22 | `emboite_<version>_amd64.deb` | `sudo apt install ./emboite_*_amd64.deb` |
| Fedora 44+, openSUSE Tumbleweed | `emboite-<version>-1.x86_64.rpm` | `sudo dnf install ./emboite-*.rpm` |
| Others (Arch, Raspberry Pi...) | *Source code* | `./Emboite_installer.sh` (below) |

The Linux packages install in `/usr` with a menu entry and a udev rule (`/usr/lib/udev/rules.d/60-emboite.rules`)
that gives the logged-in user the serial ports of Arduino, CH340, CP210x, FTDI, Espressif and Raspberry Pi Pico boards: no `dialout`
group needed. CI makes them with CPack (`cpack` in the build folder, `cmake/EmboitePackaging.cmake`) before attaching them to the
release: it installs the `.deb` on Ubuntu and the `.rpm` on Fedora 44 and openSUSE Tumbleweed, in containers (files,
menu entry, udev rule, libraries found, `emboite-cli`, then removes them), and mounts each `.dmg` to check the
application inside (files, signature, processor) without installing it.

**Checking a download**: every release file carries a build provenance attestation made by the CI
(`gh attestation verify <file> -R Zargith/Scratch2Arduino`). The Windows installer is not signed with a
certificate yet: the [code signing policy](docs/code-signing-policy.md) explains the free signing asked from
the SignPath Foundation, and what is prepared.

### Windows

**`Emboite_installer.exe`** (built by CI, artifact `installer-windows`) installs Emboîte **prebuilt** by the CI (programs, Visual C++ runtime, block editor, arduino-cli and the Arduino AVR core for Uno / Nano / Mega / Leonardo / Micro, so nothing is downloaded on each computer of a classroom), plus Start-menu and desktop shortcuts and an uninstaller. It first asks for its language (French or English), then for a **simple** (advised) or **advanced** installation (choice of the folder, expert option). Optional **board packages** (Nano Every, Uno R4, Raspberry Pi Pico, ESP32, ESP8266) can be ticked on the tasks page, each with its size: they are downloaded at the end of the installation; on an update, those already installed show as such, greyed. An expert option builds Emboîte on the computer instead (installs CMake and the Visual Studio C++ compiler if needed). Details: [`installer/windows/README.md`](installer/windows/README.md).

### Linux and macOS from the sources

```bash
./Emboite_installer.sh            # installs missing dependencies (apt / dnf / pacman / brew), builds and installs
./Emboite_installer.sh --user     # same, for the current user only (~/.local)
./Emboite_installer.sh --boards esp32,esp8266   # also download optional board packages
./Emboite_installer.sh --uninstall   # works without the build folder (add --user if installed with it)
./Emboite_installer.sh --no-deps     # do not touch the system packages (they are installed already)
./Emboite_installer.sh --deps-only   # only install the system packages, then stop (no build)

# or, with the dependencies already installed:
make && sudo make install
make test                # builds and runs the unit tests (plain `make` skips them)
sudo make uninstall      # without the build folder: sudo make uninstall PREFIX=<prefix used>
```

CI runs the script and the `Makefile` on Ubuntu (install, update, uninstall) and on macOS (with `--no-deps`:
the `.app` in `~/Applications`, then `make uninstall`, which must remove the whole `.app`), and
`--deps-only` in Fedora and Arch Linux containers, so the dnf and pacman package lists are checked too.

Plain `make` does not build the tests, so it does not download GoogleTest: once the sources and the
dependencies downloaded by the first build are there, `make && sudo make install` works offline.
The installer script needs `make` or `ninja`, and root or `sudo` only to install packages or to write
to a prefix you do not own (else it stops with a message suggesting `--user`); a relative `--prefix`
is taken from the current folder. `make uninstall` and `--uninstall` only remove the installed files
below the prefix: if the list of installed files names any other path (relative, with `..`, outside
the prefix or through a symbolic link leading out of it), they refuse and remove nothing.

### Manual build

Prerequisites:

- CMake >= 3.25 and a C++17 compiler (GCC, Clang or MSVC)
- WebKitGTK 4.1 + pkg-config on Linux (WebKit on macOS and WebView2 on Windows are built in)
- Block editor (`frontend/`): Node.js 20.19+ (or 22.13+, for Vite 8 and ESLint 10) and pnpm (`corepack enable`) to build it; without them
  the build downloads the prebuilt editor published with the release of the same version and checks
  it against the release's `SHA256SUMS.txt` (a version not released yet, as on `dev`, needs Node.js),
  or point `-DEMBOITE_FRONTEND_DIST=<folder>` at a prebuilt one. On Linux, `zenity` (or `kdialog`) shows the
  open/save dialogs.
- `arduino-cli` is downloaded by the build

```bash
cmake --preset release
cmake --build --preset release
ctest --preset release
cmake --install build/release

cmake --preset core-only && cmake --build --preset core-only   # core + tests, no GUI dependencies
```

### Board packages

The Windows installer ships the Arduino AVR boards (Uno, Nano, Mega, Leonardo, Micro): they work without the Internet
from the start. The `.deb`, `.rpm`, `.dmg` and `Emboite_installer.sh` installations do not ship them: their tools are
downloaded at the first Check, Upload or Live (Internet needed once, then never again), or beforehand with `emboite-cli setup`.
The other board families are **optional packages** ([`resources/board-packages.json`](resources/board-packages.json)), each
one an `arduino-cli` platform at a fixed version:

| Package | Boards | To download | On the disk |
|---|---|---|---|
| Arduino megaAVR boards | Arduino Nano Every | about 40 MB | about 290 MB |
| Arduino Uno R4 boards | Arduino Uno R4 Minima, Uno R4 WiFi | about 125 MB | about 730 MB |
| Raspberry Pi Pico boards | Raspberry Pi Pico, Pico W | about 450 MB | about 2.1 GB |
| ESP8266 boards | ESP8266 (NodeMCU) | about 125 MB | about 480 MB |
| ESP32 boards | ESP32 (DevKit) | about 2 GB | about 8 GB |

They are installed:

- in the Windows installer (tasks page, "More boards"), or with `Emboite_installer.sh --boards`;
- in the application: **Settings > More boards** (install, update, remove, with the sizes);
- when a board whose package is missing is chosen (the board list shows it "(to install)"), when a project
  using it is opened, or before Check, Upload or Live: the application offers to download it. The virtual
  board works without the package;
- with `emboite-cli board install <package>`.

The size to download is read from the board indexes of `arduino-cli` (the estimate above until they are
downloaded). Removing a package also removes its downloaded archives.

An install can be stopped at any time with the **Cancel the installation** button (in Settings > More boards, or in the
dialog offered when a board needs its package). A first install is then removed, so nothing half-installed stays; cancelling
an update keeps the version already installed. Closing the application still waits for an install under way. While it
runs, the bytes written to the disk are shown, and an install that writes nothing for ten minutes is stopped (a slow
download that keeps going is never cut).

### Check the toolchain with `emboite-cli`

`emboite-cli` is installed next to the application. It uses the same bundled `arduino-cli` and the same
friendly messages, and is handy to check a classroom computer before a workshop:

```bash
emboite-cli boards                                        # supported boards
emboite-cli ports                                         # plugged-in boards (port and board name)
emboite-cli setup                                         # install the tools of the Arduino AVR boards (Uno, Nano, Mega), Internet needed outside the Windows installer
emboite-cli board list                                    # board packages: installed or not, size to download / on the disk
emboite-cli board install esp32                           # download an optional board package (Internet needed)
emboite-cli board remove esp32                            # remove it and its downloaded archives
emboite-cli compile examples/sketches/blink --board uno
emboite-cli upload examples/sketches/blink --board uno --port /dev/ttyACM0   # COM3 on Windows

emboite-cli generate examples/projects/blink/project.json # Arduino code made from a block project
emboite-cli convert my_code.py --to cpp                   # rewrite a .ino/.cpp, .py or .js program in another language
emboite-cli compile examples/projects/blink/project.json  # .emboite projects too; the board comes from the project
emboite-cli live examples/projects/blink/project.json --port /dev/ttyACM0   # Live mode (Ctrl+C stops)
```

The same commands take projects written as text: `compile` and `upload` a C++ project, `generate` prints its
code, and `live` runs a Python or JavaScript project.

**Live mode** runs the blocks on the computer and drives the board through the small *Emboîte live*
firmware (`firmware/emboite_live`, sent automatically the first time): a change in the blocks takes effect
without uploading again. Variables are printed when they change, and what the blocks write to the serial
monitor is printed after `> `.

On Windows the installer does not add Emboîte to the `PATH`: call it with its full path, for example
in PowerShell `& "$env:ProgramFiles\Emboite\bin\emboite-cli.exe" ports`
(a computer updated from Scratch2Arduino keeps the folder `$env:ProgramFiles\Scratch2Arduino`).

Messages are in the system language; `--lang en` or `--lang fr` forces one, `--verbose` shows the raw tool output.
Options also take the `--board=uno` form, and `--` ends the options (a file name starting with `-` comes after it).
For scripts, the exit code is 0 on success, 1 when the work failed (unreadable project, project whose own board
is unknown, mistake in the blocks, compilation, upload, file that cannot be written...) and 2 for a wrong command
line (unknown command or option, missing or wrong option value, missing argument, unknown `--board`), with the
usage on the error output. `compile` and `upload` check the blocks first, as the application does. Live mode
turns the board's outputs off when it stops, whether by Ctrl+C, the end of `--seconds`, an error, or the
terminal being closed. Details: [tools/emboite-cli](tools/emboite-cli/README.md).
Emboîte keeps its own copy of the Arduino cores and libraries (in `~/.local/share/Emboite`,
`~/Library/Application Support/Emboite` or `%LOCALAPPDATA%\Emboite`), so it never changes an
Arduino IDE installed on the same computer.
The recent projects, the autosaved copies (one per open window) and the **My blocks** groups are kept in the
user data folder: `%APPDATA%\Emboite` on Windows, `~/Library/Application Support/Emboite` on
macOS, `~/.config/emboite` on Linux (the `EMBOITE_USER_DIR` environment variable changes it).

On Linux, uploading needs access to the serial port: `sudo usermod -aG dialout $USER`, then log out and back in.

### First project

No board yet? Open **Tutorials and help** (the graduation cap) and start the **interactive tutorial** "My
doorbell": a box guides you step by step through the blocks, the wiring diagram, the virtual board and a
little C++ code translated into Python, and checks each step by itself. The blocks of a finished step are
locked, so that a wrong move cannot break what is already right (*Back* unlocks them).

1. Plug in an Arduino Uno with a USB cable.
2. Start **Emboîte**, pick your board and port in the top bar (the refresh button looks for plugged-in boards).
3. Under **when the program starts**, drag **forever**, then inside it **turn the built-in LED on**, **wait 1 seconds**, **turn the built-in LED off**, **wait 1 seconds**.
4. Click **Check** to compile, then **Upload**. The on-board LED blinks!
5. **Save** writes an `.emboite` project (in `Documents/Emboite` by default); the **Code** view (at the top, next to *Blocks*) displays the Arduino code made from the blocks.

### Opening a project

**Open** in the top bar, or drop a project (`.emboite`, or a `project.json` of the examples) on the
Emboîte icon or shortcut: the program starts with it. On Windows, double-clicking an `.emboite` file
opens it too. (On macOS, dropping on the Dock icon is not supported yet: use **Open**.)

### Keyboard shortcuts

| Shortcut (⌘ instead of Ctrl on a Mac) | Action |
|---|---|
| Ctrl+S | Save the project |
| Ctrl+C / Ctrl+X | Copy / cut the selected block, with the blocks below it |
| Ctrl+V | Paste |
| Ctrl+Z | Undo |
| Ctrl+Y or Ctrl+Shift+Z | Redo |
| Delete or Backspace | Delete the selected block |
| F9 / F10 | Live mode: pause or resume / run the next block |

While typing in a field (a number, a text, the project name), these keys act on the text instead.

The blocks can also be built without a mouse: Tab to the block area, then the arrows, Enter, T (palette),
M (move) and Esc; press / in the block area for the full list ([guide](docs/en/guide.md#14-keyboard-shortcuts)).

### Live mode

Click **Live**: the blocks run on the computer and drive the board through the
*Emboîte live* firmware, installed automatically the first time. The running scripts glow, the variables and
the sensors read by the blocks are shown on the right with a graph of their last 30 seconds, and any change
to the blocks takes effect at once, without uploading. Click **Stop** to end it (the outputs are switched
off). Use **Upload** to make the board run the program on its own.

Without any board, choose the **Virtual board (no hardware)** port and click **Live**: the blocks run on
a board drawn beside them (core `sim::VirtualBoard`, which answers like the *Emboîte live* firmware). Its
outputs follow the blocks, and its buttons, potentiometers and sensors are changed with the mouse.

### Writing the program as text: C++, Python, JavaScript

Switch the **View** (at the top) from *Blocks* to **Code**. The *Code of the blocks* tab shows the Arduino C++ made
from the blocks (read-only). The **My code** tab holds your own functions and variables in C++, Python or
JavaScript: back in the Blocks view, the *My code* category has a block for each of them, used like the other
blocks. The **expert mode** goes further: the whole program is written as text.

| Language | How it runs | Buttons |
|---|---|---|
| **C++** | A real Arduino sketch, compiled and uploaded with the blocks. Libraries included with `#include` (Servo, DHT, LiquidCrystal, U8g2, Adafruit NeoPixel) are installed automatically; others are added with the **Arduino libraries** window. | Check, Upload |
| **Python** (pocketpy) | Runs on the computer and drives the board through the Live mode. In *My code*, *Upload* also works: the code is translated to C++ and compiled with the blocks. | Check, Live (and Upload for *My code*) |
| **JavaScript** (QuickJS-ng) | Same as Python. | Check, Live (and Upload for *My code*) |

Changing the language **converts** the code (C++, Python and JavaScript in every direction; what cannot be
translated is kept as comments with its line numbers). The code editor colours the code, numbers its lines and
suggests completions. Mistakes are shown only after **Check**, **Upload** or
**Live**: the faulty line is underlined, with a friendly explanation in French or English ("`led` is unknown: check
the spelling..."). **Stop** stops a Python or JavaScript program at once, even an endless loop.

Python and JavaScript have the Arduino functions of the blocks, with pins given as numbers (`13`) or names
(`A0`, `"A0"`, `LED_BUILTIN`): `pinMode`, `digitalWrite`, `digitalRead`, `analogRead`, `analogWrite`, `delay`,
`millis`, `tone`, `noTone`, `servoWrite`, `print` (`console.log` in JavaScript), and the constants `HIGH`, `LOW`,
`INPUT`, `OUTPUT`, `INPUT_PULLUP`. A program may also define `setup()` and `loop()` as on an Arduino. Blink:

```python
pinMode(LED_BUILTIN, OUTPUT)
while True:
    digitalWrite(LED_BUILTIN, HIGH)
    delay(1000)
    digitalWrite(LED_BUILTIN, LOW)
    delay(1000)
```

A project written as text keeps its blocks: going back to the blocks finds them as they were (the typed code is
deleted, after a confirmation). Such projects are saved in format version 2, which older versions of
Emboîte refuse with a message asking to update instead of opening them empty.

#### Live mode over Wi-Fi (ESP32, ESP8266)

With an ESP32 or an ESP8266, the Live mode also works without the cable. Start it once over USB: the *Emboîte live*
firmware is installed with Wi-Fi. The board then creates its own network **Emboite-xxxx** (password
`emboite-live`, or the one of the **board's Wi-Fi password** block: when the project has that block,
Live asks for a confirmation before the board takes the password over USB; a project without it never
changes the board's password): connect the computer to it and choose **Wi-Fi - the board's network** in the port
list. Over Wi-Fi the app gives that password before driving the board, and the board never lets a
computer change its networks without the cable. To keep the Internet on the computer, open the **Wi-Fi** button (shown for an ESP32 or an ESP8266), type the
home or school network and its password and send them to the board over USB: it remembers them, joins
that network at every start, and its address is added to the port list. Programs are still uploaded
with the cable. If the computer goes away, the board switches its outputs off.

#### Live mode over Bluetooth (ESP32)

The same *Emboîte live* firmware is also a Bluetooth serial device named **Emboite-xxxx** (no pairing code).
Open the **Bluetooth** button (shown for an ESP32), click **Look for boards** and choose yours: it is
added to the port list as **Bluetooth - Emboite-xxxx**. On Linux the search uses `bluetoothctl` (BlueZ); on
Windows the board is reached directly by its address. On macOS, pair **Emboite-xxxx** in System Settings >
Bluetooth, then refresh the ports: the board appears as **Bluetooth - Emboite-xxxx**. From the command line:
`emboite-cli bluetooth` lists the boards around, then `emboite-cli live <project> --port bt:<address>`.
The example **Wireless weather station** exists in a Wi-Fi and a Bluetooth version.

### Components

Besides the *Pins* blocks, the toolbox has blocks for the parts of beginner kits; each tooltip explains
the wiring:

| Category | Blocks |
|---|---|
| Sensors | button pressed (wired to GND, no resistor), potentiometer and light sensor (0 to 100), HC-SR04 ultrasonic distance in cm, DHT11/DHT22 temperature and humidity, KY-023 joystick (position 0 to 100 on each axis, pushed up/down/left/right, pressed down), HC-SR501 PIR motion sensor, FC-51 / KY-032 infrared obstacle sensor |
| Lights | RGB LED in a named colour, or a red/green/blue mix (0 to 255); NeoPixel (WS2812) strip: whole strip or one LED; MAX7219 8x8 LED matrix: pictures and single dots |
| Sound | play a frequency (or a note) for some seconds on a buzzer, start and stop a buzzer |
| Motors | servo angle (0 to 180°), DC motor through an H-bridge (L298N, L293D...) forward/backward at 0-100 %, stop, 28BYJ-48 stepper motor (ULN2003 board) turned by an angle at 1-15 turns a minute |
| Screens | write a text or a value on a line of a 16x2 LCD - with an I2C module (address 0x27 or 0x3F, found automatically) or with 16 pins (RS, E, D4-D7 on the chosen pins, contrast set with a potentiometer on V0) - or of an I2C SSD1306 OLED, clear them (accents are removed: the screens cannot show them); a whole number (-999 to 9999) on a TM1637 4-digit display |
| Phone (ESP32, or a board with an HC-05 / HC-06 module) | the phone sent a message (true once, capital letters and accents ignored), number received from the phone, send a text or a value to the phone - over Bluetooth, with a terminal app on the phone ("Serial Bluetooth Terminal"...) connected to the board "Emboite-xxxx" or to the module |

They work in upload and Live modes. Libraries they need (*Servo*, *DHT sensor library*, *LiquidCrystal I2C*,
*U8g2*, *Adafruit NeoPixel*) are downloaded automatically the first time. Example projects, each with a
**wiring diagram** (breadboard picture) and its parts list, are presented in [`examples/`](examples/README.md):
`button-led`, `joystick-leds`, `servo-potentiometer`, `distance-alarm`, `motion-alarm` (PIR sensor), `obstacle-alarm` (infrared obstacle sensor), `parking-barrier` (stepper motor), `countdown` (TM1637 4-digit display), `thermometer` (DHT11 + LCD), `reaction-game` (LED matrix, buzzer,
button, score on the OLED) and `light-gauge` (NeoPixel strip driven by a potentiometer). For the ESP32: `esp32-dimmer`,
`wireless-station` (Live mode over Wi-Fi or Bluetooth) and `phone-lamp` (the phone drives the lamp over
Bluetooth while the computer follows in Live mode over Wi-Fi), and `remote-robot` (two motors on an L298N driven
from the phone over Bluetooth, one function per move). The Phone blocks also work in Live mode over
USB or Wi-Fi; over Bluetooth the board's only Bluetooth connection is taken by the computer, so Live refuses
them.

### Wiring

The **Wiring** button (top bar) draws the **wiring diagram** of the current project, computed from its
blocks, as on a breadboard simulator: the board as it looks (pins used circled), a breadboard whose + and −
rows are fed by the board, the small parts plugged into it (LED with its resistor across the middle
channel, button, potentiometer, buzzer, RGB LED, light sensor and its 10 kΩ), the modules (sensors,
screens, servo, LED matrix...) above it, and one coloured jumper wire per connection (zoom with the wheel,
**Save the image** writes a PNG). The next tab
lists the same thing as a table (the column *Part to put in between* names the resistor or the
potentiometer that goes between the leg and the board pin, for example the 220 Ω resistor of an LED):
each component, each of its legs and the board pin it goes to (with the resistor to add, if any), and
warnings for a pin used by two components, an I2C screen whose SDA/SCL pin drives something else, or
more current than a USB port gives. **Show the blocks** highlights the blocks concerned. An example opens
on its hand-drawn breadboard layout (the drawn diagram and the table are the next tabs). The
parts are described in [`resources/components.json`](resources/components.json); each block of the
catalog names its part (`"component"`). From the command line: `emboite-cli wiring <project> [--svg diagram.svg]`. Each board file has a
`drawing` (size, colour, headers in the order printed on the board) used for the diagram.

### Functions

To reuse a group of blocks, open the *Functions* category and click **Make a function**: give it a
name, attach blocks under **define <name>**, then use **call <name>** anywhere (several times if needed).
The blocks of the function run, then the program goes on after the call. A function does not run on its
own at start-up, and it cannot call itself (Check explains why). In the Arduino code, each function
becomes a C++ function. Example: [`traffic-light`](examples/projects/traffic-light/project.json), with the
functions *feu vert*, *feu orange* and *feu rouge* (*green light*, *orange light* and *red light* when
the editor is in English).

A function can have up to 4 **inputs**: numbers given by each call (for instance *biper (fois) (durée)*,
"beep (times) (length)"). Add them in the function window (**Make a function**, or right-click *define* or
*call* -> **Edit the function**); renaming, reordering or removing an input updates every *call* and the
input blocks inside the function. The *call* block gets one slot per input (one line each when there are
several), and the Functions category lists an input block for each input, to use inside its function only
(Check explains it otherwise). They are saved in `project.json` as `functions[].parameters`, and become C++
parameters (`void emb_function_biper(double arg_fois, double arg_duree)`).

### Serial monitor

The **serial monitor** button (top bar) opens a panel showing what the board writes. Use the block
**write ... to the serial monitor** (category *Serial monitor*), upload, then click **Connect** (9600 bauds,
the speed of the generated code). A line typed at the bottom is sent to the board. Uploading pauses the
monitor and reconnects it afterwards; in Live mode the panel shows what the blocks write. While the monitor
or Live mode uses the port, other programs that try to open it afterwards (the Arduino IDE, another serial
monitor, a second Emboîte window) are refused instead of sharing the board's bytes. When another
program already holds the port, Emboîte shows a clear "port already used" message. On Windows the
port is always opened for one program at a time; on Linux and macOS a program that opened the port before
Emboîte without asking for exclusive use is not refused, so close it first. Some adapters (and
Bluetooth `rfcomm` ports) cannot be kept exclusive: they still work, shared as before.

### Working on the block editor

```bash
cd frontend
pnpm install
pnpm dev        # editor in a browser (the functions of the C++ host report that they need the app)
pnpm test       # unit tests (vitest, jsdom)
pnpm build      # dist/index.html + dist/media, what the app loads
```

The app looks for the editor next to its executable (`frontend/`), in `share/emboite/frontend`
once installed, or in the folder given by the `EMBOITE_FRONTEND_DIR` environment variable.

## Project files

A project is a single **`.emboite`** file (a zip archive) containing `project.json` (blocks, board, variables, format version, version of Emboîte that saved it), the code typed by the user in its own files (`my_code.cpp`, `.py` or `.js` for "My code" beside the blocks, `program.cpp`, `.py` or `.js` for a program written as text), a `thumbnail.png` shown in the recent projects list, and any assets under `assets/`. It can be exported, shared and re-imported. Saving the same project twice gives identical bytes. A save is written to a temporary file, flushed to the disk, then renamed over the old file: a crash or a power cut during a save leaves the previous file intact. A symbolic link to a project stays a link, and the file keeps its permissions (on Linux and macOS). Infinite or NaN numbers are saved as 0, and a project that an older version saved with such a number (as `null`) still opens. A `project.json` saved by Windows Notepad (with its byte order mark) opens too. A project this version cannot read entirely (a newer format version, a top-level part of `project.json` it does not know, or blocks it does not know) is never read silently: the editor warns that part or all of it may be lost and opens it only if the user accepts. Saved **My blocks** live in the user's data folder (`library.json`, next to the recent projects list and the autosaved copy of the project being edited) and can be exported to a `.emblocs` file and imported on another computer. A library the editor cannot read entirely is never shown empty without a word: a notice at start-up tells the user, a library saved by a newer version is never written over, a library that cannot be opened at the moment (locked by another program) is read again once, then left untouched, a damaged one (unreadable, or with groups that do not load) is copied aside as `library.damaged-<seconds>.json` before the next change rewrites it, and a library that cannot be read is never exported as an empty file. That folder is `%APPDATA%\Emboite` on Windows, `~/Library/Application Support/Emboite` on macOS and `~/.config/emboite` on Linux (`EMBOITE_USER_DIR` replaces it).

```json
{
  "format": "scratch2arduino-project",
  "formatVersion": 1,
  "name": "Clignotant",
  "board": "uno",
  "variables": [],
  "scripts": [
    { "x": 40, "y": 40, "blocks": [
      { "id": "a1", "type": "events_when_program_starts" },
      { "id": "a2", "type": "control_forever", "statements": { "SUBSTACK": [
        { "id": "a3", "type": "pins_builtin_led", "fields": { "STATE": "ON" } },
        { "id": "a4", "type": "control_wait", "inputs": { "SECONDS": { "value": "1" } } }
      ] } }
    ] }
  ]
}
```

Code files are named in `project.json` (format version 3): `"userCode": { "language": "python", "file": "my_code.py" }`
or `"code": { "file": "program.cpp" }`. Projects saved by older versions (code inside `project.json`) still open,
and are saved in the new layout. A bare `project.json` (the examples) keeps the code inline.

## Boards and blocks

- Boards are described in [`resources/boards/`](resources/boards) (pins and their capabilities, buses, `arduino-cli` FQBN, USB ids): Arduino Uno, Nano, Mega 2560, Leonardo, Micro, Nano Every, Uno R4 Minima and WiFi, Raspberry Pi Pico and Pico W, ESP32 DevKit, ESP8266 NodeMCU. The Leonardo and the Micro (ATmega32U4) number A0 as 18, have I2C on pins 2 and 3, and an HC-05 / HC-06 module receives only on the pins where SoftwareSerial can (8 to 11, and 14 to 16 on the Micro). The Nano Every and the Uno R4 keep the pins of the Nano and the Uno (the R4 at 5 V too). The Pico and the Pico W (3.3 V, core of Earle Philhower) use the GPIO names printed on the board (GP0 to GP28, analog inputs GP26 to GP28); their on-board LED is the pin "LED". The first upload to a new Pico needs its BOOTSEL button held while plugging it in (it then shows up as a USB drive); later uploads work like on an Arduino. On these boards the Live mode works over USB (no Wi-Fi Live on the Pico W and the Uno R4 WiFi yet). An ESP32 is programmed at 3.3 V: its usable GPIO numbers are listed (flash, serial and boot pins left out), analog inputs are those that still work with Wi-Fi on (32-36, 39). It uses the "Huge APP" partition scheme (3 MB of program space: the Live firmware with Wi-Fi and Bluetooth needs 1.7 MB). Its tools are the optional "ESP32 boards" package (about 2 GB to download, 8 GB on the disk), installed only when wanted (see [Board packages](#board-packages)). The ESP8266 (NodeMCU 1.0) uses the names printed on the board (D0-D8, A0; D1 is GPIO 5); its on-board LED (D4) lights when the pin is LOW, which the blocks take care of; it has Wi-Fi (Live mode over Wi-Fi, like the ESP32) but no Bluetooth.
- Blocks are described in [`blocks/catalog/`](blocks/catalog): see the [block catalog guide](docs/block-catalog.md).
- Interface texts are in [`resources/i18n/`](resources/i18n) (`fr.json`, `en.json`).

## Languages

The interface is available in **French (default)** and **English**. Translations live in JSON files, and contributions for other languages are welcome.

## Tested on real hardware

Everything is checked by the CI (build on Windows, Linux and macOS, unit tests with a fake board, compile of every
example and of the Live firmware for each board), but only part of it has run on a real board so far.

**Tested on a board** (Arduino Uno and Mega 2560, Windows):

- upload from the editor and Live mode over USB (Live firmware flashed in one click);
- LEDs, buttons, buzzer (passive), servo and potentiometer, HC-SR04 distance sensor, DHT11, 16-pin LCD (HD44780),
  MAX7219 LED matrix;
- the example projects Blink, Traffic light, Potentiometer and servo, Distance alarm, Thermometer (16-pin LCD) and
  Reaction game.

**Not tested yet** (help welcome: [report a problem](https://github.com/Zargith/Scratch2Arduino/issues/new/choose)
or tell us it works):

- boards: Arduino Nano, ESP32 (USB upload, Live over Wi-Fi and Bluetooth, and the board's Wi-Fi password: firmware
  protocol 11), ESP8266, and the boards added in 1.3.0
  (Leonardo, Micro, Nano Every, Uno R4 Minima / WiFi, Raspberry Pi Pico / Pico W: upload and Live over USB);
- Linux and macOS with a real board (serial ports, drivers, Bluetooth pairing on a Mac; Mac testers found the
  missing Rosetta and the macOS system ports offered as boards, fixed in 1.3.2), the Intel Mac `.dmg`;
- an `.emboite` double-clicked in Finder (document type and open event, 1.3.4), and the application installed on a network share;
- the Windows update from the application with Windows' own downloader (1.3.3; the update from 1.3.1 failed);
- components: NeoPixel strip (Light gauge example), I2C LCD, OLED SSD1306, RGB LED, DC motors with an L298N driver,
  light sensor, HC-05 / HC-06 Bluetooth modules, joystick (KY-023), PIR motion sensor (HC-SR501), infrared
  obstacle sensor (FC-51 / KY-032), 28BYJ-48 stepper motor (ULN2003 board), TM1637 4-digit display;
- example projects added since: Button and LED, Joystick and LEDs, Motion alarm, Obstacle detector, Parking
  barrier, Countdown, Remote robot
  (ESP32 and Uno + HC-05), Phone lamp, Wireless station, ESP32 dimmer, and the "advanced" variants with "My code";
- functions with inputs on a board (upload and Live);
- Live mode features: step-by-step mode (Pause / Next block), the wiring check at start-up;
- Python, JavaScript and C++ ("My code" and the whole-program code modes) on a board, the Arduino library manager
  with a real C++ project.

## Contributing

Bug reports, feature requests, translations, example projects and code are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md), the [developer guide](docs/developer-guide.md), the [architecture diagrams](docs/architecture.md) and the [roadmap](docs/roadmap.md).

## Code signing policy

Free code signing is being requested from the [SignPath Foundation](https://signpath.org/); the Windows installer is
not signed yet. See the [code signing policy](docs/code-signing-policy.md), its
[team roles](docs/code-signing-policy.md#who-decides) and [privacy policy](docs/code-signing-policy.md#privacy).

## License

[MIT](LICENSE)

## Acknowledgements

Built on [scratch-blocks](https://github.com/scratchfoundation/scratch-blocks) / [Blockly](https://github.com/RaspberryPiFoundation/blockly), [arduino-cli](https://github.com/arduino/arduino-cli) and [webview](https://github.com/webview/webview).
