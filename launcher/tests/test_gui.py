"""The launcher window (no display): themes, i18n, options load/save, screen flow, screenshots."""

from __future__ import annotations

import json
import queue
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

LAUNCHER_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(LAUNCHER_DIR))

import metro_appupdate  # noqa: E402
import metro_config  # noqa: E402
import metro_edition  # noqa: E402
import metro_gui  # noqa: E402
import metro_i18n  # noqa: E402
import metro_launcher  # noqa: E402
import metro_theme as th  # noqa: E402


class Host:
    """What the window offers the screens (a test records the calls)."""
    def __init__(self, iso=None):
        self.calls, self.iso = [], iso

    def use_browser(self):
        return False

    def ask_iso(self):
        return self.iso

    def start_prepare(self, iso):
        self.calls.append(("prepare", iso))

    def start_texpack(self):
        self.calls.append(("texpack",))

    def launch(self):
        self.calls.append(("launch",))

    def quit(self):
        self.calls.append(("quit",))


def ui_in(td, **cfg):
    d = Path(td)
    if cfg:
        metro_config.save_config(d, cfg)
    return metro_gui.Ui(d, system_theme="light")


class TestThemeDetection(unittest.TestCase):
    def test_windows_registry(self):
        det = lambda v: th.detect_system_theme("win32", {}, reg=lambda: v)  # noqa: E731
        self.assertEqual(det(0), "dark")
        self.assertEqual(det(1), "light")
        self.assertEqual(det(None), "light")              # no key: light

    def test_linux_portal_then_gsettings_then_gtk_theme(self):
        def run(portal="", gs=""):
            return lambda cmd: portal if cmd[0] == "gdbus" else gs
        det = lambda env=None, **kw: th.detect_system_theme("linux", env or {}, run=run(**kw))  # noqa: E731
        self.assertEqual(det(portal="(<<uint32 1>>,)"), "dark")                     # with the portal
        self.assertEqual(det(portal="(<<uint32 2>>,)"), "light")
        self.assertEqual(det(portal="(<<uint32 1>>,)", gs="'default'"), "dark")      # the portal wins
        self.assertEqual(det(portal="(<<uint32 0>>,)", gs="'prefer-dark'"), "dark")  # no preference: gsettings
        self.assertEqual(det(gs="'prefer-dark'"), "dark")                            # without the portal
        self.assertEqual(det(gs="'default'"), "light")
        self.assertEqual(det({"GTK_THEME": "Adwaita:dark"}), "dark")                 # without either
        self.assertEqual(det({"GTK_THEME": "Adwaita"}), "light")
        self.assertEqual(det(), "light")                                             # nothing answers: light

    def test_resolve_and_button(self):
        self.assertEqual(th.resolve_theme("dark").name, "dark")
        self.assertEqual(th.resolve_theme("light").name, "light")
        self.assertEqual(th.next_theme("system", "light"), "dark")
        self.assertEqual(th.next_theme("dark", "dark"), "light")


def ready(d: Path, *keys):
    """Mark editions as built: an (empty) game binary where the launcher looks for it."""
    for k in keys:
        exe = metro_config.game_binary(d, k)
        exe.parent.mkdir(parents=True, exist_ok=True)
        exe.write_bytes(b"")


class TestEditions(unittest.TestCase):
    def test_one_edition_is_the_default(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            ready(d, "bs_kr")                                   # only the Black Square, launcher.json says CE (the default value)
            self.assertEqual(metro_gui.Ui(d, system_theme="light").cfg["edition"], "bs_kr")
            self.assertEqual(metro_config.load_config(d)["edition"], "bs_kr")      # and it was saved
            self.assertEqual([r for r, _ in metro_gui.Ui(d, system_theme="light").play_items()][0], "play")
            self.assertNotIn("game", [r for r, _ in metro_gui.Ui(d, system_theme="light").play_items()])

    def test_two_editions_choose_and_keep(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            ready(d, "ce_kr", "bs_kr")
            ui = ui_in(td, edition="bs_kr")
            self.assertEqual(ui.cfg["edition"], "bs_kr")                           # a ready choice is kept
            rows = [r for r, _ in ui.play_items()]
            self.assertNotIn("game", rows)                                      # Play is the game picker too
            host = Host()
            ui.sel["play"] = rows.index("play")
            ui.key("right", host)
            self.assertEqual(ui.cfg["edition"], "ce_kr")
            self.assertEqual(metro_config.load_config(d)["edition"], "ce_kr")
            ui.key("left", host)
            self.assertEqual(ui.cfg["edition"], "bs_kr")
            self.assertEqual(host.calls, [])                                    # left/right only pick
            general = [n for n, _ in metro_gui.OPTION_TABS].index("general")
            ui.tab = general
            self.assertEqual(ui.options_rows()[0][0], "edition")                   # the General tab has the key with two games
            ui.change("edition", 1, host)
            self.assertEqual(ui.cfg["edition"], "ce_kr")
            self.assertEqual(host.calls, [])

    def test_single_edition_has_no_choice_row(self):
        with tempfile.TemporaryDirectory() as td:
            ready(Path(td), "ce_kr")
            ui = ui_in(td)
            ui.tab = [n for n, _ in metro_gui.OPTION_TABS].index("general")
            self.assertNotIn("edition", [r[0] for r in ui.options_rows()])
            self.assertNotIn("game", [r for r, _ in ui.play_items()])

    def test_setup_accepts_any_edition_and_adds_without_replacing(self):
        from test_cso_iso import build_sfo, build_synthetic_iso
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            ready(d, "ce_kr")
            iso = d / "bs.iso"
            iso.write_bytes(build_synthetic_iso(build_sfo({"DISC_ID": "ULKS46189", "DISC_VERSION": "1.13", "TITLE": "BS"}), b"FAKE"))
            ui = ui_in(td)
            ui.set_iso(iso)
            self.assertEqual((ui.iso_status[0], ui.iso_edition), ("ok", "bs_kr"))
            host = Host()
            ui.screen, ui.sel["play"] = "play", [r for r, _ in ui.play_items()].index("other_disc")
            ui.key("ok", host)                                                      # "Add another disc": setup, back works
            self.assertEqual((ui.screen, ui.setup_back), ("setup", True))
            self.assertTrue(metro_config.game_binary(d, "ce_kr").is_file())         # the CE is still there
            ready(d, "bs_kr")                                                       # what the pipeline would have built
            ui.cfg = metro_config.load_ready(d)
            self.assertEqual(ui.cfg["edition"], "ce_kr")                            # two ready: the saved choice stays
            self.assertEqual(metro_config.ready_editions(d), ["ce_kr", "bs_kr"])

    def test_black_square_has_every_option(self):
        self.assertEqual(metro_edition.unavailable("bs_kr"), frozenset())              # round 34: nothing is compiled out of the BS now

    def test_black_square_play_options_are_listed_only_for_the_black_square(self):
        names = ("key_match", "green_notes")
        for ed, shown in (("bs_kr", True), ("ce_kr", False)):
            with tempfile.TemporaryDirectory() as td:
                ui = ui_in(td, edition=ed)
                ui.tab = [n for n, _ in metro_gui.OPTION_TABS].index("rules")
                self.assertEqual(all(k in [r[0] for r in ui.options_rows()] for k in names), shown, ed)

    def test_fever_is_listed_for_both_editions(self):
        for ed, shown in (("ce_kr", True), ("bs_kr", True)):
            with tempfile.TemporaryDirectory() as td:
                ui = ui_in(td, edition=ed)
                ui.tab = [n for n, _ in metro_gui.OPTION_TABS].index("rules")
                self.assertEqual("fever" in [r[0] for r in ui.options_rows()], shown, ed)

    def test_options_an_edition_lacks_are_disabled_with_a_hint(self):
        lacking = {"bs_kr": frozenset({"tex_pack", "tex_model", "texpack_auto", "texpack_build", "texpack_queue", "buttons"})}
        with mock.patch.dict(metro_edition.UNAVAILABLE, lacking), tempfile.TemporaryDirectory() as td:
            ready(Path(td), "bs_kr")
            ui = ui_in(td)
            host = Host()
            ui.tab = [n for n, _ in metro_gui.OPTION_TABS].index("textures")
            before = dict(ui.cfg)
            for key in ("tex_pack", "texpack_auto", "texpack_build"):
                ui.change(key, 1, host)
            self.assertEqual(ui.cfg, before)
            self.assertEqual((ui.screen, host.calls), ("play", []))                 # no texture screen, nothing started
            self.assertTrue(ui.unavailable("tex_pack") and ui.unavailable("buttons") and not ui.unavailable("speed") and not ui.unavailable("renderer"))
            ui.compose()                                                           # draws with the hint
            for code in metro_i18n.LANGS:
                self.assertIn("{name}", metro_i18n.load(code)["hint.unavailable"])

    def test_texture_pack_refused_and_auto_off_where_an_edition_lacks_it(self):
        import metro_texpack
        lacking = {"bs_kr": frozenset({"tex_pack", "texpack_auto", "texpack_build"})}
        with mock.patch.dict(metro_edition.UNAVAILABLE, lacking), tempfile.TemporaryDirectory() as td:
            with self.assertRaises(metro_texpack.TexPackError) as cm:
                metro_texpack.Job(Path(td), Path(td) / "x", edition="bs_kr")
            self.assertIn("Black Square", str(cm.exception))
            cfg = {"edition": "bs_kr", "texpack_auto": "on", "tex_pack": "on", "tex_model": "avideo4"}
            self.assertFalse(metro_texpack.auto_wanted(Path(td), cfg))
            cmd = metro_config.build_run_cmd(Path(td), dict(cfg))
            self.assertNotIn("--tex-pack", cmd)


class TestWindowsPaths(unittest.TestCase):
    def test_windows_data_dir_and_short_path(self):
        from unittest import mock
        with mock.patch.object(sys, "platform", "win32"), mock.patch.dict("os.environ", {"LOCALAPPDATA": r"C:\Users\p\AppData\Local"}, clear=True):
            self.assertEqual(metro_config.default_data_dir().name, metro_config.DATA_NAME)
            s = metro_gui.short_path(Path("C:/Users/p/AppData/Local/a/b/c/d/emotionalsense-metro"), 120)
            self.assertIn("...", s)
            self.assertTrue(s.endswith("d/emotionalsense-metro") or s.endswith("d\\emotionalsense-metro"))


class TestI18n(unittest.TestCase):
    def test_same_keys_everywhere(self):
        en = set(metro_i18n.load("en"))
        for code in metro_i18n.LANGS:
            self.assertEqual(set(metro_i18n.load(code)), en, code)

    def test_every_option_has_label_and_hint(self):
        en = metro_i18n.load("en")
        for _, keys in metro_gui.OPTION_TABS:
            for k in keys:
                self.assertIn("opt." + k, en)
                self.assertIn("hint." + k, en)

    def test_glyphs_exist_in_the_fonts(self):
        try:
            from fontTools.ttLib import TTFont
        except ImportError:
            self.skipTest("fontTools not installed")
        cmaps = {n: TTFont(th.fonts_dir() / f).getBestCmap() for n, f in th.FONT_FILES.items()}
        for code in metro_i18n.LANGS:
            cjk = cmaps.get(code)
            for key, s in metro_i18n.load(code).items():
                for ch in s:
                    if ord(ch) < 0x20:
                        continue
                    cm = cmaps["en"] if ord(ch) < 0x2000 or cjk is None or ch in th.LATIN_ONLY else cjk
                    self.assertIn(ord(ch), cm, f"{code} {key}: U+{ord(ch):04X} {ch!r}")


class TestOptions(unittest.TestCase):
    def test_every_config_key_has_a_row(self):
        rows = {k for _, keys in metro_gui.OPTION_TABS for k in keys}
        for key in metro_config.CONFIG_DEFAULTS:
            if key not in ("edition", "calib_prompted", "tex_pack_migrated", "internal_scale_migrated", "fps"):
                self.assertIn(key, rows, key)

    def test_a_model_without_a_pack_is_offered_on_leaving_the_options(self):
        with tempfile.TemporaryDirectory() as td:
            ui = ui_in(td)
            offered = []
            with mock.patch.object(ui, "ready_editions", return_value=["ce_kr"]), mock.patch.object(ui, "offer_textures", offered.append):
                ui.model_was = ui.cfg["tex_model"]
                ui.offer_chosen_model()                                    # nothing changed
                ui.model_was, ui.cfg["tex_model"] = "avideo4", "dat2"
                ui.offer_chosen_model()
                ui.offer_chosen_model()                                    # once per visit
            self.assertEqual(offered, ["ce_kr"])

    def test_a_model_picked_in_game_is_offered_when_the_game_ends(self):
        with tempfile.TemporaryDirectory() as td:
            ui = ui_in(td, tex_model="dat2")                              # what the game's options wrote
            ui.model_was, ui.auto = "avideo4", None
            ui.running = mock.Mock(returncode=0, poll=mock.Mock(return_value=0))
            app = metro_gui.App.__new__(metro_gui.App)
            app.ui, app.q, app.edatas, app._anim = ui, queue.Queue(), [], True
            app.root, app.pad, app.bring_back = mock.Mock(), mock.Mock(), mock.Mock()
            offered = []
            with mock.patch.object(ui, "ready_editions", return_value=["ce_kr"]), mock.patch.object(ui, "offer_textures", offered.append):
                app.tick()
            self.assertEqual(offered, ["ce_kr"])

    def test_each_option_cycles_and_is_written_to_launcher_json(self):
        with tempfile.TemporaryDirectory() as td:
            ui = ui_in(td)
            for key, values in metro_gui.CHOICES.items():
                before = ui.cfg[key]
                ui.cycle(key, 1)
                after = ui.cfg[key]
                self.assertNotEqual(before, after, key)
                self.assertIn(after, values, key)
                self.assertEqual(metro_config.load_config(Path(td))[key], after, key)
                self.assertEqual(json.loads((Path(td) / "launcher.json").read_text())[key], after)
            self.assertEqual(ui.cfg["language"], "en")             # cycled off "auto" to the first language
            for _ in range(len(metro_gui.CHOICES["theme"])):
                ui.cycle("theme", 1)
            ui.change("audio_offset", 1, Host())
            self.assertEqual(metro_config.load_config(Path(td))["audio_offset"], metro_gui.AUDIO_OFFSET_STEP)
            for _ in range(100):                                    # stays in -200..200 and wraps
                ui.change("audio_offset", 1, Host())
            self.assertTrue(-200 <= metro_config.load_config(Path(td))["audio_offset"] <= 200)

    def test_loaded_values_show_in_the_rows_and_survive_a_restart(self):
        with tempfile.TemporaryDirectory() as td:
            saved = dict(renderer="vulkan", scale=3, internal_scale=4, fullscreen="1", verbose=True, perf=True,
                         trace_audio=True, speed="respect", fever="respect", score="respect", unlock_all="off",
                         buttons="xbox", confirm="cross", high_fps="120", tex_pack="/some/pack", tex_filter="lanczos",
                         tex_model="dat2", audio_buf="40", audio_offset=-35, theme="dark", language="pt-BR")
            ui = ui_in(td, **saved)
            for k, v in saved.items():
                self.assertEqual(ui.cfg[k], v, k)
            self.assertEqual(ui.theme.name, "dark")
            vals = {}
            for i in range(len(metro_gui.OPTION_TABS)):
                ui.tab = i
                vals.update({k: v for k, _, v in ui.options_rows()})
            self.assertEqual(vals["audio_offset"], "-35 ms")
            self.assertEqual(vals["internal_scale"], "4x")
            self.assertEqual(vals["high_fps"], "120 Hz")
            self.assertEqual(vals["tex_pack"], "Pasta: pack")
            self.assertEqual(vals["unlock_all"], "Desligado")
            metro_i18n.set_language("en")

    def test_launcher_json_without_the_new_keys_gets_defaults(self):
        with tempfile.TemporaryDirectory() as td:
            (Path(td) / "launcher.json").write_text('{"renderer": "software"}')
            cfg = metro_config.load_config(Path(td))
            self.assertEqual((cfg["theme"], cfg["language"], cfg["renderer"]), ("system", "auto", "software"))
            self.assertEqual(metro_config.validate_config({"theme": "neon", "language": "xx"})["theme"], "system")

    def test_game_ignores_launcher_keys_in_the_command(self):
        cfg = metro_config.validate_config({"theme": "dark", "language": "ja"})
        self.assertNotIn("dark", metro_config.build_run_cmd(Path("/d"), cfg))


class TestFlow(unittest.TestCase):
    def test_setup_to_play_and_back(self):
        with tempfile.TemporaryDirectory() as td:
            ui = ui_in(td)
            self.assertEqual(ui.screen, "setup")
            host = Host(iso=None)
            ui.key("ok", host)                              # browse, nothing chosen
            self.assertEqual(ui.iso_status[0], "")
            ui.key("down", host)
            ui.key("ok", host)                              # no recognised disc: nothing starts
            self.assertEqual(host.calls, [])
            ui.iso, ui.iso_status = Path("x.iso"), ("ok", "x")
            ui.key("ok", host)
            self.assertEqual(host.calls, [("prepare", Path("x.iso"))])

    def test_bad_image_is_reported_not_raised(self):
        with tempfile.TemporaryDirectory() as td:
            ui = ui_in(td)
            bad = Path(td) / "bad.iso"
            bad.write_bytes(b"not a disc")
            ui.set_iso(bad)
            self.assertEqual(ui.iso_status[0], "err")

    def test_play_menu_options_tabs_theme_and_quit(self):
        with tempfile.TemporaryDirectory() as td:
            exe = metro_config.game_binary(Path(td))
            exe.parent.mkdir(parents=True)
            exe.write_text("")
            ui = ui_in(td)
            host = Host()
            self.assertEqual(ui.screen, "play")
            ui.key("ok", host)
            self.assertEqual(host.calls, [("launch",)])
            ui.key("down", host)
            ui.key("ok", host)                              # Options
            self.assertEqual(ui.screen, "options")
            for _ in OPTION_TABS_N:
                ui.key("tab_next", host)
            self.assertEqual(ui.tab, 0)
            ui.key("tab_prev", host)
            self.assertEqual(ui.tab, len(metro_gui.OPTION_TABS) - 1)
            ui.key("back", host)
            self.assertEqual(ui.screen, "play")
            shown = ui.theme.name
            ui.key("theme", host)                           # the button
            self.assertNotEqual(ui.theme.name, shown)
            self.assertEqual(metro_config.load_config(Path(td))["theme"], ui.theme.name)
            self.assertEqual(ui_in(td).theme.name, ui.theme.name)    # kept for the next start
            ui.sel["play"] = len(ui.play_items()) - 1
            ui.key("ok", host)
            self.assertEqual(host.calls[-1], ("quit",))

    def test_texture_actions_need_the_game(self):
        with tempfile.TemporaryDirectory() as td:
            ui = ui_in(td)
            ui.change("texpack_build", 1, Host())
            self.assertEqual(ui.screen, "setup")            # not ready: a message, no screen change
            self.assertTrue(ui.message)


OPTION_TABS_N = range(len(metro_gui.OPTION_TABS))


class TestScreens(unittest.TestCase):
    def test_every_screen_in_every_theme_and_language(self):
        with tempfile.TemporaryDirectory() as td, tempfile.TemporaryDirectory() as out:
            files = metro_gui.shots(Path(out), Path(td), langs=metro_i18n.LANGS)
            self.assertEqual(len(files), len(metro_i18n.LANGS) * 2 * (7 + len(metro_gui.OPTION_TABS)))
            from PIL import Image
            for f in files[:: 7]:
                with Image.open(f) as im:
                    self.assertEqual(im.size, (th.W, th.H))
            metro_i18n.set_language("en")

    def test_the_two_themes_differ(self):
        with tempfile.TemporaryDirectory() as td:
            ui = ui_in(td)
            a = ui.compose().convert("RGB").getpixel((480, 270))
            ui.set_theme_choice("dark")
            b = ui.compose().convert("RGB").getpixel((480, 270))
            self.assertGreater(sum(a), sum(b) + 200)         # light stage vs dark stage

    def test_cli_theme_is_kept(self):
        with tempfile.TemporaryDirectory() as td:
            args = metro_launcher.build_parser().parse_args(["--theme", "dark", "--language", "ko"])
            cfg = metro_launcher._apply_cli_overrides(metro_config.load_config(Path(td)), args)
            self.assertEqual((cfg["theme"], cfg["language"]), ("dark", "ko"))

    def test_calib_prompt_flow_and_persistence(self):
        class CalHost(Host):
            def launch(self, calibrate=False):
                self.calls.append(("launch", calibrate))

        with tempfile.TemporaryDirectory() as td:
            self.assertFalse(metro_config.CONFIG_DEFAULTS["calib_prompted"])
            self.assertTrue(metro_config.validate_config({"calib_prompted": True})["calib_prompted"])
            ui = ui_in(td)
            host = CalHost()
            ui.goto("calib_prompt")
            img = ui.compose()
            self.assertEqual(img.size, (th.W, th.H))
            ui.key("ok", host)
            self.assertEqual(ui.screen, "play")
            self.assertTrue(metro_config.load_config(Path(td))["calib_prompted"])
            self.assertEqual(host.calls[-1], ("launch", True))


class AppUpdateFlow(unittest.TestCase):
    """The window after the game asks to update (exit code 77), without a display."""

    def app(self, data):
        app = metro_gui.App.__new__(metro_gui.App)
        app.ui = metro_gui.Ui(Path(data))
        app.q, app.root, app.pad, app._anim = queue.Queue(), mock.Mock(), mock.Mock(), True
        app.edatas, app.crashes_before, app.game_started = [], {}, 0.0
        app.bring_back = app.redraw = lambda: None
        return app

    def settle(self, app):
        for _ in range(200):
            if not app.q.empty():
                break
            time.sleep(0.01)
        app.tick()

    def test_exit_77_updates_then_starts_the_new_program(self):
        with tempfile.TemporaryDirectory() as d, mock.patch.object(metro_appupdate, "apply", return_value=["new"]), \
                mock.patch.object(metro_appupdate, "restart") as restart:
            app = self.app(d)
            app.ui.running = mock.Mock(returncode=metro_config.GAME_EXIT_UPDATE, poll=lambda: metro_config.GAME_EXIT_UPDATE, auto=None)
            app.tick()
            self.assertEqual((app.ui.screen, app.ui.loading_note, app.ui.message), ("loading", "appupdate.running", ""))
            self.settle(app)
            restart.assert_called_once_with(["new"])
            app.root.destroy.assert_called_once()

    def test_a_failed_update_goes_back_and_says_so(self):
        with tempfile.TemporaryDirectory() as d, mock.patch.object(metro_appupdate, "apply", side_effect=OSError("disk full")):
            app = self.app(d)
            app.start_app_update()
            self.settle(app)
            self.assertEqual(app.ui.screen, "play")
            self.assertIn("disk full", app.ui.message)


class UpdateError(unittest.TestCase):
    def test_the_reason_is_shown_and_asks_for_a_redraw(self):
        ui = mock.Mock(dirty=False)
        with mock.patch.object(metro_gui, "Ui", return_value=ui), mock.patch.object(metro_gui, "App"):
            metro_gui.run_gui(Path("."), 1, None, "no newer release")
        self.assertTrue(ui.dirty)
        self.assertIn("no newer release", ui.message)


class Dpi(unittest.TestCase):
    def test_real_pixels_only_when_the_stretched_window_does_not_fit(self):
        for screen, asked in (((853, 533), True), ((1280, 720), False), ((1920, 1080), False)):
            user32 = mock.Mock()
            user32.GetSystemMetrics.side_effect = screen.__getitem__
            metro_gui.unscale_if_too_big(user32)
            self.assertEqual(user32.SetProcessDPIAware.called, asked, screen)


if __name__ == "__main__":
    unittest.main()
