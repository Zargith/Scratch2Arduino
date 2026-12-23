# Emboîte live firmware (firmware/emboite_live)

`emboite_live.ino` is the sketch that the board runs in Live mode. It does nothing by itself: it waits for
text commands on the serial link (USB, an HC-05 / HC-06 module, or Wi-Fi and Bluetooth on the ESP
boards) and drives the pins the computer asks for. The computer runs the blocks, so a change of the
blocks changes the board at once, without a new upload.

The protocol reference is the header comment at the top of `emboite_live.ino` (before the includes): the commands, their
answers, the ESP and HC-05 extras, and the rules (pins 0 and 1 refused, an unknown command answers
`! <command>`, a line that is too long answers `! too long`). Read it there rather than in a copy.

## What the firmware does

- Speaks at 115200 baud, one command per line, and answers each command in the same link it came from.
- Says `EMB <protocol version>` when a computer sends `?`. The core compares this greeting with
  `kHello` (`core/include/emboite/live.hpp`): a firmware with another version is uploaded again.
- Switches every output off on `X`, and when the computer goes away on the Wi-Fi or Bluetooth links.
- The command families: pin modes and digital or PWM output, reads, buzzer (`T`), servo (`S`),
  ultrasonic (`U`), DHT (`H`), LCD and OLED text (`L`, `C`, `O`), NeoPixel (`N`), LED matrix (`G`),
  4-digit display (`F`), stepper (`Q`). ESP boards add Wi-Fi and password commands (`W`, `V`, `Z`, `I`).

## How it reaches a board

- The core embeds this file in `emb_core` (`core/CMakeLists.txt`, `emb_embed_resources`), so the
  Live mode and `emboite-cli live` upload it without a copy on disk.
- Live mode asks the child before replacing the program of the board, and uploads the firmware only
  when the board does not answer with the right greeting (see the Live sequence in
  [docs/architecture.md](../../docs/architecture.md#6-live-mode)).
- The upload goes through the bundled arduino-cli, like any sketch. The libraries the file includes
  (Adafruit NeoPixel, DHT, LiquidCrystal, U8x8, Servo or ESP32Servo...) are chosen by the board
  family (`#if defined(ARDUINO_ARCH_...)` blocks in the file).

## Compile it by hand

The CI compiles it for every board. With the command line tool, after a build of the project:

```bash
emboite-cli compile firmware/emboite_live --board uno
emboite-cli compile firmware/emboite_live --board esp32
```

Use `emboite-cli boards` for the list of board ids. `emboite-cli setup --board <id>` installs the tools of a
board first.

## Rules when you change it

- Adding a command: update the header comment, the `kHello` version in `core/include/emboite/live.hpp`
  (the core and the firmware must agree), and the interpreter and `LiveLink` side. The developer guide
  ("Add a call from the editor to the program" and the block recipes) lists the other places.
- Keep the AVR line limit in mind: `kMaxLine` is 48 characters on AVR boards and 120 on the ESP
  boards, so long texts are cut on AVR.
- CI compiles the firmware for each board family (job `build` in `.github/workflows/ci.yml`), so a
  change that breaks one board shows up there.
