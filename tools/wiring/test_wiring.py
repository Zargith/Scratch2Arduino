"""Tests of the wiring picture tools: python3 -m unittest discover -s tools/wiring (needs Pillow)."""

from __future__ import annotations

import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from PIL import Image

import from_core
import wiring

PROJECTS = wiring.ROOT / "examples" / "projects"


class EveryPictureCanBeRedrawn(unittest.TestCase):
    def test_each_shipped_picture_has_a_way_to_be_drawn(self) -> None:
        # Audit #208: five pictures came from no tool, so changing their pins left them wrong.
        shipped = {png.parent.name for png in PROJECTS.glob("*/wiring.png")}
        known = set(wiring.EXAMPLES) | set(from_core.CORE_DRAWN)
        self.assertEqual(sorted(shipped - known), [])

    def test_each_name_is_an_example_drawn_one_way_only(self) -> None:
        self.assertEqual(set(wiring.EXAMPLES) & set(from_core.CORE_DRAWN), set())
        for name in [*wiring.EXAMPLES, *from_core.CORE_DRAWN]:
            self.assertTrue((PROJECTS / name / "project.json").is_file(), name)


class Arguments(unittest.TestCase):
    def test_an_unknown_example_is_a_clear_error_not_a_traceback(self) -> None:
        errors = io.StringIO()
        with contextlib.redirect_stderr(errors), self.assertRaises(SystemExit) as stopped:
            wiring.arguments(["no-such-example"])
        self.assertEqual(stopped.exception.code, 2)
        self.assertIn("unknown example: no-such-example", errors.getvalue())

    def test_list_names_every_example(self) -> None:
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            self.assertEqual(wiring.main(["--list"]), 0)
        for name in [*wiring.EXAMPLES, *from_core.CORE_DRAWN]:
            self.assertIn(name, printed.getvalue())


class Drawing(unittest.TestCase):
    def test_draws_an_example_like_the_shipped_pictures(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(wiring.main(["--out", folder, "traffic-light"]), 0)
            with Image.open(Path(folder) / "traffic-light.png") as drawn, \
                    Image.open(PROJECTS / "traffic-light" / "wiring.png") as shipped:
                self.assertEqual(drawn.size, shipped.size)
                self.assertEqual(drawn.mode, "P")  # 256 colours: the editor bundles the pictures

    def test_every_hand_drawn_example_draws_without_error(self) -> None:
        # Audit #328: only the traffic light was drawn, a broken helper elsewhere went unseen.
        with tempfile.TemporaryDirectory() as folder:
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(wiring.main(["--out", folder, *wiring.EXAMPLES]), 0)
            for name in wiring.EXAMPLES:
                with Image.open(Path(folder) / f"{name}.png") as drawn, \
                        Image.open(PROJECTS / name / "wiring.png") as shipped:
                    self.assertEqual(drawn.size, shipped.size, name)
                    # Not a blank page: the picture holds several colours (parts, wires, labels).
                    self.assertGreater(len(drawn.convert("RGB").getcolors(maxcolors=1 << 20) or []), 8, name)

    def test_the_core_drawing_fills_the_same_page(self) -> None:
        html = from_core.page(Path("/tmp/a<b>.svg"))
        self.assertIn('src="a&lt;b&gt;.svg"', html)
        self.assertIn("width:3200px;height:2000px;object-fit:contain", html)
        self.assertIn(from_core.BACKGROUND, html)

    def test_a_failing_tool_says_why_without_a_traceback(self) -> None:
        failing = [sys.executable, "-c", "import sys; sys.stderr.write('no such project'); sys.exit(3)"]
        with self.assertRaisesRegex(from_core.ToolMissing, r"exit 3\): no such project"):
            from_core.run(failing, 30)

    def test_a_missing_tool_says_what_to_do(self) -> None:
        with tempfile.TemporaryDirectory() as folder, \
                mock.patch.object(from_core, "ROOT", Path(folder)), \
                mock.patch("shutil.which", return_value=None), \
                self.assertRaisesRegex(from_core.ToolMissing, "--emboite-cli"):
            from_core.find_emb_cli()


if __name__ == "__main__":
    unittest.main()
