"""Wiring pictures drawn by the core (`s2a-cli wiring --svg`), turned into a PNG by Firefox.

The core draws the diagram of any project from its blocks (the "Wiring" view of the editor). The
examples added since the core draws them have no hand-made function in wiring.py: their picture
is that SVG, laid on the same 1600 x 1000 page as the others and drawn twice as big.

Needs a built s2a-cli (`cmake --build build/<preset>`) and Firefox (its headless screenshot).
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
    """s2a-cli or Firefox cannot be found: the message says what to do."""


def find_s2a_cli(given: str | None = None) -> Path:
    if given:
        return Path(given)
    built = sorted(ROOT.glob("build/*/tools/s2a-cli/s2a-cli*"), key=lambda p: p.stat().st_mtime, reverse=True)
    found = [p for p in built if p.is_file() and os.access(p, os.X_OK)]
    if found:
        return found[0]
    on_path = shutil.which("s2a-cli")
    if on_path:
        return Path(on_path)
    raise ToolMissing("s2a-cli not found: build it (cmake --build build/<preset>) or pass --s2a-cli <path>")


def find_firefox(given: str | None = None) -> Path:
    if given:
        return Path(given)
    for candidate in FIREFOX_CANDIDATES:
        if Path(candidate).is_file():
            return Path(candidate)
    on_path = shutil.which("firefox")
    if on_path:
        return Path(on_path)
    raise ToolMissing("Firefox not found: install it or pass --firefox <path>")


def page(svg: Path) -> str:
    """An HTML page of the final size showing the SVG as big as it fits, centred."""
    return (
        "<!DOCTYPE html><html><body style=\"margin:0;background:" + BACKGROUND + "\">"
        f"<img src=\"{html.escape(svg.name)}\" style=\"display:block;width:{WIDTH * SCALE}px;"
        f"height:{HEIGHT * SCALE}px;object-fit:contain\"></body></html>"
    )


def render(name: str, output: Path, s2a_cli: Path, firefox: Path) -> None:
    """Writes the core drawing of example `name` to `output` (PNG, 3200 x 2000, palette)."""
    project = ROOT / "examples" / "projects" / name / "project.json"
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        svg, shot, profile = work / "wiring.svg", work / "shot.png", work / "profile"
        subprocess.run([str(s2a_cli), "wiring", str(project), "--svg", str(svg)], check=True,
                       stdout=subprocess.DEVNULL, timeout=60)
        (work / "page.html").write_text(page(svg), encoding="utf-8")
        # Its own profile: works while another Firefox is open, and leaves the user's untouched.
        profile.mkdir()
        subprocess.run([str(firefox), "--headless", "--profile", str(profile), "--screenshot", str(shot),
                        f"--window-size={WIDTH * SCALE},{HEIGHT * SCALE}", (work / "page.html").as_uri()],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
        with Image.open(shot) as image:
            # A palette, like the pictures of wiring.py: a few hundred kB instead of several MB.
            image.convert("RGB").quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).save(
                output, optimize=True)
