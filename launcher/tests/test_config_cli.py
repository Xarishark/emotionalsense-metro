"""Tests for metro_config (`launcher.json`), env sanitization, and CLI."""

from __future__ import annotations

import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

LAUNCHER_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(LAUNCHER_DIR))

import metro_config  # noqa: E402
import metro_edition  # noqa: E402
import metro_env  # noqa: E402
import metro_launcher  # noqa: E402
import metro_pipeline  # noqa: E402
from test_cso_iso import build_sfo, build_synthetic_iso  # noqa: E402


class TestConfigAndCli(unittest.TestCase):
    def test_save_and_load_launcher_json(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            metro_config.save_config(
                d,
                {
                    "renderer": "vulkan",
                    "internal_scale": 3,
                    "scale": 2,
                    "fullscreen": "1",
                    "verbose": True,
                    "perf": True,
                    "unknown_option": "ignored",
                },
            )
            loaded = metro_config.load_config(d)
            self.assertEqual(loaded["renderer"], "vulkan")
            self.assertEqual(loaded["internal_scale"], 3)
            self.assertEqual(loaded["scale"], 2)
            self.assertEqual(loaded["fullscreen"], "1")
            self.assertTrue(loaded["verbose"])
            self.assertTrue(loaded["perf"])
            self.assertNotIn("unknown_option", loaded)

    def test_build_run_cmd_and_env(self):
        cfg = {
            "edition": "ce_kr",
            "renderer": "vulkan",
            "scale": 2,
            "internal_scale": 4,
            "fullscreen": "0",
            "fps": 60,
            "verbose": True,
            "perf": True,
            "trace_audio": True,
        }
        cmd = metro_config.build_run_cmd(Path("/tmp/metro-data"), cfg, ["--frames", "300"])
        self.assertIn("--renderer", cmd)
        self.assertIn("vulkan", cmd)
        self.assertIn("--internal-scale", cmd)
        self.assertIn("4", cmd)
        self.assertIn("--verbose", cmd)
        self.assertEqual(cmd[-2:], ["--frames", "300"])

        env = metro_config.build_run_env(cfg, {"LD_LIBRARY_PATH": "/opt/steam-runtime/lib:/usr/lib"})
        self.assertEqual(env["EMOTIONALSENSE_METRO_LOG"], "1")
        self.assertEqual(env["EMOTIONALSENSE_METRO_PERF"], "1")
        self.assertEqual(env["EMOTIONALSENSE_METRO_TRACE_AUDIO"], "1")
        self.assertEqual(env["LD_LIBRARY_PATH"], "/usr/lib")

    def test_respect_options(self):
        d = metro_config.validate_config({})
        # Round 66: the defaults are the Respect score and (CE-only) auto-fever; speed stays the PSP's
        self.assertEqual((d["speed"], d["fever"], d["score"]), ("original", "respect", "respect"))
        cfg = metro_config.validate_config({"speed": "respect", "fever": "bogus", "score": "respect"})
        self.assertEqual((cfg["speed"], cfg["fever"], cfg["score"]), ("respect", "respect", "respect"))
        cmd = metro_config.build_run_cmd(Path("/tmp/m"), cfg)
        self.assertEqual(cmd[cmd.index("--speed") + 1], "respect")
        self.assertEqual(cmd[cmd.index("--fever") + 1], "respect")
        self.assertEqual(cmd[cmd.index("--score") + 1], "respect")
        env = metro_config.build_run_env(cfg, {})
        self.assertEqual(env["EMOTIONALSENSE_METRO_SPEED"], "respect")
        self.assertEqual(env["EMOTIONALSENSE_METRO_FEVER"], "respect")
        self.assertEqual(env["EMOTIONALSENSE_METRO_SCORE"], "respect")
        # the Black Square receives it too (R71: fired by the same trigger as on the Clazziquai)
        bs = metro_config.validate_config({"edition": "bs_kr", "speed": "respect", "fever": "respect", "score": "respect"})
        bs_cmd = metro_config.build_run_cmd(Path("/tmp/m"), bs)
        self.assertEqual(bs_cmd[bs_cmd.index("--fever") + 1], "respect")
        self.assertEqual(bs_cmd[bs_cmd.index("--score") + 1], "respect")
        self.assertEqual(metro_config.build_run_env(bs, {})["EMOTIONALSENSE_METRO_FEVER"], "respect")
        with tempfile.TemporaryDirectory() as td:
            metro_config.save_config(Path(td), cfg)
            self.assertEqual(json.loads((Path(td) / "launcher.json").read_text())["speed"], "respect")
            self.assertEqual(metro_config.load_config(Path(td))["score"], "respect")

    def test_link_charts_option(self):
        d = metro_config.validate_config({})
        self.assertEqual(d["link_charts"], "on")
        self.assertNotIn("son_of_sun_full", d)
        cfg = metro_config.validate_config({"link_charts": "off"})
        self.assertEqual(cfg["link_charts"], "off")
        env = metro_config.build_run_env(cfg, {})
        self.assertEqual(env["EMOTIONALSENSE_METRO_LINK_CHARTS"], "0")
        args = metro_launcher.build_parser().parse_args(["--link-charts", "off"])
        merged = metro_launcher._apply_cli_overrides(dict(metro_config.CONFIG_DEFAULTS), args)
        self.assertEqual(merged["link_charts"], "off")

    def test_cli_respect_flags(self):
        self.assertEqual(metro_config.validate_config({})["judgment"], "respect")
        cmd = metro_config.build_run_cmd(Path("/tmp/metro-data"), metro_config.validate_config({"judgment": "respect"}))
        self.assertEqual(metro_config.validate_config({"judgment": "nope"})["judgment"], "respect")
        self.assertEqual(cmd[cmd.index("--judgment") + 1], "respect")
        args = metro_launcher.build_parser().parse_args(["--speed", "respect", "--fever", "original"])
        merged = metro_launcher._apply_cli_overrides(dict(metro_config.CONFIG_DEFAULTS), args)
        self.assertEqual((merged["speed"], merged["fever"], merged["score"]), ("respect", "original", "respect"))
        with self.assertRaises(SystemExit):
            with redirect_stderr(io.StringIO()):
                metro_launcher.build_parser().parse_args(["--score", "x"])

    def test_unlock_all_option(self):
        d = metro_config.validate_config({})
        self.assertEqual(d["unlock_all"], "on")
        self.assertNotIn("--unlock-all", metro_config.build_run_cmd(Path("/tmp/m"), d))
        self.assertNotIn("EMOTIONALSENSE_METRO_UNLOCK_ALL", metro_config.build_run_env(d, {}))

        self.assertEqual(metro_config.validate_config({"unlock_all": False})["unlock_all"], "off")
        self.assertEqual(metro_config.validate_config({"unlock_all": "0"})["unlock_all"], "off")
        self.assertEqual(metro_config.validate_config({"unlock_all": True})["unlock_all"], "on")
        self.assertEqual(metro_config.validate_config({"unlock_all": "bogus"})["unlock_all"], "on")

        cfg_off = metro_config.validate_config({"unlock_all": "off"})
        cmd = metro_config.build_run_cmd(Path("/tmp/m"), cfg_off)
        self.assertEqual(cmd[cmd.index("--unlock-all") + 1], "off")
        self.assertEqual(metro_config.build_run_env(cfg_off, {})["EMOTIONALSENSE_METRO_UNLOCK_ALL"], "off")

        with tempfile.TemporaryDirectory() as td:
            metro_config.save_config(Path(td), cfg_off)
            self.assertEqual(metro_config.load_config(Path(td))["unlock_all"], "off")

        args = metro_launcher.build_parser().parse_args(["--unlock-all", "off"])
        merged = metro_launcher._apply_cli_overrides(dict(metro_config.CONFIG_DEFAULTS), args)
        self.assertEqual(merged["unlock_all"], "off")

    def test_black_square_play_options(self):
        """Round 42/66: the BS-only options (autocorrect off, green notes off by default) reach only the Black Square."""
        d = metro_config.validate_config({"edition": "bs_kr"})
        self.assertEqual([d[k] for k in metro_config.BS_PLAY], ["strict", "normal"])
        # the defaults differ from "original", so they are passed to the Black Square
        cmd_d = metro_config.build_run_cmd(Path("/tmp/m"), d)
        self.assertEqual(cmd_d[cmd_d.index("--key-match") + 1], "strict")
        self.assertEqual(cmd_d[cmd_d.index("--green-notes") + 1], "normal")
        self.assertNotIn("--analog-intro", cmd_d)
        on = {"key_match": "strict", "green_notes": "normal"}
        bs = metro_config.validate_config({"edition": "bs_kr", **on})
        cmd = metro_config.build_run_cmd(Path("/tmp/m"), bs)
        env = metro_config.build_run_env(bs, {})
        for k, v in on.items():
            self.assertEqual(cmd[cmd.index("--" + k.replace("_", "-")) + 1], v)
            self.assertEqual(env["EMOTIONALSENSE_METRO_" + k.upper()], v)
        ce = metro_config.validate_config({"edition": "ce_kr", **on})
        self.assertNotIn("--key-match", metro_config.build_run_cmd(Path("/tmp/m"), ce))
        self.assertNotIn("EMOTIONALSENSE_METRO_KEY_MATCH", metro_config.build_run_env(ce, {}))
        self.assertEqual(metro_config.validate_config({"key_match": "bogus"})["key_match"], "strict")
        args = metro_launcher.build_parser().parse_args(["--green-notes", "normal"])
        merged = metro_launcher._apply_cli_overrides(dict(metro_config.CONFIG_DEFAULTS), args)
        self.assertEqual((merged["key_match"], merged["green_notes"]), ("strict", "normal"))
        # Round 44: the analog-opening skip is hidden; a launcher.json with it changes nothing in the run
        hid = metro_config.validate_config({"edition": "bs_kr", "analog_intro": "skip"})
        self.assertNotIn("--analog-intro", metro_config.build_run_cmd(Path("/tmp/m"), hid))
        self.assertNotIn("EMOTIONALSENSE_METRO_ANALOG_INTRO", metro_config.build_run_env(hid, {}))

    def test_internal_scale_auto(self):
        self.assertEqual(metro_config.validate_config({})["internal_scale"], 0)
        with tempfile.TemporaryDirectory() as td:
            (Path(td) / "launcher.json").write_text('{"internal_scale": 1}')     # the old default, not a choice
            cfg = metro_config.load_config(Path(td))
            self.assertEqual(cfg["internal_scale"], 0)
            cfg["internal_scale"] = 1                                           # chosen now: it stays
            metro_config.save_config(Path(td), cfg)
            self.assertEqual(metro_config.load_config(Path(td))["internal_scale"], 1)
        cmd = metro_config.build_run_cmd(Path("/tmp/m"), {"internal_scale": 1})
        self.assertEqual(cmd[cmd.index("--internal-scale") + 1], "1")           # without the flag the game could not tell 1x from unset

    def test_buttons_and_confirm_options(self):
        d = metro_config.validate_config({})
        self.assertEqual((d["buttons"], d["confirm"]), ("auto", "auto"))
        self.assertEqual(metro_config.validate_config({"confirm": "original"})["confirm"], "auto")   # the old saved default
        self.assertNotIn("--buttons", metro_config.build_run_cmd(Path("/tmp/m"), d))
        self.assertNotIn("--confirm", metro_config.build_run_cmd(Path("/tmp/m"), d))

        cfg = metro_config.validate_config({"buttons": "xbox", "confirm": "cross"})
        self.assertEqual((cfg["buttons"], cfg["confirm"]), ("xbox", "cross"))
        self.assertEqual(metro_config.validate_config({"buttons": "bad", "confirm": "bad"})["buttons"], "auto")
        for v in ("auto", "playstation", "xbox", "steamdeck", "nintendo", "keyboard"):
            self.assertEqual(metro_config.validate_config({"buttons": v})["buttons"], v)
        deck = metro_config.validate_config({"buttons": "steamdeck"})
        self.assertEqual(metro_config.build_run_env(deck, {})["EMOTIONALSENSE_METRO_BUTTONS"], "steamdeck")
        ps = metro_config.validate_config({"buttons": "playstation"})   # no longer the default: it must be passed on
        self.assertEqual(metro_config.build_run_env(ps, {})["EMOTIONALSENSE_METRO_BUTTONS"], "playstation")

        cmd = metro_config.build_run_cmd(Path("/tmp/m"), cfg)
        self.assertEqual(cmd[cmd.index("--buttons") + 1], "xbox")
        self.assertEqual(cmd[cmd.index("--confirm") + 1], "cross")
        env = metro_config.build_run_env(cfg, {})
        self.assertEqual(env["EMOTIONALSENSE_METRO_BUTTONS"], "xbox")
        self.assertEqual(env["EMOTIONALSENSE_METRO_CONFIRM"], "cross")

        with tempfile.TemporaryDirectory() as td:
            metro_config.save_config(Path(td), cfg)
            loaded = metro_config.load_config(Path(td))
            self.assertEqual((loaded["buttons"], loaded["confirm"]), ("xbox", "cross"))

        args = metro_launcher.build_parser().parse_args(["--buttons", "nintendo", "--confirm", "cross"])
        merged = metro_launcher._apply_cli_overrides(dict(metro_config.CONFIG_DEFAULTS), args)
        self.assertEqual((merged["buttons"], merged["confirm"]), ("nintendo", "cross"))

    def test_high_fps_option(self):
        d = metro_config.validate_config({})
        self.assertEqual(d["high_fps"], "auto")
        self.assertNotIn("--high-fps", metro_config.build_run_cmd(Path("/tmp/m"), d))
        self.assertNotIn("EMOTIONALSENSE_METRO_HIGH_FPS", metro_config.build_run_env(d, {}))

        for valid in ("off", "on", "75", "90", "120", "144", "165", "240"):
            self.assertEqual(metro_config.validate_config({"high_fps": valid})["high_fps"], valid)
        for bad in ("60", "30", "bogus", "2000"):
            self.assertEqual(metro_config.validate_config({"high_fps": bad})["high_fps"], "auto")

        cfg = metro_config.validate_config({"high_fps": "120"})
        cmd = metro_config.build_run_cmd(Path("/tmp/m"), cfg)
        self.assertEqual(cmd[cmd.index("--high-fps") + 1], "120")
        self.assertEqual(metro_config.build_run_env(cfg, {})["EMOTIONALSENSE_METRO_HIGH_FPS"], "120")

        with tempfile.TemporaryDirectory() as td:
            metro_config.save_config(Path(td), cfg)
            self.assertEqual(metro_config.load_config(Path(td))["high_fps"], "120")

        args = metro_launcher.build_parser().parse_args(["--high-fps", "144"])
        merged = metro_launcher._apply_cli_overrides(dict(metro_config.CONFIG_DEFAULTS), args)
        self.assertEqual(merged["high_fps"], "144")

    def test_tex_options(self):
        d = metro_config.validate_config({})
        self.assertEqual((d["tex_pack"], d["tex_filter"], d["tex_model"]), ("auto", "off", "avideo4"))
        self.assertNotIn("--tex-pack", metro_config.build_run_cmd(Path("/tmp/m"), d))
        self.assertNotIn("--tex-filter", metro_config.build_run_cmd(Path("/tmp/m"), d))

        cfg = metro_config.validate_config({"tex_pack": "on", "tex_filter": "lanczos", "tex_model": "dat2"})
        self.assertEqual((cfg["tex_pack"], cfg["tex_filter"], cfg["tex_model"]), ("on", "lanczos", "dat2"))
        self.assertEqual(metro_config.validate_config({"tex_filter": "bad", "tex_model": "bad"})["tex_filter"], "off")

        cmd = metro_config.build_run_cmd(Path("/tmp/m"), cfg)
        self.assertEqual(cmd[cmd.index("--tex-pack") + 1], "on")
        self.assertEqual(cmd[cmd.index("--tex-filter") + 1], "lanczos")
        env = metro_config.build_run_env(cfg, {})
        self.assertEqual(env["EMOTIONALSENSE_METRO_TEX_PACK"], "on")
        self.assertEqual(env["EMOTIONALSENSE_METRO_TEX_FILTER"], "lanczos")

        args = metro_launcher.build_parser().parse_args(["--tex-pack", "on", "--tex-filter", "lanczos", "--tex-model", "dat2"])
        merged = metro_launcher._apply_cli_overrides(dict(metro_config.CONFIG_DEFAULTS), args)
        self.assertEqual((merged["tex_pack"], merged["tex_filter"], merged["tex_model"]), ("on", "lanczos", "dat2"))

    def test_audio_buf_option(self):
        self.assertEqual(metro_config.CONFIG_DEFAULTS["audio_buf"], "auto")
        self.assertTrue(metro_config.is_valid_audio_buf("low"))
        self.assertTrue(metro_config.is_valid_audio_buf("24"))
        self.assertFalse(metro_config.is_valid_audio_buf("2"))
        self.assertFalse(metro_config.is_valid_audio_buf("bad"))

        cfg = metro_config.validate_config({"audio_buf": "low"})
        self.assertEqual(cfg["audio_buf"], "low")
        self.assertEqual(metro_config.validate_config({"audio_buf": "bad"})["audio_buf"], "auto")

        cmd = metro_config.build_run_cmd(Path("/tmp/m"), cfg)
        self.assertEqual(cmd[cmd.index("--audio-buf") + 1], "low")
        env = metro_config.build_run_env(cfg, {})
        self.assertEqual(env["EMOTIONALSENSE_METRO_AUDIO_BUF"], "low")

        args = metro_launcher.build_parser().parse_args(["--audio-buf", "20"])
        merged = metro_launcher._apply_cli_overrides(dict(metro_config.CONFIG_DEFAULTS), args)
        self.assertEqual(merged["audio_buf"], "20")

    def test_audio_offset_option(self):
        self.assertEqual(metro_config.CONFIG_DEFAULTS["audio_offset"], 0)
        self.assertEqual(metro_config.CONFIG_DEFAULTS["video_offset"], 0)
        for ok in (0, 50, -50, 200, 300, -200, "75", " -10 "):
            self.assertIsNotNone(metro_config.valid_audio_offset(ok), ok)
        for bad in (301, -201, "x", "1.5", None, True, ""):
            self.assertIsNone(metro_config.valid_audio_offset(bad), bad)
        for ok in (0, 50, -50, 200, -200):
            self.assertIsNotNone(metro_config.valid_video_offset(ok), ok)
        for bad in (201, -201, "x", None, True):
            self.assertIsNone(metro_config.valid_video_offset(bad), bad)

        cfg = metro_config.validate_config({"audio_offset": -50, "video_offset": 35})
        self.assertEqual(cfg["audio_offset"], -50)
        self.assertEqual(cfg["video_offset"], 35)
        self.assertEqual(metro_config.validate_config({"audio_offset": 999})["audio_offset"], 0)
        self.assertEqual(metro_config.validate_config({"audio_offset": "bad"})["audio_offset"], 0)

        cmd = metro_config.build_run_cmd(Path("/tmp/m"), cfg)
        self.assertEqual(cmd[cmd.index("--audio-offset") + 1], "-50")
        self.assertEqual(cmd[cmd.index("--video-offset") + 1], "35")
        env = metro_config.build_run_env(cfg, {}, calibrate=True)
        self.assertEqual(env["EMOTIONALSENSE_METRO_AUDIO_OFFSET"], "-50")
        self.assertEqual(env["EMOTIONALSENSE_METRO_VIDEO_OFFSET"], "35")
        self.assertEqual(env["EMOTIONALSENSE_METRO_CALIBRATE"], "1")
        dflt = dict(metro_config.CONFIG_DEFAULTS)
        self.assertNotIn("--audio-offset", metro_config.build_run_cmd(Path("/tmp/m"), dflt))
        self.assertNotIn("--video-offset", metro_config.build_run_cmd(Path("/tmp/m"), dflt))
        self.assertNotIn("EMOTIONALSENSE_METRO_AUDIO_OFFSET", metro_config.build_run_env(dflt, {}))

        args = metro_launcher.build_parser().parse_args(["--audio-offset", "40", "--video-offset", "-15", "--calibrate"])
        self.assertTrue(args.calibrate)
        merged = metro_launcher._apply_cli_overrides(dict(metro_config.CONFIG_DEFAULTS), args)
        self.assertEqual(merged["audio_offset"], 40)
        self.assertEqual(merged["video_offset"], -15)

    def test_game_env_strips_steam_overlay(self):
        env = metro_env.game_env({"LD_PRELOAD": "/usr/lib/gameoverlayrenderer.so /usr/lib/other.so"})
        self.assertEqual(env["LD_PRELOAD"], "/usr/lib/other.so")

    def test_refuse_psp_files_target(self):
        with self.assertRaises(metro_pipeline.PipelineError):
            metro_pipeline.refuse_forbidden_data(Path("/tmp/project/psp-files/out"))

    def test_cli_status_and_check_iso(self):
        sfo_raw = build_sfo({"DISC_ID": "ULKS46190", "DISC_VERSION": "1.04", "TITLE": "CE CLI"})
        iso_raw = build_synthetic_iso(sfo_raw, b"FAKE")
        with tempfile.TemporaryDirectory() as td:
            iso_path = Path(td) / "disc.iso"
            iso_path.write_bytes(iso_raw)
            buf = io.StringIO()
            with redirect_stdout(buf):
                rc = metro_launcher.main(["--check-iso", str(iso_path)])
            self.assertEqual(rc, 0)
            self.assertIn("EDITION: ce_kr", buf.getvalue())

            buf2 = io.StringIO()
            with redirect_stdout(buf2):
                rc2 = metro_launcher.main(["--status", "--data", td])
            self.assertEqual(rc2, 0)
            st = json.loads(buf2.getvalue())
            self.assertEqual(st["edition"], "ce_kr")
            self.assertFalse(st["prepared"])


class TestRunGame(unittest.TestCase):
    """The in-game "Restart the game" (exit 76) reads launcher.json again; "Open the launcher" (75) ends the CLI run."""

    def test_launcher_back_env(self):
        self.assertEqual(metro_config.build_run_env({}, {})["EMOTIONALSENSE_LAUNCHER_BACK"], "1")

    def test_restart_reads_the_options_changed_in_the_game(self):
        with tempfile.TemporaryDirectory() as td:
            seen = []

            def fake(cmd, env):
                seen.append((list(cmd), env))
                if len(seen) == 1:      # the player picks speed=respect in the game, which writes launcher.json, then restarts it
                    metro_config.save_config(Path(td), {**metro_config.load_config(Path(td)), "speed": "respect"})
                    return metro_config.GAME_EXIT_RESTART
                return 0

            rc = metro_launcher.run_game(Path(td), metro_config.load_config(Path(td)), ["--frames", "5"], call=fake)
            self.assertEqual(rc, 0)
            self.assertEqual(len(seen), 2)
            self.assertNotIn("--speed", seen[0][0])
            self.assertIn("--frames", seen[0][0])
            self.assertEqual(seen[1][0][seen[1][0].index("--speed") + 1], "respect")
            self.assertNotIn("--frames", seen[1][0])    # the extra arguments were for the first run

    def test_open_launcher_and_plain_codes(self):
        with tempfile.TemporaryDirectory() as td:
            cfg = metro_config.load_config(Path(td))
            self.assertEqual(metro_launcher.run_game(Path(td), cfg, [], call=lambda c, env: metro_config.GAME_EXIT_OPEN_LAUNCHER), 0)
            self.assertEqual(metro_launcher.run_game(Path(td), cfg, [], call=lambda c, env: 3), 3)


class TestEditionsCli(unittest.TestCase):
    def test_every_edition_gets_the_shared_ms(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            for key, data in (("ce_kr", d), ("bs_kr", d / "editions" / "bs_kr")):
                cmd = metro_config.build_run_cmd(d, {"edition": key})
                self.assertEqual(cmd[cmd.index("--ms") + 1], str(d / "ms"))
                self.assertEqual(cmd[cmd.index("--data") + 1], str(data))

    def test_prepare_reads_the_edition_from_the_disc(self):
        from unittest import mock
        from test_cso_iso import build_sfo, build_synthetic_iso
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            iso = d / "bs.iso"
            iso.write_bytes(build_synthetic_iso(build_sfo({"DISC_ID": "ULKS46189", "DISC_VERSION": "1.13", "TITLE": "BS"}), b"FAKE"))
            seen = []

            class Fake:
                def __init__(self, opts):
                    seen.append(opts.edition)
                    self.exe = metro_config.game_binary(d, opts.edition)

                def run(self):
                    self.exe.parent.mkdir(parents=True, exist_ok=True)
                    self.exe.write_bytes(b"")
                    return self.exe

            with mock.patch.object(metro_pipeline, "Pipeline", Fake):
                self.assertEqual(metro_launcher.main(["--data", td, "--iso", str(iso), "--prepare"]), 0)
            self.assertEqual(seen, ["bs_kr"])
            self.assertEqual(metro_config.load_config(d)["edition"], "bs_kr")      # the only game ready is the default
            metro_config.game_binary(d, "ce_kr").parent.mkdir(parents=True)
            metro_config.game_binary(d, "ce_kr").write_bytes(b"")
            self.assertEqual(metro_config.settle_edition(d, {"edition": "bs_kr"})["edition"], "bs_kr")   # two ready: the choice stays
            metro_config.save_config(d, {"edition": "ce_kr"})
            with mock.patch.object(metro_pipeline, "Pipeline", Fake):
                self.assertEqual(metro_launcher.main(["--data", td, "--iso", str(iso), "--prepare"]), 0)
            self.assertEqual(metro_config.load_config(d)["edition"], "ce_kr")      # preparing the second game does not switch

    def test_build_texpack_refused_where_an_edition_lacks_it(self):
        lacking = {"bs_kr": frozenset({"texpack_build"})}
        with mock.patch.dict(metro_edition.UNAVAILABLE, lacking), tempfile.TemporaryDirectory() as td:
            d = Path(td)
            exe = metro_config.game_binary(d, "bs_kr")
            exe.parent.mkdir(parents=True)
            exe.write_bytes(b"")
            self.assertEqual(metro_launcher.main(["--data", td, "--edition", "bs_kr", "--build-texpack"]), 1)


if __name__ == "__main__":
    unittest.main()
