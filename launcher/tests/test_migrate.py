"""Data beside the program, and moving what older versions kept in the user's folder: the new folder wins, nothing is lost."""

from __future__ import annotations

import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import metro_config  # noqa: E402
import metro_launcher  # noqa: E402
import metro_migrate  # noqa: E402


def put(f: Path, text: str) -> None:
    f.parent.mkdir(parents=True, exist_ok=True)
    f.write_text(text)


class Base(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.root = Path(t.name).resolve()
        self.app, self.home = self.root / "app", self.root / "home"
        self.app.mkdir()
        self.old = self.home / "xdg" / "emotionalsense-metro"
        env = {"HOME": str(self.home), "XDG_DATA_HOME": str(self.home / "xdg"), "LOCALAPPDATA": str(self.home / "xdg"),
               "APPDATA": "", "APPIMAGE": str(self.app / "x.AppImage")}
        p = mock.patch.dict(os.environ, env)
        p.start()
        self.addCleanup(p.stop)
        for var in ("EMOTIONALSENSE_METRO_DATA", "RECOMPLAUNCHER_DATA"):
            os.environ.pop(var, None)


class TestWhere(Base):
    def test_beside_the_program_and_the_frontends_folder_first(self):
        self.assertEqual(metro_config.default_data_dir(), self.app / metro_config.DATA_NAME)
        (self.app / "recompdata").mkdir()
        self.assertEqual(metro_config.default_data_dir(), self.app / "recompdata")
        os.environ["RECOMPLAUNCHER_DATA"] = str(self.root / "quiver")
        self.assertEqual(metro_config.default_data_dir(), self.root / "quiver")

    def test_a_folder_chosen_by_hand_never_takes_the_players_data(self):
        self.assertFalse(metro_launcher._own_data(self.root / "scratch", self.root / "scratch"))
        self.assertTrue(metro_launcher._own_data(None, self.app / metro_config.DATA_NAME))
        self.assertTrue(metro_launcher._own_data(self.app / "recompdata", self.app / "recompdata"))
        os.environ.pop("APPIMAGE")                       # a source checkout
        self.assertFalse(metro_launcher._own_data(None, self.app))


class TestMove(Base):
    def test_an_empty_destination_takes_the_whole_folder(self):
        put(self.old / "disc" / "a", "disc")
        put(self.old / "ms/PSP/SAVEDATA/ULKS46190A/SD.BIN", "save")
        new = self.app / "recompdata"
        new.mkdir()
        self.assertTrue(metro_migrate.migrate(new, log=lambda s: None))
        self.assertEqual((new / "disc" / "a").read_text(), "disc")
        self.assertEqual((new / "ms/PSP/SAVEDATA/ULKS46190A/SD.BIN").read_text(), "save")
        self.assertFalse(self.old.exists())

    def test_the_new_folders_save_wins_and_the_old_one_is_backed_up(self):
        new = self.app / "recompdata"
        put(new / "ms/PSP/SAVEDATA/ULKS46190A/SD.BIN", "new")
        put(new / "launcher.json", "{}")
        put(self.old / "ms/PSP/SAVEDATA/ULKS46190A/SD.BIN", "old")
        put(self.old / "ms/PSP/SAVEDATA/ULKS46189A/SD.BIN", "only old")
        put(self.old / "metro_scores.json", "scores")
        put(self.old / "editions/bs_kr/metro_speed.json", "speed")
        put(self.old / "texpack/0123456789abcdef.png", "t")
        put(self.old / "disc" / "a", "disc")
        self.assertTrue(metro_migrate.migrate(new, log=lambda s: None))
        self.assertEqual((new / "ms/PSP/SAVEDATA/ULKS46190A/SD.BIN").read_text(), "new")
        self.assertEqual((new / "ms/PSP/SAVEDATA/ULKS46189A/SD.BIN").read_text(), "only old")
        self.assertEqual((new / "metro_scores.json").read_text(), "scores")
        self.assertEqual((new / "editions/bs_kr/metro_speed.json").read_text(), "speed")
        self.assertTrue((new / "texpack/0123456789abcdef.png").is_file())
        kept = list((new / "save-backup").rglob("SD.BIN"))
        self.assertEqual([k.read_text() for k in kept], ["old"])
        self.assertFalse(list(new.rglob("*.moving")))
        self.assertTrue((self.old / "disc" / "a").is_file())        # big folders are never copied
        self.assertFalse(metro_migrate.migrate(new, log=lambda s: None))   # once

    def test_settings_alone_do_not_keep_the_prepared_game_out(self):
        new = self.app / "recompdata"
        put(new / "launcher.json", "new")
        for f in ("disc/a", "module/eboot.elf", "prepared.json"):
            put(self.old / f, "x")
        self.assertTrue(metro_migrate.migrate(new, log=lambda s: None))
        self.assertTrue((new / "disc/a").is_file() and (new / "prepared.json").is_file())
        self.assertEqual((new / "launcher.json").read_text(), "new")

    def test_another_drive_moves_the_players_files_only(self):
        put(self.old / "disc" / "a", "disc")
        put(self.old / "ms/PSP/SAVEDATA/ULKS46190A/SD.BIN", "save")
        new = self.app / metro_config.DATA_NAME
        real = os.rename

        def rename(a, b):
            if Path(a) == self.old or self.old in Path(a).parents:
                raise OSError(18, "cross-device")
            real(a, b)

        with mock.patch.object(os, "rename", rename):
            self.assertTrue(metro_migrate.migrate(new, log=lambda s: None))
        self.assertEqual((new / "ms/PSP/SAVEDATA/ULKS46190A/SD.BIN").read_text(), "save")
        self.assertFalse((new / "disc").exists())


class TestFailure(Base):
    def test_a_save_that_cannot_be_moved_stops_the_launcher(self):
        new = self.app / "recompdata"
        put(new / "launcher.json", "{}")
        save = self.old / "ms/PSP/SAVEDATA/ULKS46190A/SD.BIN"
        put(save, "real")
        with mock.patch.object(metro_migrate, "_move_file", side_effect=OSError(28, "no space")):
            with self.assertRaises(metro_migrate.MigrateError):
                metro_migrate.migrate(new, log=lambda s: None)
            self.assertFalse(metro_launcher._settle_data(new, quiet=True))
        self.assertEqual(save.read_text(), "real")
        self.assertFalse((new / "ms").exists())


class TestNotice(Base):
    def test_the_note_survives_the_screens_clearing_their_message(self):
        import metro_gui
        data = self.root / "data"
        data.mkdir()
        with mock.patch.object(metro_migrate, "moved_to", [data]), mock.patch.object(metro_migrate, "backed_up", []):
            ui = metro_gui.Ui(data)
            ui.message = ""                             # what the rebuild after an update does
            self.assertEqual(ui.notice(), metro_gui.t("data.moved"))
            ui.message = "x"
            self.assertEqual(ui.notice(), "x")


if __name__ == "__main__":
    unittest.main()
