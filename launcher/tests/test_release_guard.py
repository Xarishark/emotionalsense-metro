"""Tests for scripts/release_guard.py and scripts/check_delay_slots.py."""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO / "scripts"))

import check_delay_slots  # noqa: E402
import release_guard  # noqa: E402


class TestReleaseGuardAndDelaySlots(unittest.TestCase):
    def test_release_guard_clean_and_forbidden_entries(self):
        self.assertEqual(release_guard.violations(["README.md", "game/host.c", "launcher/metro_launcher.py"]), [])

        bad_samples = [
            "metro_funcs_000.c",
            "module/eboot.elf",
            "disc/PSP_GAME/PARAM.SFO",
            "ms/PSP/SAVEDATA/ULKS46190/SD.BIN",
            "ULKS46190DAT/DATA.TPA",
            "psp-files/game.iso",
            "disc_lba.txt",
            "game/EmotionalSense-Metro-game.exe",
            "game/libmetro_game_ce_kr.so",
            "game/metro_game_bs_kr.dll",
        ]
        for s in bad_samples:
            self.assertTrue(release_guard.violations([s]), f"expected violation for {s}")

    def test_release_guard_package_names(self):
        self.assertIsNone(release_guard.name_problem(Path("EmotionalSense-Metro-0.1.0-linux-x86_64.AppImage")))
        self.assertIsNone(release_guard.name_problem(Path("EmotionalSense-Metro-0.1.0-windows-x86_64.zip")))
        self.assertIsNone(release_guard.name_problem(Path("EmotionalSense-Metro-0.1.0-android-arm64.apk")))
        self.assertIsNotNone(release_guard.name_problem(Path("wrong-name.zip")))

    def test_check_delay_slots_detects_lost_slot(self):
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "metro_funcs_000.c"
            p.write_text("/* 00001000  addu $v0, $a0, $a1 */\n/* falls into next */\n")
            self.assertEqual(check_delay_slots.check_dir(td), [])

            p.write_text("/* 00001004  jal 0x00002000 */\n/* falls into 0x00001008 */\n")
            bad = check_delay_slots.check_dir(td)
            self.assertEqual(len(bad), 1)
            self.assertEqual(bad[0][1], "jal")


if __name__ == "__main__":
    unittest.main()
