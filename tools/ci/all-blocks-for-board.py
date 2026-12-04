"""Writes examples/projects/all-blocks adapted to one board, for the CI compile of every block.

Usage: python3 -I tools/ci/all-blocks-for-board.py <board id> <main|phone> <all-blocks project.json> <output project.json>

all-blocks no longer fits in the 28 KB of the Leonardo and the Micro in one sketch: it is compiled in two
parts, "main" (every script but the one with the phone blocks) and "phone" (that script alone, only for
the boards that take the HC-05 / HC-06 module: "bluetoothModule" in resources/boards/<id>.json; for
the others nothing is written). Same rules as AllBlocksIsValidOnEveryBoardCompiledInCi
(core/tests/test_examples.cpp). Also:
- the Pico has no A0 to A5: the LED matrix goes on GP20 / GP21 / GP22, the other pins on its three
  analog inputs (A0 GP26, A1 GP27, A2 and A3 GP28).
- the ESP32 and the ESP8266 name their pins otherwise and have fewer: every pin gets one with the same
  abilities (PWM, analog input), some shared (ESP_PINS, kept the same as espPins in
  core/tests/all_blocks_for_board.hpp; a compile check only, not a wiring to follow).
"""
import json
import sys
from pathlib import Path

PICO_MATRIX_PINS = {"DIN_PIN": {"A4": "GP20"}, "CLK_PIN": {"A5": "GP21"}, "CS_PIN": {"A3": "GP22"}}
PICO_ANALOG_PINS = {"A0": "GP26", "A1": "GP27", "A2": "GP28", "A3": "GP28"}
ESP_PINS = {
    "esp32": {"2": "4", "3": "5", "4": "13", "5": "14", "6": "15", "7": "16", "8": "17", "9": "18",
              "10": "19", "11": "2", "12": "23", "13": "25", "A0": "32", "A1": "33", "A2": "26",
              "A3": "27", "A4": "21", "A5": "22"},
    "esp8266": {"2": "D7", "3": "D5", "4": "D6", "5": "D3", "6": "D4", "7": "D0", "8": "D6", "9": "D7",
                "10": "D8", "11": "D5", "12": "D6", "13": "D7", "A0": "A0", "A1": "A0", "A2": "D5",
                "A3": "D6", "A4": "D7", "A5": "D8"},
}


def blocks_of(block):
    yield block
    for value in block.get("inputs", {}).values():
        if isinstance(value, dict) and "block" in value:
            yield from blocks_of(value["block"])
    for stack in block.get("statements", {}).values():
        for child in stack:
            yield from blocks_of(child)


def uses_phone(script):
    return any(b["type"].startswith("phone_") for top in script["blocks"] for b in blocks_of(top))


def main(board_id, part, source, output):
    if part not in ("main", "phone"):
        sys.exit(__doc__)
    root = Path(__file__).resolve().parents[2]
    board = json.loads((root / "resources" / "boards" / f"{board_id}.json").read_text(encoding="utf-8"))
    project = json.loads(Path(source).read_text(encoding="utf-8"))
    if part == "phone" and not board.get("bluetoothModule", False):
        return
    keep_phone = part == "phone"
    project["scripts"] = [s for s in project["scripts"] if uses_phone(s) == keep_phone]
    if keep_phone:
        project["variables"], project["functions"] = [], []
    if board_id.startswith("pico"):
        for script in project["scripts"]:
            for top in script["blocks"]:
                for block in blocks_of(top):
                    fields = block.get("fields", {})
                    for name, value in fields.items():
                        renames = PICO_MATRIX_PINS.get(name, PICO_ANALOG_PINS if name.endswith("PIN") else {})
                        fields[name] = renames.get(value, value)
    if board_id in ESP_PINS:
        for script in project["scripts"]:
            for top in script["blocks"]:
                for block in blocks_of(top):
                    fields = block.get("fields", {})
                    for name, value in fields.items():
                        if name.endswith("PIN"):
                            fields[name] = ESP_PINS[board_id].get(value, value)
    Path(output).write_text(json.dumps(project, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


if __name__ == "__main__":
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    main(*sys.argv[1:])
