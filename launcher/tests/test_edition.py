"""Tests for metro_edition (CE-KR identification, sha256 check, disc_lba.txt)."""

from __future__ import annotations

import hashlib
import sys
import tempfile
import unittest
from pathlib import Path

LAUNCHER_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(LAUNCHER_DIR))

import metro_edition  # noqa: E402
from metro_pipeline import IsoEntry  # noqa: E402


class TestEdition(unittest.TestCase):
    def test_identify_ce_kr_without_app_ver(self):
        sfo = {"DISC_ID": "ULKS46190", "DISC_VERSION": "1.04", "TITLE": "DJMAX PORTABLE CLAZZIQUAI EDITION"}
        ed = metro_edition.identify(sfo)
        self.assertIsNotNone(ed)
        self.assertEqual(ed.key, "ce_kr")
        self.assertTrue(ed.supported)

    def test_identify_unknown_disc_returns_none(self):
        sfo = {"DISC_ID": "ULUS99999", "DISC_VERSION": "1.00"}
        self.assertIsNone(metro_edition.identify(sfo))

    def test_require_supported_errors(self):
        with self.assertRaises(metro_edition.EditionError):
            metro_edition.require_supported({"DISC_ID": "ULJM06034", "DISC_VERSION": "1.01"})
        with self.assertRaises(metro_edition.EditionError):
            metro_edition.require_supported(
                {"DISC_ID": "ULKS46190", "DISC_VERSION": "1.04"}, want="other"
            )

    def test_check_key(self):
        ed = metro_edition.check_key("ce_kr")
        self.assertEqual(ed.disc_id, "ULKS46190")
        with self.assertRaises(metro_edition.EditionError):
            metro_edition.check_key("bs_jp")
        bs = metro_edition.check_key("bs_kr")
        self.assertEqual((bs.disc_id, bs.disc_version), ("ULKS46189", "1.13"))

    def test_identify_bs_kr_and_data_dir_without_ce(self):
        ed = metro_edition.identify({"DISC_ID": "ULKS46189", "DISC_VERSION": "1.13"})
        self.assertEqual(ed.key, "bs_kr")
        self.assertEqual(metro_edition.edition_dir(Path("/d"), "bs_kr"), Path("/d/editions/bs_kr"))

    def test_check_executable_mismatch_raises(self):
        with self.assertRaises(metro_edition.EditionError):
            metro_edition.check_executable("ce_kr", b"\x7fELFnot-the-real-eboot")

    def test_check_executable_accepts_matching_sha256(self):
        fake = b"synthetic-module-bytes"
        expected = hashlib.sha256(fake).hexdigest()
        orig = metro_edition.EDITIONS["ce_kr"]
        patched = metro_edition.Edition(
            orig.key, orig.disc_id, orig.disc_version, orig.app_ver, expected, orig.title, orig.supported
        )
        metro_edition.EDITIONS["ce_kr"] = patched
        try:
            metro_edition.check_executable("ce_kr", fake)
        finally:
            metro_edition.EDITIONS["ce_kr"] = orig

    def test_write_disc_lba_sorted_and_idempotent(self):
        entries = [
            IsoEntry("PSP_GAME", 20, 2048, True),
            IsoEntry("PSP_GAME/USRDIR/stream.tpa", 200, 4096, False),
            IsoEntry("PSP_GAME/PARAM.SFO", 30, 512, False),
            IsoEntry("PSP_GAME/USRDIR/data.tpa", 100, 2048, False),
        ]
        with tempfile.TemporaryDirectory() as td:
            out = metro_edition.write_disc_lba(Path(td), entries)
            lines = [ln for ln in out.read_text(encoding="utf-8").splitlines() if not ln.startswith("#")]
            self.assertEqual(
                lines,
                [
                    "disc0:/PSP_GAME/PARAM.SFO 30",
                    "disc0:/PSP_GAME/USRDIR/data.tpa 100",
                    "disc0:/PSP_GAME/USRDIR/stream.tpa 200",
                ],
            )
            mtime = out.stat().st_mtime_ns
            metro_edition.write_disc_lba(Path(td), entries)
            self.assertEqual(out.stat().st_mtime_ns, mtime)


class TestMigrateMs(unittest.TestCase):
    """The old per-edition Memory Stick moves into the shared one; no save is ever overwritten or lost."""

    def put(self, p: Path, text: str) -> Path:
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
        return p

    def test_moves_once_and_logs(self):
        with tempfile.TemporaryDirectory() as td:
            d, log = Path(td), []
            old = d / "editions" / "bs_kr" / "ms" / "PSP" / "SAVEDATA" / "ULKS46189<>"
            self.put(old / "SD.BIN", "bs-save")
            self.put(old / "DATA.TPA", "bs-data")
            self.put(d / "ms" / "PSP" / "SAVEDATA" / "ULKS46190<>" / "SD.BIN", "ce-save")
            moved = metro_edition.migrate_ms(d, "bs_kr", log=log.append)
            new = d / "ms" / "PSP" / "SAVEDATA" / "ULKS46189<>"
            self.assertEqual(len(moved), 2)
            self.assertEqual((new / "SD.BIN").read_text(), "bs-save")
            self.assertEqual((new / "DATA.TPA").read_text(), "bs-data")
            self.assertEqual((d / "ms" / "PSP" / "SAVEDATA" / "ULKS46190<>" / "SD.BIN").read_text(), "ce-save")
            self.assertFalse((d / "editions" / "bs_kr" / "ms").exists())      # emptied, removed
            self.assertEqual(len(log), 2)
            self.assertEqual(metro_edition.migrate_ms(d, "bs_kr", log=log.append), [])    # a second run does nothing

    def test_never_overwrites_nor_deletes(self):
        with tempfile.TemporaryDirectory() as td:
            d, log = Path(td), []
            rel = Path("PSP/SAVEDATA/ULKS46189<>/SD.BIN")
            self.put(d / "ms" / rel, "newer-shared")
            self.put(d / "editions" / "bs_kr" / "ms" / rel, "older-edition")
            self.put(d / "editions" / "bs_kr" / "ms" / "PSP/SAVEDATA/ULKS46189<>/OTHER", "other")
            moved = metro_edition.migrate_ms(d, "bs_kr", log=log.append)
            self.assertEqual([m.name for m in moved], ["OTHER"])
            self.assertEqual((d / "ms" / rel).read_text(), "newer-shared")                 # not overwritten
            self.assertEqual((d / "editions" / "bs_kr" / "ms" / rel).read_text(), "older-edition")   # not deleted
            self.assertTrue(any("exists" in m for m in log))

    def test_default_edition_and_missing_folder_are_noops(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            self.put(d / "ms" / "PSP" / "SAVEDATA" / "X" / "SD.BIN", "ce")
            self.assertEqual(metro_edition.migrate_ms(d, "ce_kr"), [])
            self.assertEqual(metro_edition.migrate_ms(d, "bs_kr"), [])
            self.assertEqual((d / "ms" / "PSP" / "SAVEDATA" / "X" / "SD.BIN").read_text(), "ce")


if __name__ == "__main__":
    unittest.main()
