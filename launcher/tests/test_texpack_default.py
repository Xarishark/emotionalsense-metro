"""`tex_pack` auto: on when there is a pack to use; old configs; the player's own textures; the offer after a preparation."""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import metro_config  # noqa: E402
import metro_texpack as tp  # noqa: E402


def pack(edata: Path, *markers: str) -> Path:
    d = edata / "texpack"
    d.mkdir(parents=True, exist_ok=True)
    (d / "0123456789abcdef.png").write_bytes(b"x")
    for m in markers:
        (d / m).write_text("{}")
    return d


class TestAuto(unittest.TestCase):
    def test_auto_follows_the_pack(self):
        with tempfile.TemporaryDirectory() as td:
            ed = Path(td)
            self.assertEqual(tp.pack_arg(ed, "auto", "avideo4"), "off")
            d = pack(ed)
            self.assertEqual(tp.pack_arg(ed, "auto", "avideo4"), "on")
            (d / tp.BUILDING_MARKER).write_text("")
            self.assertTrue(tp.pack_arg(ed, "auto", "avideo4").endswith(tp.DISABLED_DIR))
            self.assertFalse(tp.pack_ready(ed, "avideo4"))

    def test_a_build_over_the_players_textures_never_marks_them_for_deletion(self):
        with tempfile.TemporaryDirectory() as td:
            ed = Path(td)
            d = pack(ed)
            job = tp.Job(ed, Path("g"), "avideo4")
            with mock.patch.object(tp, "build_pack", return_value=0), mock.patch.object(tp, "compress_pack"):
                job._build(ed / "src", None)
            self.assertTrue(json.loads((d / tp.COMPLETE_MARKER).read_text())["own"])
            self.assertFalse((d / tp.BUILDING_MARKER).exists())
            self.assertFalse(tp.needs_rebuild(ed, "dat2"))

    def test_an_old_off_becomes_auto_unless_a_pack_was_built(self):
        with tempfile.TemporaryDirectory() as td:
            data = Path(td)
            (data / "launcher.json").write_text(json.dumps({"tex_pack": "off"}))
            self.assertEqual(metro_config.load_config(data)["tex_pack"], "auto")
            self.assertEqual(json.loads((data / "launcher.json").read_text()), {"tex_pack": "auto", "tex_pack_migrated": True})
        with tempfile.TemporaryDirectory() as td:
            data = Path(td)
            (data / "launcher.json").write_text(json.dumps({"tex_pack": "off"}))
            pack(data, tp.COMPLETE_MARKER)
            self.assertEqual(metro_config.load_config(data)["tex_pack"], "off")

    def test_a_chosen_off_stays(self):
        with tempfile.TemporaryDirectory() as td:
            data = Path(td)
            metro_config.save_config(data, {"tex_pack": "off"})
            self.assertEqual(metro_config.load_config(data)["tex_pack"], "off")


class TestOffer(unittest.TestCase):
    def test_after_preparing_the_pack_is_offered_then_the_calibration(self):
        import metro_gui
        with tempfile.TemporaryDirectory() as td:
            ui = metro_gui.Ui(Path(td), system_theme="light")
            ui.offer_textures("bs_kr")
            self.assertEqual((ui.screen, ui.tp_edition, ui.tp_state), ("texpack", "bs_kr", "confirm"))
            ui.key("back", None)
            self.assertEqual(ui.screen, "calib_prompt")
            pack(Path(td))                                  # ce_kr already has textures: nothing to offer
            ui.offer_textures("ce_kr")
            self.assertEqual(ui.screen, "calib_prompt")


if __name__ == "__main__":
    unittest.main()
