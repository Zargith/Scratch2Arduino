# Emboîte user guide

Emboîte lets you program an Arduino (or ESP32) board with blocks, as in Scratch: you put the
blocks together, and the board lights LEDs, turns motors, reads sensors...
This guide presents the whole application. To learn step by step, follow the
[tutorials](README.md#tutorials) instead, starting with [Blink](tutorials/01-blink.md). They are also in
the application: the **Tutorials and help** button (the graduation cap), next to the serial monitor.

For a very first try, without hardware, the same panel offers the **interactive tutorial "My doorbell"**: a
box guides you step by step (blocks, wiring diagram, virtual board, a little C++ code translated into
Python) and sees by itself when each step is done. Once you click *Next*, the blocks of the finished step
are locked: they cannot be moved, thrown away or changed by mistake, so the next steps stay possible. *Back*
unlocks them, and they are all unlocked when the tutorial is closed. *Escape* folds the box (a screen reader
reads each new step out).

![The interactive tutorial "My doorbell": a box at the top right shows step 2 of 16, circles the Events category in the palette and says the step is done](../images/en/interactive-tutorial.png)

*Pour le lire en français, change la langue dans les paramètres.*

## Contents

1. [Install Emboîte](#1-install-emboîte)
2. [Plug in the board](#2-plug-in-the-board)
3. [The window](#3-the-window)
4. [Build a program with blocks](#4-build-a-program-with-blocks)
5. [Block categories](#5-block-categories)
6. [Check and upload](#6-check-and-upload)
7. [Live mode](#7-live-mode)
8. [Serial monitor](#8-serial-monitor)
9. [Wiring diagram](#9-wiring-diagram)
10. [Variables, functions and "My blocks"](#10-variables-functions-and-my-blocks)
11. [Write code: "My code"](#11-write-code-my-code)
12. [Projects: save, open, share](#12-projects-save-open-share)
13. [Wireless: Wi-Fi and Bluetooth (ESP32, ESP8266)](#13-wireless-wi-fi-and-bluetooth-esp32-esp8266)
14. [Keyboard shortcuts](#14-keyboard-shortcuts)
15. [Troubleshooting](#15-troubleshooting)

## 1. Install Emboîte

Everything is downloaded from the project's [*Releases*](https://github.com/Zargith/Scratch2Arduino/releases)
page, in the *Assets* part of the latest version.

### Windows (10 or 11)

1. Download `Emboite_installer.exe` and run it.
2. If Windows shows "Windows protected your PC", click *More info* then *Run anyway* (the program is not
   signed yet).
3. Choose the language of the installer (French or English), then the kind of installation: **simple**
   (advised: the usual folder, nothing else to choose) or **advanced** (choose the folder, and the expert
   option to build Emboîte on the computer). An update suggests the kind chosen last time. If the
   chosen folder already holds other files, Emboîte goes into an `Emboite` sub-folder of it,
   so that those files are never touched.
   Emboîte starts in the language of the installer; you can change it later in the *Settings*.

   ![The first window of the installer: choice of the language, English selected (this small window stays in the language of Windows)](../images/en/installer-language.png)

   ![The Kind of installation page: simple installation (advised) or advanced](../images/en/installer-type.png)

4. The installer copies Emboîte, ready to use, with shortcuts on the desktop and in the Start menu.
   It takes about a minute and needs no internet (except on an old Windows 10 without Microsoft WebView2,
   which it then installs). The tools for the Uno, Nano and Mega are included: no download at the first
   upload either, handy for a whole classroom on the same Wi-Fi.
5. The tasks page shows, from top to bottom: *More boards*, the optional board packages (Nano Every, Uno R4,
   Raspberry Pi Pico, ESP32, ESP8266) with their size to download and on the disk in a column on the right;
   above the list, the total of the ticked boards and the free room on the disk. Ticked boards are downloaded
   at the end of the installation (Internet needed). When updating, the packages already installed show
   "already installed", greyed. You can also install them later in Emboîte (see
   [The boards' tools](#the-boards-tools)). Then, in advanced mode only, the expert option to build
   Emboîte on the computer, and last the desktop icon.

   ![The Select Additional Tasks page: the optional boards to tick with their size to download and on the disk, then the Create a desktop shortcut box](../images/en/installer-tasks.png)

   ![The Ready to Install page: the destination folder and the chosen tasks, before clicking Install](../images/en/installer-ready.png)

6. The last page has a ticked **Launch Emboîte** box: click *Finish* and Emboîte opens.

   ![The last page of the installer: the Launch Emboîte box is ticked, before clicking Finish](../images/en/installer-finish.png)

To uninstall: *Settings > Apps*, Emboîte, *Uninstall*. Only the files of Emboîte are
removed: if you installed it in a folder holding other files, they stay. The uninstaller then asks whether to
also remove the boards and libraries downloaded for you (they can take several GB, ESP32 about 8 GB): the
default is no, and a silent uninstall keeps them.
Your settings (language, appearance, updates) are deleted; your projects and *My blocks* stay.

### macOS

1. Download the `.dmg` for your Mac and open it (Apple menu > *About This Mac* tells the chip or processor):
   - Apple chip (M1, M2, M3, M4...): `Emboite-<version>-macos-arm64.dmg`;
   - Intel processor: `Emboite-<version>-macos-x86_64.dmg`.
2. Drag **Emboîte** onto the **Applications** folder, then eject the disk.
3. The first time, macOS says the application comes from an "unidentified developer" (it is not signed by
   Apple yet):
   - macOS 15 (Sequoia) and newer: open *System Settings > Privacy & Security*, scroll down to the message
     about Emboîte and click *Open Anyway*, then confirm;
   - macOS 14 and older: right-click (or Ctrl-click) Emboîte in Applications, choose *Open*, then
     *Open* in the window that appears.

   This is only needed once. If macOS says the application is "damaged", type in the Terminal:
   `xattr -dr com.apple.quarantine /Applications/Emboite.app`
4. Genuine Arduino boards are recognised at once. For a board with a CH340 chip (many cheap Nano and ESP32
   boards), install the maker's driver if the board does not show up in the ports.
5. On a Mac with an Apple chip, the board compilers (made by Arduino for Intel Macs, as for the Arduino IDE)
   need **Rosetta**, an Apple component. If it is missing, Emboîte says so at start-up and offers an
   **Install Rosetta** button: macOS asks for your password, then downloads it from Apple (Internet needed,
   only once). In the Terminal, it is: `softwareupdate --install-rosetta --agree-to-license`.

To uninstall: drag Emboîte from Applications to the Bin.

### Linux

**Ubuntu 24.04 or newer, Debian 13, Linux Mint 22**: download `emboite_<version>_amd64.deb`, then in a
terminal, in the download folder:

```bash
sudo apt install ./emboite_*_amd64.deb
```

(Double-clicking the file also opens the Software centre, which can install it.)

**Fedora 44 or newer, openSUSE Tumbleweed**: download `emboite-<version>-1.x86_64.rpm`, then:

```bash
sudo dnf install ./emboite-*.x86_64.rpm        # Fedora
sudo zypper install ./emboite-*.x86_64.rpm     # openSUSE
```

Emboîte appears in the applications menu (Education or Development category). The package also
installs the right to use the boards' USB ports: nothing else to do, not even the `dialout` group. If a
board was already plugged in, unplug it and plug it in again.

To uninstall: `sudo apt remove emboite` (or `sudo dnf remove emboite`).

**Other distributions (Arch, Manjaro...) or ARM processors (Raspberry Pi)**: install from the
sources. Download *Source code* (zip or tar.gz), unpack it, then in that folder, in a terminal:
`./Emboite_installer.sh` (or `./Emboite_installer.sh --user` to install it for yourself only).
The script installs what is missing (apt, dnf, pacman or brew), builds and installs Emboîte.
To uninstall it: `./Emboite_installer.sh --uninstall` (add `--user` if you installed it with `--user`),
even if you deleted the build folder.
The script needs `make` (or `ninja`), and the administrator rights (root or `sudo`) only to install the
missing packages or to install outside your own folders: without them, it stops and suggests `--user`.
In that case, on Linux, to be allowed to send programs to the board, type once
`sudo usermod -aG dialout $USER`, then log out and back in.
With `--no-deps` the script does not touch the system packages (install them yourself first);
`--deps-only` only installs them, then stops. `./Emboite_installer.sh --help` lists every option.

### Updates

At start-up, Emboîte looks in the background for a new version and offers it (*Download and
install*, *What's new* or *Later*: nothing is forced). After *Later*, the *Settings* (gear) still show the
version found, without checking again; you can also check there, or switch this check off.

- Windows: *Download and install* starts the installer of the new version and closes Emboîte; if
  your project is not saved, a question first offers to save it, ignore the changes or cancel. The button
  turns into a spinner while the installer downloads. If the download fails (proxy, antivirus, filtered
  network), your browser downloads the installer instead: run it once downloaded. Before running it,
  Emboîte checks that the downloaded installer is the one published (SHA-256 hash from the
  `SHA256SUMS.txt` list of the release); if not, the browser is used too. Only a newer version is installed.
  To check a file yourself, run `gh attestation verify <file> -R Zargith/Scratch2Arduino`: every file of a
  release carries a proof that the project's CI built it (see the
  [code signing policy](../code-signing-policy.md)).
  If you refuse Windows' administrator question, the update is simply cancelled. If you change your project
  while the installer downloads, Emboîte asks again before closing.
- macOS: *Download* gets the `.dmg` for your Mac in the browser; open it and drag Emboîte to
  Applications like the first time.
- Linux: *Download* opens the release page: download the new `.deb` or `.rpm` and install it like the
  first time: it replaces the older version, your projects and settings are kept. Installed from the
  sources: the *Settings* give the commands to run.

### The boards' tools

The Windows installer ships the tools for the Arduino Uno, Nano, Mega, Leonardo and Micro. On macOS and Linux, they are
downloaded at the first Check, Upload or Live (Internet needed once). The other boards are **optional
packages**, downloaded only if you want them (Internet needed that time, then never again):

| Package | Boards | To download | On the disk |
|---|---|---|---|
| Arduino megaAVR boards | Arduino Nano Every | about 40 MB | about 290 MB |
| Arduino Uno R4 boards | Arduino Uno R4 Minima, Uno R4 WiFi | about 125 MB | about 730 MB |
| Raspberry Pi Pico boards | Raspberry Pi Pico, Pico W | about 450 MB | about 2.1 GB |
| ESP8266 boards | ESP8266 (NodeMCU) | about 125 MB | about 480 MB |
| ESP32 boards | ESP32 (DevKit) | about 2 GB | about 8 GB |

- In the **Settings** (gear), *More boards* lists them with their size: **Install**, **Update** (a newer
  version for Emboîte) or **Remove** to free the space (removing asks first).
- In the **Board** list, a board whose package is missing shows "(to install)". Choosing it, opening a project
  made for it, or clicking Check, Upload or Live offers to download its package, with its size. You can say
  *Later*: the board stays chosen, and the **virtual board** already works with it.
- While a package installs, **Cancel the installation** (in *More boards*, or in the dialog that offers the package)
  stops it at once. A first install is then removed, so no half-installed tools stay; cancelling an update keeps
  the version already installed.
- While a package installs, the number of bytes written to the disk goes up under the button: a slow download is
  not stuck as long as it does. An install that writes nothing for ten minutes is stopped with a message saying
  so (there is no time limit on one that keeps going).
- Closing Emboîte while it refreshes the list of boards stops that at once, and no package is installed
  then (try again later). Once a package is being installed, closing waits for the end of the installation, so
  that the board's tools are never left half installed.

Emboîte keeps its own copy of those tools: it does not change an Arduino IDE installed on the same
computer.

### Did you use Scratch2Arduino?

Emboîte is the new name of Scratch2Arduino. Installing it replaces the old version (on macOS with the `.dmg`,
delete the old application yourself).

- Your settings, recent projects, saved blocks and the boards already downloaded are kept.
- Your old projects (`.s2a`) and exported blocks (`.s2ablocks`) still open. When you save an old project,
  Emboîte asks where to create a new `.emboite` file; the old file is not changed.
- Your projects stay in the `Documents/Scratch2Arduino` folder; new ones go to `Documents/Emboite`.
- Live mode: the first time, plug the board in with USB to update its small program. Its Wi-Fi network and
  its Bluetooth name are then `Emboite-xxxx`. Bluetooth boards must be searched for again.

## 2. Plug in the board

1. Plug the board in with a **data** USB cable (some cables only charge: if the board never shows up,
   try another cable).
2. In the top bar, choose the **Board**: Arduino Uno, Nano, Mega 2560, Leonardo, Micro, Nano Every, Uno R4
   Minima or WiFi, Raspberry Pi Pico or Pico W, ESP32 DevKit or ESP8266 NodeMCU (all but the first five first
   need their package, see [The boards' tools](#the-boards-tools)). The **first upload to a new Raspberry Pi
   Pico**: unplug it, hold its **BOOTSEL** button while plugging it back in, release it (it shows up as a USB
   drive), then click Upload; later uploads work without the button. On a Pico the pins are named GP0 to
   GP28 (as printed on the board) and the on-board LED is the pin "LED".
3. Choose the **Port**: the list shows the plugged-in boards. If it is empty, click
   **Look for plugged-in boards** (the circular arrow next to it). When a recognised board replaces the
   one you had chosen, or when the chosen board is unplugged, a message says so. If the boards cannot be looked for (board tools missing), nothing is shown at start-up: clicking the circular arrow tells why, and the chosen port stays. While Live mode starts or runs, the Board and Port lists are greyed out. During Live mode, and during a Check or an Upload, the chosen port does not change.

> Always unplug the board before changing wires, and check the circuit before plugging it back in.

## 3. The window

- **Top bar**, from left to right: the project name; *New*, *Open*, *Save*, *Recent projects*; the
  board and the port; *Tutorials and help*; *Serial monitor*; *Wi-Fi* (only for an ESP32 or an ESP8266) and *Bluetooth* (ESP32, or an Arduino board with an HC-05 / HC-06 module);
  *Wiring diagram*; **Live**, **Check**, **Upload**; the **Settings** (the gear: language, light or dark appearance, looking for a new version, the optional board packages, *Report a problem* which opens a GitHub page already filled with your version, system and board). On a small
  screen, Live, Check and Upload only show their icon. Hover any icon button to read its name.
- **Palette** (left): the block categories, each with its colour. Click a category to see its blocks.
- **Workspace** (centre): where you put the blocks together. The wheel scrolls; the **+**, **−** and
  **=** buttons (bottom right) zoom; the **trash can** throws away the blocks dropped on it.
- **Panels** (right, when open): the live values of Live mode, the serial monitor.
- **Status message** (bottom): what is going on ("Checking the program...") and the problems to fix. Each message starts with its state in words and an icon: "Problem", "Done" or "Info". It stays clear of the panels and the tutorials, and its cross button closes it.

![The Emboîte window with the Blink example: the top bar, the palette of block categories on the left and the program in the workspace](../images/en/editor-blink.png)

The **Settings** (the gear):

![The Settings window: language, appearance (like the computer, light or dark), updates and more boards](../images/en/settings.png)

The same window with the **dark** appearance, here in Live mode on the virtual board:

![Emboîte with the dark appearance: the Button and LED example in Live mode, with the virtual board at the bottom of the window](../images/en/dark-live-virtual-board.png)

## 4. Build a program with blocks

- **Add a block**: drag it from the palette to the workspace.
- **Attach**: bring a block under another one, or into the "mouth" of a block like *forever*: it snaps
  in when a grey shadow appears.
- **Fill a slot**: click a white slot to type a number or a text; drag a round block (a value) or a
  hexagonal block (a condition, true or false) into the slot that has its shape.
- **Choose from a menu**: click the small arrow (a pin number, *HIGH* / *LOW*, a colour, a note...).
- **Move**: dragging a block also takes every block attached below it.
- **Delete**: drag the block to the palette or the trash can, or select it and press *Delete*.
- **Right-click a block**: duplicate, add a comment, delete, *Save to My blocks*.
- **Undo / redo**: Ctrl+Z / Ctrl+Y (see the [shortcuts](#14-keyboard-shortcuts)).

A program **always** starts with the **when the program starts** block (*Events* category). Blocks that
are not attached to a start block are **greyed out**: they are not sent to the board, like drafts. You
can leave some lying around while you experiment.

While you build, the editor never interrupts you: errors are only looked for when you click **Check**,
**Upload** or **Live**.

## 5. Block categories

| Category | What it is for | Example blocks |
|---|---|---|
| Events | Where the program starts | when the program starts |
| Control | Wait, repeat, choose | wait 1 seconds, repeat 10 times, forever, if ... then ... else, wait until |
| Pins | The board's pins | turn the built-in LED on, set pin 13 to HIGH, pin 2 is HIGH, analog value of pin A0, set PWM output of pin 9 to 128 |
| Sensors | Read the world | button of pin 2 is pressed, position of the potentiometer (0 to 100), light measured, distance in cm (HC-SR04), temperature and humidity (DHT11, DHT22), joystick (position, direction, pressed down), motion seen by a PIR sensor, obstacle in front of an infrared sensor |
| Lights | Coloured LEDs | RGB LED, NeoPixel strip, 8x8 LED matrix (MAX7219) |
| Sound | The buzzer | play 440 Hz for 1 seconds, start / stop the buzzer, note C4 |
| Motors | Make things move | servo (0 to 180°), DC motor through an H-bridge (L298N, L293D), 28BYJ-48 stepper motor (ULN2003 board) turned by an angle |
| Screens | Show text | 16x2 LCD screen (I2C module or 16 pins), SSD1306 OLED screen, TM1637 4-digit display |
| Operators | Compute, compare | + − x /, pick random, map, <, >, =, and, or, not |
| Variables | Remember values | *Make a variable*, set ... to ..., change ... by ... |
| Functions | Reuse a group of blocks | *Make a function*, define ..., call ... |
| Serial monitor | Write to the computer | write ... to the serial monitor |
| Phone (ESP32, or Arduino with an HC-05 / HC-06 module) | Talk to a phone over Bluetooth | HC-05 / HC-06 Bluetooth module, the phone sent ..., number received from the phone, send ... to the phone |
| My code | The functions and variables of your code | a block per function or variable of the **My code** tab, see [Write code: "My code"](#11-write-code-my-code) |
| My blocks | Your saved block groups | see [My blocks](#my-blocks) |

Hover a block of the palette: a tooltip explains what it does and **how to wire the part**. The full
list is in the [block catalog](../block-catalog.md).

## 6. Check and upload

- **Check** looks for problems in the program, then turns it into Arduino code (C++) and compiles it,
  without sending anything. Useful even without a board plugged in.
- **Upload** does the same, then sends the program to the board. It stays there, even unplugged: it
  starts again every time the board is powered (USB, battery or charger).
- The **Code** view (at the top, next to *Blocks*) shows the Arduino code made from your blocks: a good
  way to discover the "real" Arduino language.

![The Code view: the Arduino code (C++) made from the blocks of the Blink example, with setup() and loop()](../images/en/code-view.png)

When something is wrong, the status message explains **what is wrong** and **how to fix it**, and the block
concerned is highlighted in the workspace. The **Show the block** button of the message selects that block,
also with the keyboard (Tab to the button, then Enter). For example:

- "Your program does not start anywhere." -> add *when the program starts* and attach your blocks below it;
- "A condition is missing in the "if ... then" block." -> drag a hexagonal block into the empty slot;
- "Pin 7 of the Arduino Uno board cannot do "PWM output"." -> choose one of the pins offered (those marked with
  a `~` on the board).

Its title gives the state in words, **Problem**, **Done** or **Info**, and a screen reader announces a problem at once.

![An error after Check: the condition was pulled out of the "if ... then ... else" block, which is framed in red, and the status message explains that a condition is missing and how to put one back](../images/en/check-error.png)

## 7. Live mode

Click **Live**: the blocks run **on the computer**, which drives the board live through the cable. You
see the effect of a change at once, without uploading:

- the running scripts **glow**;
- the right panel shows the **variables** and the **sensors** read by the blocks, with a graph of the
  last 30 seconds;
- change a block (a number, a pin, an added block...): the board follows immediately. While a block is
  incomplete (an empty slot, a pin the board does not have), the board keeps the previous blocks and a
  message says why; as soon as the blocks are complete, they are sent.

**Program output**: what your program writes (the *write ... to the serial monitor* block, `print()` in
Python or JavaScript) shows in the serial monitor panel, which opens by itself at the first line. To debug,
`printError()` (and `console.error()` in JavaScript) writes in red, on the error output; the error that
stops a program also stays there, with its line, after the stop.

**Wiring check**: when Live mode starts, before your blocks, Emboîte reads for a second the
buttons and sensors they use. When a value looks wrong, a *Check the wiring* card tells what to look at:
a button always pressed, a pin that "floats" (values changing by themselves: a loose wire or a missing
resistor), a distance sensor without echo, a DHT sensor that does not answer. *Show the blocks* shows the
blocks concerned. These are hints: the program runs anyway. Once fixed, start Live again to check again.
The same hints appear while your blocks run: a DHT sensor that stops answering (3 failed readings in a row)
or a distance sensor that gets no echo for a long run of readings is told once.

**Step by step**: to understand what your program does, click **Pause** (next to *Stop*, key F9). The
blocks stop and the block about to run is lit. Each click on **Next block** (F10) runs that block only:
watch the board and the variables change, one block at a time. *Wait* blocks no longer make you wait in
step-by-step mode. With several scripts, they take turns. **Resume** (F9) runs the program at normal speed
again. Step by step works for blocks (also with "My code"), not for a whole program written in Python or
JavaScript.

While Live runs, a change in "My code" (Python or JavaScript) is applied too: the code is loaded again and
the blocks start over with it (variables go back to their start values; the board keeps its pins as they are until the blocks change them). A whole program typed in Python or JavaScript runs once from its start, so
a change in it asks you to stop Live and start it again.

The first time, Emboîte offers to install a small program on the board, *Emboîte live*, which listens
to the computer's orders (a few seconds): it asks first, because the program already uploaded to the board
is replaced (you can send it again with **Upload**). **Stop** during this install stops it: the board keeps its
program if the sending had not started yet. Click **Stop** to leave Live mode: the board's outputs are switched
off. Opening another project (New, Open, an example, Recent projects, or the recovery of an autosaved copy) also leaves Live mode the same way. For the board to work on its own, without the computer, use **Upload**.

**Without a board: the virtual board**. No board at hand? Choose the **Virtual board (no hardware)**
port, then click **Live** (it is chosen by itself when no board is plugged in). Your blocks run on a
board drawn on the screen: the *Virtual board* panel opens at the bottom of the window, with **the wiring
diagram of your project coming to life** on the right and the settings on the left. The button at the top
right of the diagram enlarges it.

- On the diagram, the **outputs** follow the blocks: LEDs light up (brighter or dimmer with PWM), the RGB
  LED takes its colour, the board's "L" LED follows pin 13, the servo arm and the stepper shaft turn, the
  LCD, OLED and 4-digit screens show their text, the NeoPixel strip and the LED matrix their colours, and
  the buzzer vibrates (with its sound, which the speaker button mutes).
- On the diagram too, **click and hold** a push button, the joystick (to press it down), the PIR motion
  sensor or the obstacle sensor: the board sees it while you hold it.
- On the left, the **settings** for what cannot be handled on a drawing: sliders of a potentiometer, a light
  sensor, the joystick's axes, a distance sensor or a DHT sensor (temperature and humidity); with the
  *Phone* blocks, type the phone's message at the bottom of the settings.

The parts shown are the ones of the wiring diagram, computed from your blocks. The rest of the Live mode
works too: step by step, variables, serial monitor, Python and JavaScript. The virtual board takes no
program: to **Upload**, plug in a real board and choose its port.

![The Button and LED example in Live mode on the virtual board: the push button of the diagram is held down, the red LED is on, the running blocks are lit and the Live values panel plots pin 2](../images/en/live-virtual-board.png)

## 8. Serial monitor

The **Serial monitor** button opens a panel showing what the board writes with the block
*write ... to the serial monitor*. Upload your program, then click **Connect** (speed 9600; for a program written in C++, choose the speed of its
`Serial.begin`: 9600, 19200, 57600 or 115200). A line typed at
the bottom is sent to the board. During an upload the monitor pauses, then reconnects. In Live mode the
panel shows what the blocks write. While Emboîte uses the board's port, other programs that try to
open it afterwards (Arduino IDE, another serial monitor, a second Emboîte window) are refused. On Linux
and macOS, a program that opened the port before Emboîte may not be refused: close it before connecting.

## 9. Wiring diagram

The **Wiring diagram** button (in the Blocks view as in the Code view) shows how to wire the parts **used
by your blocks**:

- **Wiring diagram**: the board, a breadboard and the parts, with one coloured wire per connection
  (wheel or double-click to zoom, drag to move around; with the keyboard + and - zoom, the arrows move;
  *Save the image* to print it);
- **Components to wire**: the same wiring as a table - each leg of each part, the board pin it goes to
  and what to put in between (for example the 220 Ω resistor of an LED); *Show the blocks* highlights the
  blocks concerned;
- **Example layout** (for an example): the hand-drawn layout.

![The Wiring diagram tab of the Button and LED example: the Arduino Uno board, a breadboard with the push button, the resistor and the LED, and one coloured wire per connection](../images/en/wiring-diagram.png)

**Program written as code**: in expert mode (whole program in C++, Python or JavaScript) and for "My
code", the diagram is computed from your code. Emboîte looks for the components in it:
`myServo.attach(9)` is a servo on pin 9, `DHT sensor(4, DHT22)` a DHT22 on pin 4, `pinMode(2,
INPUT_PULLUP)` with `digitalRead(2)` a button, `analogRead(A0)` an analog sensor, `tone(8, ...)` a buzzer,
`pulseIn()` a distance sensor, `digitalWrite` an LED (or other output)... Pins written as numbers or as
constants (`const int led = 13;`, `#define BUTTON 2`) are understood; a pin kept in a variable that changes
is not. The table tells on which line of the code each component was found.

The diagram also warns when a pin is used by two parts, when an I2C screen lost its SDA/SCL pins, or
when the parts need more current than a USB port gives.

Breadboard reminders: the 5 holes of a column (a to e, or f to j) are joined; the **+** (red) and **−**
(blue) rows along the edges are joined along their whole length. Red wire = 5V, black wire = GND.

## 10. Variables, functions and "My blocks"

### Variables

A variable is a box that remembers a value (a score, a distance...). In the *Variables* category, click
**Make a variable** and give it a name. Then use *set ... to ...*, *change ... by ...* and the round block
bearing its name. In Live mode its value shows on the right.

### Functions

A function gives a name to a group of blocks to reuse it (like Scratch's "My Blocks"). In the
*Functions* category, click **Make a function**, attach blocks under **define ...**, then use **call ...** as
many times as you like. A function does not run on its own at start-up, and it cannot call itself.
Right-click *define* to rename or delete it. Example: the [traffic light](tutorials/02-traffic-light.md).
When several scripts run side by side, each *call* writes the function's blocks out again: functions
that call other functions many times can become too big, and *Check* then says which call to change.

A function can also have **inputs** (up to 4): numbers that each *call* gives it. For instance a
*beep* function with the inputs *times* and *length* can beep 3 times quickly or once for a long time.
In the window of **Make a function** (or right-click *define* -> **Edit the function**), click **Add an
input** and give it a name. The *call* block then has a slot for each input, and the *Functions* category
has a block named after each input: put it inside the function (for instance in "repeat ... times") to use
the number of the call. Outside its function, this block has no number: *Check* tells you.

### My blocks

To keep a group of blocks **for all your projects**: right-click its first block -> **Save to My
blocks** (the blocks attached below are kept too). The group appears in the *My blocks* category: click
it to add it to your project. **Manage my blocks** renames, deletes, **exports** (a `.emblocs` file)
and **imports** them on another computer.

If your saved groups cannot be read (a damaged file, or groups saved by a newer version of
Emboîte), a message says so when the editor starts. Nothing is lost: groups from a newer version
are left as they are (update Emboîte to see them), and before a damaged file is replaced, a copy
named `library.damaged-....json` is kept in your data folder (the message tells where). If the file is
only busy (another program is using it), nothing is changed: start Emboîte again a moment later.

![The My blocks category: the Manage my blocks button and the group "Button that lights an LED" that was just saved](../images/en/my-blocks.png)

## 11. Write code: "My code"

When blocks are not enough, write your own functions in **C++**, **Python** or **JavaScript** next to the
blocks: they become new blocks.

![The Code view with the dark appearance: the Code of the blocks and My code tabs, and the Arduino code (C++) of the Button and LED example](../images/en/dark-code-view.png)

1. At the top, switch the **View** from *Blocks* to **Code**. The **Code of the blocks** tab shows the
   Arduino code made from your blocks (read-only).
2. **My code** tab: choose a language. An example appears (a `speed` variable, `blink` and `average`
   functions): change it or replace it. The editor colours the code and suggests completions (language
   words, Arduino functions, names already written).
3. Go back to the **Blocks** view: the **My code** category holds a block per function (with slots for its
   numbers), a block for a function's result, and blocks to read or change each variable (numbers, and
   `String` texts in C++). A constant, or a variable your code changes itself in one of its functions (its
   state, like `lamp` of a switch), only has a block to read it: a block changing it would disturb your
   code.

- In **C++**, your code is compiled with the blocks: *Check* and *Upload* work as usual.
- In **Python** or **JavaScript**, your code runs on the computer, with the **Live** button (with the
  Arduino functions `digitalWrite`, `analogRead`, `delay`...). *Upload* works too: your code is then
  translated to C++ and compiled with the blocks. If a line cannot be translated, the message gives its
  number. Numbers give the same results as in Live: `x * 100` does not wrap and `7 / 2` is 3.5.
- Errors in your code show on their line, only when you click *Check*, *Upload* or *Live*. *Delete my
  code* (in the tab) removes it from the project.
- **Change language**: choose another language for "My code" (or for the program in expert mode) and
  your code is **converted**: C++, Python and JavaScript in every direction, even the C++ made from the
  blocks that you did not change (only an empty example is replaced by the one of the new language). Variables, functions,
  if / else, loops and the Arduino functions are translated; what the conversion cannot translate stays as
  comments, and the message tells which lines to finish by hand (a line with very many brackets or
  operations in a row too).
- **Expert mode**: the whole program can also be written as text (*Whole program in C++, Python or
  JavaScript*); *Language help* lists the available functions. In C++, the program starts with "My code",
  then the code of your blocks; in Python or JavaScript, that same code is translated straight into the
  chosen language. Your blocks and "My code" are kept: going back to the blocks finds them,
  and going to expert mode again offers to take back the code you had written.

### Arduino libraries

A **library** adds ready-made functions to your C++ code (read an unusual sensor, decode JSON...).
Blocks install their own by themselves; for your own code, use the **Arduino libraries** button (books
icon, top right):

1. **Search** tab: type a name or a keyword (for example `json`), then *Search*. The first time, the list
   of libraries is downloaded (Internet needed). It is Arduino's official list (Library Manager), the same as
   on [docs.arduino.cc/libraries](https://docs.arduino.cc/libraries/): the link is given under the search.
   Descriptions are in English.
2. *Add to the project* installs the library (its latest version, or the one chosen in the list) and adds
   it to the project.
3. **This project** tab: shows the `#include <...>` line to write at the top of "My code".
   *Remove from the project* takes it off the list.
4. **Installed** tab: everything installed on the computer, with *Update* and *Uninstall*.

The libraries of the project are saved in the `.emboite` file: on another computer, *Check* installs them by
itself. If your code uses a library that is missing, the *Check* message gives its name and suggests
libraries that may contain it.

## 12. Projects: save, open, share

![The New project gallery: the blank project and the examples (Blink, Traffic light, Button and LED...) with their layout, their Beginner or Advanced level, their parts and a link to their tutorial](../images/en/gallery.png)

- **New** opens the gallery: a **blank project** or an **example** (with its parts and its diagram).
  Some examples come in several versions, to choose on the card: other parts (I2C or 16-pin screen), or
  another level - **Beginner** (blocks only) or **Advanced** (with "My code"). An opened example is a
  copy: save it to keep your changes.
- **Save** (Ctrl+S) writes an **`.emboite`** file, stored by default in `Documents/Emboite`. That file
  holds the whole project: it is what you send to someone, copy to a USB stick or hand in to your teacher.
  If you type a name without `.emboite` and a project already has that name, Emboîte asks before
  replacing it.
  The new file is written beside the old one and replaces it only once it is complete: if the computer
  stops during a save, the previous version stays.
  It is a zip archive: renamed to `.zip`, it shows `project.json` (the blocks) and the code you typed
  ("My code" in `my_code.cpp`, `.py` or `.js`; a program written as text in `program.cpp`, `.py` or `.js`).
- **Open** reads an `.emboite` back. On Windows, double-clicking an `.emboite` opens it too, and a project can be
  dropped on the Emboîte icon. If your project has unsaved changes, Emboîte first asks
  whether you really want to replace it (as for **New** and **Recent projects**).
  A project made with a newer Emboîte may hold blocks or settings your version does not know: it
  warns you that part or all of the project may be lost, and opens it only if you accept. To lose
  nothing, update Emboîte instead.
- **Recent projects** (the clock) reopens the latest projects, each with a picture of its blocks or code.
- **Autosave**: every 15 seconds a backup copy is kept. If the application or the computer stops,
  Emboîte offers to **recover** the project at the next start. Each window keeps its own copy:
  at start-up, a copy is offered only when the window that made it is closed, so another window still
  open does not see your work. If the copy cannot be written
  (a full disk, for instance), it is tried again, and after several failures a message asks you to
  save your project. A project opened by double-clicking its file replaces the backup copy, which is
  then no longer offered.

## 13. Wireless: Wi-Fi and Bluetooth (ESP32, ESP8266)

An ESP32 or ESP8266 board can be driven in Live mode **without a cable**:

- **Wi-Fi** (ESP32, ESP8266): start Live mode once over the USB cable. The board then creates its own
  **Emboite-xxxx** network (password `emboite-live`): connect the computer to it and choose the port
  **Wi-Fi - the board's network**. To choose another password (so that nobody nearby can drive your
  robot), put the **board's Wi-Fi password** block (Phone family) under "when the program starts", with
  8 to 63 letters, digits or signs (no accents), and start Live once over USB: Emboîte first asks
  you to confirm, then the board takes it (a project without this block never changes the board's
  password). Then
  connect the computer to "Emboite-..." with that password. In Python or JavaScript, write
  `boardWifiPassword("...")`. The Live mode over Bluetooth uses it too. The password is saved in the
  project: someone you give the project to can read it. The **Wi-Fi** button can also make it join the home or school network
  (the computer then keeps its Internet). If the board does not run the Live program yet, Emboîte first asks
  whether it may send it (the program already on the board is replaced); **Cancel** sends nothing.
- **Bluetooth** (ESP32): start Live mode once over the USB cable, then **Bluetooth** button -> **Look for
  boards** -> choose your "Emboite-..." board. On a Mac, first connect "Emboite-..." in *System Settings > Bluetooth*.
- **HC-05 / HC-06 Bluetooth module** (Uno, Nano, Mega): an Arduino board has no Bluetooth, but an HC-05
  or HC-06 module gives it one for the Live mode. **Bluetooth** button:
  1. Wire the module: VCC to 5V, GND to GND, **TXD** of the module to the pin that receives (10 by
     default), **RXD** of the module to the pin that sends (11 by default) through a voltage divider
     (1 kΩ between the pin and RXD, 2 kΩ between RXD and GND), as RXD only takes 3.3 V.
  2. With the board plugged in over USB, choose the pins and click **Save on the board**: the board
     remembers the pins. If it does not run the Live program yet, Emboîte first asks whether it
     may send it (the program already on the board is replaced); **Cancel** leaves the board as it is.
  3. In the computer's Bluetooth settings, pair "HC-05" (or "HC-06") with the code **1234** (or 0000),
     then **Look for boards** -> choose your module. On a Mac, then choose the port "Bluetooth - HC-05"
     in the port list.

  The blocks cannot use the two pins of the module: the Live mode says so and shows the blocks to
  change. Pins 0 and 1 stay for the USB cable. On a Mega, the pin that receives must be 10 to 13, 50 to
  53 or A8 to A15, or use one of its serial ports (19 and 18, 17 and 16, 15 and 14). The module is a
  plain serial link: if the computer goes away, the board does not know it and keeps its outputs; the
  **Stop** button switches them off.
- **Phone with a module** (Uno, Nano, Mega): add the **HC-05 / HC-06 Bluetooth module** block under
  "when the program starts", with the pins where the module is wired (same wiring as above). The
  *Phone* blocks then go through the module, when uploaded and in Live mode over the USB cable. On the
  phone, the app connects to "HC-05" (code 1234 or 0000). Without this block, Check says so.
- **Phone** (ESP32): the *Phone* blocks exchange messages with a Bluetooth terminal app on the phone
  (for example "Serial Bluetooth Terminal" on Android). See the [remote robot](tutorials/08-remote-robot.md).

Programs are always uploaded with the USB cable.

## 14. Keyboard shortcuts

| Shortcut (⌘ instead of Ctrl on a Mac) | Action |
|---|---|
| Ctrl+S | Save the project |
| Ctrl+C / Ctrl+X | Copy / cut the selected block, with the blocks below it |
| Ctrl+V | Paste |
| Ctrl+Z | Undo |
| Ctrl+Y or Ctrl+Shift+Z | Redo |
| Delete or Backspace | Delete the selected block |
| F9 / F10 | Live mode: pause or resume / run the next block |

While typing in a slot (a number, a text, the project name), these keys act on the text instead.

### Building a program without a mouse

The blocks can also be read, placed and edited with the keyboard. Press Tab until the block area (or
click in it), then:

| Key | Action |
|---|---|
| Arrows | Go from one block or field to the next |
| N / B | Go to the next or previous group of blocks |
| Enter | Edit the chosen field, or place the block chosen in the palette |
| T | Open the palette to choose a block |
| M | Move the block with the arrows, Enter to place it |
| X | Detach the block from the ones above |
| Esc | Leave the palette or a move |
| / | Show these keys in the application |


## 15. Troubleshooting

| What happens | What to do |
|---|---|
| The port list is empty | Click *Look for plugged-in boards*: if the boards cannot be looked for, a message tells why (nothing is shown at start-up). Try another cable (some carry no data) or another USB port. On Linux, check the `dialout` group ([install](#1-install-emboîte)). "Compatible" boards with a CH340 chip sometimes need a driver on Windows and macOS. |
| "This board's tools need Rosetta" (Mac with an Apple chip) | Click *Install Rosetta* in the notice (or type `softwareupdate --install-rosetta --agree-to-license` in the Terminal), then try again. |
| macOS: the port list shows `/dev/cu.debug-console` or `Bluetooth-Incoming-Port` | These ports belong to macOS, not to a board: update to 1.3.2 or newer, which hides them. With no board plugged in, choose *Virtual board*. |
| "The board's port cannot be used" | Another program uses the board: close the Arduino IDE or another serial monitor, then try again. |
| "The board's port is already used by another program or another Emboîte window" | Close the Arduino IDE, the other serial monitor or the other Emboîte window (or stop its Live mode and its serial monitor), then try again. If it appears when opening the serial monitor, stop the Live mode of this window first. |
| "A Python program is already running in Live mode" (Check) | Stop the Live mode (Stop button), then check again. |
| "This program uses too much memory" (Python) | A list or a text grows without end in a loop: empty it, or keep only its last values. |
| "This line is nested too deeply" (Python) | Split the line into several lines, with variables for the inner parts. |
| "This module is not available in Emboîte" (Python) | `json` and `pickle` cannot be used: keep your values in lists and variables. |
| "Emboîte cannot open its window" at start-up | On Windows, install Microsoft Edge WebView2 (the link is in the message), then start again. On Linux, install the WebKitGTK package (`libwebkit2gtk-4.1`). |
| "The board does not answer" | Unplug the board, plug it back in, choose its port again, then try again. Check that the right board is chosen (Uno, Nano...). |
| "The computer's Bluetooth is off or missing" | Switch Bluetooth on in the computer's settings (or plug in a Bluetooth adapter), then click *Look for boards* again. |
| "Bluetooth needs the bluez package" (Linux) | Install it (`sudo apt install bluez`), then try again. |
| "The board cannot be reached over Bluetooth" | The board must be on, close to the computer and running the Live program (name Emboite-...); an HC-05 / HC-06 module must first be paired with the computer. |
| "The board's address cannot be found on the network" (Wi-Fi) | The message comes within 5 seconds at most. Check the address, and that the computer is on the same Wi-Fi network as the board (or on its own network "Emboite-..."). |
| "The connection with the board was lost" (Wi-Fi, Bluetooth) | The board went off or too far away: check it, then start the Live mode again. |
| "The board refused a command (D 13)..." (Live) | The blocks keep running, but the board does not do what the block says: the pin of that block does not exist on this board, or it is reserved. Change the pin of the block. |
| "Your changes are not sent to the board yet: ..." (Live) | The blocks you just changed cannot run yet (for example an empty slot or a pin the board does not have). They are shown in the editor, and the board keeps running the previous blocks until you fix them. |
| The first upload is slow | Normal: the board's tools are downloaded once (Internet needed). |
| The program is sent but nothing happens | Open the *Wiring diagram* and compare it with your circuit: an LED the wrong way round (long leg = +), a wire in the wrong breadboard column, a missing GND... |
| An LED does not light | It may be the wrong way round, or without a resistor (it may have burnt out). Try it with the block *set pin ... to HIGH* alone. |
| The buzzer plays only one sound | Use a **passive** buzzer to play notes; an active buzzer only makes one sound. |
| The LCD screen stays blank | Turn the small contrast potentiometer (on the back of the I2C module, or the one wired to V0 for a 16-pin screen). |
| Saving the project fails | Check that the folder exists and that the disk has room, then save again, in the same folder or another one. The file saved before is not changed by a failed save. To see the exact reason (full disk, protected folder, file open elsewhere), start Emboîte from a terminal: it is written there. |
| The browser does not open ("Download", "Report a problem") | A message says so. Open your browser yourself and go to github.com/Zargith/Scratch2Arduino. On Linux, install `xdg-utils` so that links open. |
| A message says your settings could not be saved | Your personal folder is write-protected: the settings work until you close the app, then come back as before. Ask an adult to check the folder rights. |
| "Oops, the editor stopped" | Click *Start again*: your saved projects are not touched. If it happens again, send the details shown to the developers (see [contributing](../../CONTRIBUTING.md)). |
