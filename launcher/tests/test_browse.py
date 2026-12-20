"""The built-in file browser (no mouse on a handheld) and the PLAY rows."""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import metro_config  # noqa: E402
import metro_gui  # noqa: E402
import metro_pad  # noqa: E402
import metro_theme  # noqa: E402


class Pad:
    def use_browser(self):
        return True

    def ask_iso(self):
        raise AssertionError("the system dialog must not open")


class TestBrowser(unittest.TestCase):
    def test_from_setup_to_a_disc_and_back_out(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td).resolve()
            (root / "roms" / "sub").mkdir(parents=True)
            for n in ("b.CHD", "a.iso", ".hidden.iso", "note.txt"):
                (root / "roms" / n).write_bytes(b"x")
            ui = metro_gui.Ui(root / "data", system_theme="light")
            with mock.patch.object(metro_gui, "places", return_value=[("roms", root / "roms")]):
                ui.screen, ui.sel["setup"] = "setup", 0
                ui.key("ok", Pad())
                self.assertEqual((ui.screen, ui.browse_dir), ("browse", None))
                ui.key("ok", Pad())                                         # into the place
                self.assertEqual([n for n, _ in ui.browse_rows], ["sub/".replace("/", metro_gui.os.sep), "a.iso", "b.CHD"])
                ui.key("ok", Pad())                                         # into sub, empty
                self.assertEqual(ui.browse_rows, [])
                ui.frame()
                ui.key("back", Pad())
                self.assertEqual(ui.browse_dir, root / "roms")
                ui.key("down", Pad())
                ui.key("ok", Pad())                                         # a disc: back on setup, which looked at it
                self.assertEqual((ui.screen, ui.iso_status[0]), ("setup", "err"))     # not a real image
                ui.sel["setup"] = 0
                ui.key("ok", Pad())
                self.assertEqual((ui.screen, ui.browse_dir), ("browse", root / "roms"))    # where the last one was
                ui.key("back", Pad())
                ui.key("back", Pad())
                self.assertEqual(ui.screen, "setup")

    def test_a_folder_that_cannot_be_read_keeps_the_screen(self):
        with tempfile.TemporaryDirectory() as td:
            ui = metro_gui.Ui(Path(td), system_theme="light")
            self.assertFalse(ui.browse(Path(td) / "gone"))
            self.assertTrue(ui.message)

    def test_handheld(self):
        self.assertTrue(metro_gui.handheld({"SteamDeck": "1"}))


class TestPadLibrary(unittest.TestCase):
    def test_windows_takes_the_kits_sdl2_first(self):
        with tempfile.TemporaryDirectory() as td:
            dll = Path(td) / "deps" / "lib" / "SDL2.dll"          # where scripts/make_kit.py puts it
            dll.parent.mkdir(parents=True)
            dll.write_bytes(b"x")
            with mock.patch.object(sys, "platform", "win32"), mock.patch("ctypes.util.find_library", return_value=None):
                self.assertEqual(next(iter(metro_pad._candidates(Path(td)))), str(dll))


class TestConfirmButton(unittest.TestCase):
    """South (cross/A) confirms; on a Nintendo pad east does (its A). An explicit choice wins."""

    def test_rule(self):
        pad = metro_pad.Pad.__new__(metro_pad.Pad)
        pad.gcs, pad._axis = [object()], {}
        pad.sdl = type("S", (), {"SDL_GameControllerGetButton": staticmethod(lambda g, n: n == metro_pad.BTN_A),
                                 "SDL_GameControllerGetAxis": staticmethod(lambda g, n: 0)})()
        for confirm, style, kind, south_is in (("auto", "auto", "xbox", "ok"), ("auto", "auto", "playstation", "ok"),
                                               ("auto", "auto", "nintendo", "back"), ("auto", "nintendo", "xbox", "back"),
                                               ("cross", "auto", "nintendo", "ok"), ("circle", "auto", "xbox", "back")):
            pad.confirm, pad.style, pad.kinds = confirm, style, [kind]
            st = pad._state()
            self.assertEqual([k for k in ("ok", "back") if st[(0, k)]], [south_is], (confirm, style, kind))


class TestDrawingAnyText(unittest.TestCase):
    def test_a_log_line_with_line_breaks_is_drawn(self):
        """The pipeline opens each step with "\\n=== [1/7] ... ===": it froze the loading screen on a Steam Deck."""
        with tempfile.TemporaryDirectory() as td:
            ui = metro_gui.Ui(Path(td), system_theme="light")
            ui.screen, ui.last_log = "loading", "\n=== [1/7] Tools ===\r\n\u2028"
            ui.message = "failed:\nsecond line"
            ui.frame()
            metro_theme.text_image("a\rb\x1cc", metro_theme.font_for("ja", 19), (0, 0, 0))


class TestPlayRows(unittest.TestCase):
    def test_another_disc_only_while_a_game_is_missing(self):
        with tempfile.TemporaryDirectory() as td:
            ui = metro_gui.Ui(Path(td), system_theme="light")
            for ready, shown in ((["ce_kr"], True), (["ce_kr", "bs_kr"], False)):
                with mock.patch.object(metro_config, "ready_editions", return_value=ready):
                    self.assertEqual("other_disc" in [r for r, _ in ui.play_items()], shown)


if __name__ == "__main__":
    unittest.main()
