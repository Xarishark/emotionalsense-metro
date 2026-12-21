"""R47/R81: on Linux and Windows "Play" always opens the shell (the game is only a library: .so, DLL), with one edition or two, saves or not."""
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import metro_config  # noqa: E402
import metro_edition  # noqa: E402
import metro_env  # noqa: E402
import metro_launcher  # noqa: E402
import metro_pipeline  # noqa: E402
import metro_texpack  # noqa: E402


def touch(p: Path) -> None:
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_bytes(b"x")


def stage(d: Path, editions=("ce_kr", "bs_kr"), saves=("ce_kr", "bs_kr"), shell=True) -> None:
    for k in editions:
        touch(metro_config.game_binary(d, k))
        touch(metro_config.game_lib(d, k))
    for k in saves:
        touch(metro_config.edition_save(d, k))
    if shell:
        touch(metro_config.shell_binary(d))


class TestShellChoice(unittest.TestCase):
    def pick(self, cfg=None, **kw):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            stage(d, **kw)
            return metro_config.shell_editions(d, {"edition": "bs_kr", "renderer": "auto", **(cfg or {})})

    def test_both_ready_uses_the_shell(self):
        self.assertEqual(self.pick(), ["ce_kr", "bs_kr"])

    def test_one_edition_no_save_or_other_renderer_still_use_the_shell(self):
        self.assertEqual(self.pick(editions=("bs_kr",)), ["bs_kr"])
        self.assertEqual(self.pick(saves=()), ["ce_kr", "bs_kr"])
        self.assertEqual(self.pick({"renderer": "software"}), ["ce_kr", "bs_kr"])
        with tempfile.TemporaryDirectory() as td:
            stage(Path(td))
            self.assertEqual(metro_config.shell_editions(Path(td), {"edition": "ce_kr"}, platform="darwin"), [])   # no shell there: the executable

    def test_windows_runs_the_shell_with_a_dll_per_edition(self):
        self.assertEqual(metro_env.game_lib_name("ce_kr", "win32"), "metro_game_ce_kr.dll")
        self.assertEqual(metro_env.game_lib_name("bs_kr", "linux"), "libmetro_game_bs_kr.so")
        self.assertEqual(metro_env.shell_name("win32"), "emotionalsense-metro-shell.exe")
        self.assertEqual(metro_env.shell_name("linux"), "emotionalsense-metro-shell")
        self.assertTrue(metro_config.on_shell("win32") and metro_config.on_shell("linux") and not metro_config.on_shell("darwin"))
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            stage(d)
            for k in ("ce_kr", "bs_kr"):
                touch(metro_config.game_lib(d, k, "win32"))
            self.assertEqual(metro_config.shell_editions(d, {"edition": "ce_kr"}, platform="win32"), ["ce_kr", "bs_kr"])
            cmd = metro_config.game_cmd(metro_config.game_lib(d, "bs_kr", "win32"), ["--frames", "9"])   # a DLL is never run itself
            self.assertEqual(cmd[1], "--nowindow")
            self.assertEqual(cmd[-3:], ["--", "--frames", "9"])

    def test_command_starts_at_the_chosen_edition_with_the_same_options(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            stage(d)
            cfg = {"edition": "bs_kr", "scale": 3, "fullscreen": "1", "buttons": "xbox", "speed": "respect", "high_fps": "off",
                   "tex_pack": "on", "verbose": True}
            sh = metro_config.build_launch_cmd(d, cfg, ["--frames", "9"])
            ex = metro_config.build_run_cmd(d, cfg, ["--frames", "9"])
            self.assertEqual(sh[0], str(metro_config.shell_binary(d)))
            self.assertEqual(sh[sh.index("--start") + 1], "bs")
            self.assertIn("--switch", sh)
            self.assertEqual(sh[sh.index("--window") + 1], "1440x816")
            self.assertEqual(sh[sh.index("--fullscreen") + 1], "on")
            # both read (and the in-game options write) the launcher's own launcher.json, not the edition folder's
            self.assertEqual(sh[sh.index("--config") + 1], str(d))
            self.assertEqual(ex[ex.index("--config") + 1], str(d))
            # the per-game arguments carry the edition and its own texture pack, never the other's
            self.assertIn("ce=--edition", sh)
            self.assertIn("bs=bs_kr", sh)
            self.assertEqual(sum(a.endswith("--tex-pack") for a in sh), 2)
            self.assertIn(f"bs={metro_texpack.pack_arg(metro_edition.edition_dir(d, 'bs_kr'), 'on', 'avideo4')}", sh)
            # after "--" the options are the executable's, minus --data/--ms/--edition/--tex-pack (per game)
            shared = sh[sh.index("--") + 1:]
            for opt in ("--buttons", "xbox", "--speed", "respect", "--high-fps", "off", "--verbose", "--frames", "9"):
                self.assertIn(opt, shared)
                self.assertIn(opt, ex)
            for opt in ("--data", "--ms", "--edition", "--tex-pack"):
                self.assertNotIn(opt, shared)

    def test_one_edition_is_one_game_in_the_shell_and_a_comma_in_a_path_is_fine(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td) / "a,b"
            stage(d, editions=("ce_kr",), saves=())
            cmd = metro_config.build_launch_cmd(d, {"edition": "bs_kr"})
            self.assertEqual(cmd[0], str(metro_config.shell_binary(d)))
            self.assertEqual(cmd[cmd.index("--start") + 1], "ce")       # the default is not ready: the one that is
            self.assertEqual(sum(a == "--game" for a in cmd), 1)
            lib, data, ms = cmd[cmd.index("--game") + 1].split("=", 1)[1].split(metro_config.SEP)
            self.assertEqual((lib, data), (str(metro_config.game_lib(d, "ce_kr")), str(d)))

    def test_game_cmd_runs_a_library_through_the_shell_without_its_window(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            stage(d, editions=("bs_kr",))
            cmd = metro_config.game_cmd(metro_config.game_lib(d, "bs_kr"), ["--frames", "9"])
            self.assertEqual(cmd[:2], [str(metro_config.shell_binary(d)), "--nowindow"])
            self.assertEqual(cmd[-3:], ["--", "--frames", "9"])
            self.assertEqual(metro_config.game_cmd(Path("/x/game/emotionalsense-metro"), ["-a"]), ["/x/game/emotionalsense-metro", "-a"])

    def test_save_path_is_the_shared_memory_stick(self):
        d = Path("/d")
        self.assertEqual(metro_config.edition_save(d, "bs_kr"), d / "ms/PSP/SAVEDATA" / metro_edition.EDITIONS["bs_kr"].disc_id / "SD.BIN")


class TestOlderBuilds(unittest.TestCase):
    """An edition built by the program before the shell (Windows: EmotionalSense-Metro-game.exe) is rebuilt from the extracted disc, no image asked."""

    def mark(self, d: Path, k: str, version: str) -> None:
        p = metro_edition.edition_dir(d, k) / "prepared.json"
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(json.dumps({"version": version, "edition": k}), encoding="utf-8")

    def test_old_executable_is_stale_a_current_library_is_not(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            touch(metro_edition.edition_dir(d, "ce_kr") / "game" / metro_config.GAME_BIN)
            self.mark(d, "ce_kr", metro_pipeline.VERSION)
            touch(metro_config.game_lib(d, "bs_kr"))
            self.mark(d, "bs_kr", metro_pipeline.VERSION)
            self.assertEqual(metro_launcher.stale_editions(d), ["ce_kr"])
            touch(metro_config.game_lib(d, "ce_kr"))
            self.assertEqual(metro_launcher.stale_editions(d), [])
            self.mark(d, "bs_kr", "0.0.1")
            self.assertEqual(metro_launcher.stale_editions(d), ["bs_kr"])

    def test_run_rebuilds_an_old_build_instead_of_asking_for_the_disc(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            touch(metro_edition.edition_dir(d, "ce_kr") / "game" / metro_config.GAME_BIN)
            self.mark(d, "ce_kr", metro_pipeline.VERSION)
            with mock.patch.object(metro_launcher, "run_game", return_value=0) as run, \
                    mock.patch.object(metro_launcher, "_open_window", side_effect=AssertionError("asked for the disc")):
                self.assertEqual(metro_launcher.main(["--data", td, "--run"]), 0)
            self.assertTrue(run.called)

    def test_nothing_built_is_not_stale(self):
        with tempfile.TemporaryDirectory() as td:
            self.mark(Path(td), "ce_kr", "0.0.1")
            self.assertEqual(metro_launcher.stale_editions(Path(td)), [])


if __name__ == "__main__":
    unittest.main()
