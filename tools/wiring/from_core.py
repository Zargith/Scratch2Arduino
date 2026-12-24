"""Wiring pictures drawn by the core (`emboite-cli wiring --svg`), turned into a PNG by Firefox.

The core draws the diagram of any project from its blocks (the "Wiring" view of the editor). The
examples added since the core draws them have no hand-made function in wiring.py: their picture
is that SVG, laid on the same 1600 x 1000 page as the others and drawn twice as big.

Needs a built emboite-cli (`cmake --build build/<preset>`) and Firefox (its headless screenshot).
"""

from __future__ import annotations

import html
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
WIDTH, HEIGHT, SCALE = 1600, 1000, 2
BACKGROUND = "#ECEFF1"  # the page colour of the core drawing and of wiring.py

# Examples whose picture is the core drawing, not a function of wiring.py.
CORE_DRAWN = ("countdown", "joystick-leds", "motion-alarm", "obstacle-alarm", "parking-barrier")

FIREFOX_CANDIDATES = (
    "/snap/firefox/current/usr/lib/firefox/firefox",  # Ubuntu: /usr/bin/firefox is a snap wrapper
    "/Applications/Firefox.app/Contents/MacOS/firefox",
    "C:/Program Files/Mozilla Firefox/firefox.exe",
)


class ToolMissing(RuntimeError):
    """emboite-cli or Firefox cannot be found or failed: the message says what to do."""


# Single-config builds (Makefiles, Ninja) and multi-config ones (Visual Studio: Release/, Debug/).
EMBOITE_CLI_PATTERNS = ("build/*/tools/emboite-cli/emboite-cli", "build/*/tools/emboite-cli/emboite-cli.exe",
                    "build/*/tools/emboite-cli/*/emboite-cli", "build/*/tools/emboite-cli/*/emboite-cli.exe")


def find_emb_cli(given: str | None = None) -> Path:
    """The emboite-cli given, else the newest one built in build/, else the one on the PATH."""
    if given:
        return Path(given)
    built = [p for pattern in EMBOITE_CLI_PATTERNS for p in ROOT.glob(pattern) if p.is_file() and os.access(p, os.X_OK)]
    if built:
        return max(built, key=lambda p: p.stat().st_mtime)
    on_path = shutil.which("emboite-cli")
    if on_path:
        return Path(on_path)
    raise ToolMissing("emboite-cli not found: build it (cmake --build build/<preset>) or pass --emboite-cli <path>")


def find_firefox(given: str | None = None) -> Path:
    """The Firefox given, else the usual install places, else the one on the PATH."""
    if given:
        return Path(given)
    for candidate in FIREFOX_CANDIDATES:
        if Path(candidate).is_file():
            return Path(candidate)
    on_path = shutil.which("firefox")
    if on_path:
        return Path(on_path)
    raise ToolMissing("Firefox not found: install it or pass --firefox <path>")


def run(command: list[str], timeout: int) -> None:
    """Runs a tool; its failure becomes a ToolMissing with what it printed, not a traceback."""
    try:
        subprocess.run(command, check=True, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired as late:
        raise ToolMissing(f"{command[0]} did not finish in {timeout} s") from late
    except subprocess.CalledProcessError as failed:
        said = (failed.stderr or failed.stdout or "").strip()[-500:]
        raise ToolMissing(f"{command[0]} failed (exit {failed.returncode}): {said}") from failed
    except OSError as missing:
        raise ToolMissing(f"{command[0]} cannot be run: {missing}") from missing


def page(svg: Path) -> str:
    """An HTML page of the final size showing the SVG as big as it fits, centred."""
    return (
        "<!DOCTYPE html><html><body style=\"margin:0;background:" + BACKGROUND + "\">"
        f"<img src=\"{html.escape(svg.name)}\" style=\"display:block;width:{WIDTH * SCALE}px;"
        f"height:{HEIGHT * SCALE}px;object-fit:contain\"></body></html>"
    )


def render(name: str, output: Path, emb_cli: Path, firefox: Path) -> None:
    """Writes the core drawing of example `name` to `output` (PNG, 3200 x 2000, palette)."""
    project = ROOT / "examples" / "projects" / name / "project.json"
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        svg, shot, profile = work / "wiring.svg", work / "shot.png", work / "profile"
        # In French, like the examples and the other pictures: the same picture on every computer.
        run([str(emb_cli), "wiring", str(project), "--svg", str(svg), "--lang", "fr"], 60)
        (work / "page.html").write_text(page(svg), encoding="utf-8")
        # Its own profile: works while another Firefox is open, and leaves the user's untouched.
        profile.mkdir()
        run([str(firefox), "--headless", "--profile", str(profile), "--screenshot", str(shot),
             f"--window-size={WIDTH * SCALE},{HEIGHT * SCALE}", (work / "page.html").as_uri()], 120)
        if not shot.is_file():
            raise ToolMissing(f"{firefox} wrote no screenshot (try another Firefox with --firefox)")
        with Image.open(shot) as image:
            if image.size != (WIDTH * SCALE, HEIGHT * SCALE):
                raise ToolMissing(f"{firefox} gave a {image.size[0]} x {image.size[1]} screenshot, not "
                                  f"{WIDTH * SCALE} x {HEIGHT * SCALE} (try another Firefox with --firefox)")
            # A palette, like the pictures of wiring.py: a few hundred kB instead of several MB.
            image.convert("RGB").quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).save(
                output, optimize=True)
