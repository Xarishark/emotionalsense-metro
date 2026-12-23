"""RecompLauncher / Quiver support: recomplauncher.json and the prepared marker."""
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
import metro_launcher  # noqa: E402
import metro_pipeline  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]


class Manifest(unittest.TestCase):
    def setUp(self):
        self.m = json.loads((ROOT / "recomplauncher.json").read_text(encoding="utf-8"))
        self.by_id = {s["id"]: s for s in self.m["settings"]}

    def test_every_setting_matches_a_metro_option(self):
        values = {
            "renderer": metro_config.RENDERER_VALUES,
            "fullscreen": metro_config.FULLSCREEN_VALUES,
            "speed": metro_config.RESPECT_VALUES,
            "fever": metro_config.RESPECT_VALUES,
            "score": metro_config.RESPECT_VALUES,
            "unlock_all": metro_config.UNLOCK_VALUES,
            "buttons": metro_config.BUTTONS_VALUES,
            "confirm": metro_config.CONFIRM_VALUES,
            "high_fps": metro_config.HIGH_FPS_VALUES,
            "vrr": metro_config.VRR_VALUES,
            "tex_pack": metro_config.TEX_PACK_VALUES,
            "tex_filter": metro_config.TEX_FILTER_VALUES,
            "audio_buf": metro_config.AUDIO_BUF_VALUES,
            "theme": metro_config.THEME_VALUES,
            "language": metro_config.LANGUAGE_VALUES,
        }
        for key, vals in metro_config.BS_PLAY.items():
            values[key] = vals
        values["judgment"] = metro_config.JUDGMENT_VALUES
        for sid, s in self.by_id.items():
            self.assertIn(sid, metro_config.CONFIG_DEFAULTS, sid)
            self.assertEqual(json.loads(s["defaults"][sid]), metro_config.CONFIG_DEFAULTS[sid], sid)
            if "slider" in s:
                continue
            got = [json.loads(c["set"][sid]) for c in s["choices"]]
            for v in got:
                if sid in ("scale", "internal_scale"):
                    continue
                if sid in ("unlock_all", "link_charts"):
                    self.assertIn(v, ("on", "off"), sid)
                else:
                    self.assertIn(v, values[sid], sid)

    # launcher.json keys the frontend does not offer, on purpose: diagnostics, the AI pack's builder options, internal state
    # app_update_check: never used under RecompLauncher (it updates the program itself and forbids the check)
    NOT_OFFERED = {"edition",           # each game's tile starts its own (games[].args)
                   "keymap",            # a key capture: the launcher's and the game's own screens
                   "app_update_check", "fps", "verbose", "perf", "trace_audio", "tex_model", "texpack_auto", "calib_prompted", "tex_pack_migrated", "internal_scale_migrated"}

    def test_every_metro_option_is_offered_or_left_out_on_purpose(self):
        self.assertEqual(set(metro_config.CONFIG_DEFAULTS) - set(self.by_id), self.NOT_OFFERED)

    def test_sliders_cover_what_the_launcher_accepts(self):
        for key, ok in (("audio_offset", metro_config.valid_audio_offset), ("video_offset", metro_config.valid_video_offset)):
            sl = self.by_id[key]["slider"]
            self.assertEqual(sl["key"], key)
            self.assertEqual([ok(sl["min"]), ok(sl["max"])], [sl["min"], sl["max"]], key)
            self.assertEqual([ok(sl["min"] - 1), ok(sl["max"] + 1)], [None, None], key)

    def test_one_tile_per_edition(self):
        """Each game has its own start and its own disc. The input's id is the edition's key: `wrong-input <id>` names it."""
        got = []
        for g in self.m["games"]:
            a = metro_launcher.build_parser().parse_args(self.m["start"]["args"] + g["args"])
            self.assertTrue(a.run)
            self.assertEqual(g["inputs"], [a.edition])
            got.append((g["id"], a.edition))
        self.assertEqual(got, [("clazziquai", "ce_kr"), ("blacksquare", "bs_kr")])       # the ids never change: a new id is a new game
        self.assertEqual([i["id"] for i in self.m["inputs"]], ["ce_kr", "bs_kr"])

    def test_the_games_share_their_saves(self):
        """One Memory Stick, and one session can play both (the title screen's switch, Link Disc): no game lists saves of its own."""
        self.assertIn("{data}/ms/PSP/SAVEDATA", self.m["saves"])
        self.assertFalse([g["id"] for g in self.m["games"] if "saves" in g])

    def test_each_game_has_its_own_logs_and_crash_reports(self):
        """The game writes them in its edition's folder. A folder list opens only its first match, so each game has its own button."""
        buttons = {a["open"]: a["label"] for a in self.m["actions"]}
        for key, suffix, name in (("ce_kr", "", "Clazziquai Edition"), ("bs_kr", "_bs", "Black Square")):
            for sub, label in (("logs", "Logs"), ("crashes", "Crash reports")):
                path = metro_edition.edition_dir(Path("{data}"), key) / sub
                self.assertEqual(self.m["folders"][sub + suffix], [{"path": path.as_posix()}])
                self.assertEqual(buttons[sub + suffix], f"{label} ({name})")

    def test_prepare_start_and_done(self):
        self.assertEqual(self.m["prepare"]["args"][:3],
                         ["--prepare", "--progress-lines", "--disc=ce_kr={input:ce_kr}"])
        self.assertEqual(self.m["start"]["args"][:2], ["--run", "--data"])
        self.assertEqual(self.m["prepare"]["done"], ["{data}/" + metro_config.PREPARED_MARKER])
        self.assertEqual(self.m["config"][0]["file"][0]["path"], "{data}/launcher.json")

    def test_the_prepare_args_parse(self):
        # the frontend puts the played game's disc in and leaves out the other game's argument; with no disc, both
        for key in (None, *metro_edition.EDITIONS):
            argv = [a.replace(f"{{input:{key}}}", "/tmp/disc.iso").replace("{data}", "/tmp/d") for a in self.m["prepare"]["args"]]
            a = metro_launcher.build_parser().parse_args([x for x in argv if "{input:" not in x])
            self.assertTrue(a.prepare)
            self.assertTrue(a.progress_lines)
            self.assertEqual(a.disc, key and [(key, Path("/tmp/disc.iso"))])

    def test_one_dump_per_supported_retail_disc(self):
        dumps = {i["id"]: i["dumps"] for i in self.m["inputs"]}
        self.assertEqual({k: [d["crc32"] for d in v] for k, v in dumps.items()}, {"ce_kr": ["473fcc60"], "bs_kr": ["2b74a1ce"]})
        for key, v in dumps.items():
            for d in v:
                self.assertRegex(d["crc32"], r"^[0-9a-f]{8}$")
                self.assertEqual(d["size"], metro_edition.EDITIONS[key].iso_size)


class Marker(unittest.TestCase):
    def test_marker_lists_prepared_editions_and_goes_when_none_is_left(self):
        with tempfile.TemporaryDirectory() as td:
            data = Path(td)
            f = data / metro_config.PREPARED_MARKER
            metro_config.mark_prepared(data, "bs_kr")
            metro_config.mark_prepared(data, "ce_kr")
            self.assertEqual(json.loads(f.read_text()), {"editions": ["bs_kr", "ce_kr"]})
            self.assertEqual(metro_config.prepared_editions(data), ["bs_kr", "ce_kr"])
            metro_config.mark_prepared(data, "bs_kr", done=False)
            self.assertEqual(json.loads(f.read_text()), {"editions": ["ce_kr"]})
            metro_config.mark_prepared(data, "ce_kr", done=False)
            self.assertFalse(f.exists())


def prepare(td, *args):
    """`--prepare --progress-lines` as a frontend runs it: (exit code, stdout lines, stderr)."""
    out, err = io.StringIO(), io.StringIO()
    with redirect_stdout(out), redirect_stderr(err), \
            mock.patch.object(metro_launcher, "_open_window", side_effect=AssertionError("opened a window")):
        rc = metro_launcher.main(["--prepare", "--progress-lines", *args, "--data", str(td)])
    return rc, out.getvalue().splitlines(), err.getvalue()


class Disc(unittest.TestCase):
    """`--disc EDITION=IMAGE`: the disc of one game, never another's."""

    def image(self, td, disc_id, version):
        from test_cso_iso import build_sfo, build_synthetic_iso
        p = Path(td) / "a=b disc.iso"
        p.write_bytes(build_synthetic_iso(build_sfo({"DISC_ID": disc_id, "DISC_VERSION": version, "TITLE": "T"}), b"FAKE"))
        return p

    def test_prepares_that_edition_from_that_image(self):
        with tempfile.TemporaryDirectory() as td:
            iso, seen = self.image(td, "ULKS46189", "1.13"), []

            class Fake:
                def __init__(self, opts, **kw):
                    seen.append((opts.edition, opts.iso))

                def run(self):
                    return Path("game")

            with mock.patch.object(metro_pipeline, "Pipeline", Fake):
                rc, _out, err = prepare(td, f"--disc=bs_kr={iso}")
            self.assertEqual((rc, seen), (0, [("bs_kr", iso)]), err)

    def test_both_discs_prepare_both_games(self):
        with tempfile.TemporaryDirectory() as td, tempfile.TemporaryDirectory() as td2:
            ce, bs, seen = self.image(td, "ULKS46190", "1.04"), self.image(td2, "ULKS46189", "1.13"), []

            class Fake:
                def __init__(self, opts, progress=None, **kw):
                    self.opts, self.progress = opts, progress

                def run(self):
                    seen.append((self.opts.edition, self.opts.iso))
                    self.progress(1.0, "built")
                    return Path("game")

            with mock.patch.object(metro_pipeline, "Pipeline", Fake):
                rc, out, err = prepare(td, f"--disc=ce_kr={ce}", f"--disc=bs_kr={bs}")
            self.assertEqual((rc, seen), (0, [("ce_kr", ce), ("bs_kr", bs)]), err)
            self.assertEqual(out, ["progress 0.500 built", "progress 1.000 built"])

    def test_one_wrong_disc_of_two_prepares_neither(self):
        with tempfile.TemporaryDirectory() as td:
            ce = self.image(td, "ULKS46190", "1.04")
            with mock.patch.object(metro_pipeline, "Pipeline", side_effect=AssertionError("prepared")):
                rc, out, _err = prepare(td, f"--disc=ce_kr={ce}", f"--disc=bs_kr={ce}")
            self.assertEqual(rc, 1)
            self.assertTrue(out[0].startswith("wrong-input bs_kr "), out)

    def test_the_other_games_disc_is_refused_and_named_as_the_wrong_input(self):
        with tempfile.TemporaryDirectory() as td:
            iso = self.image(td, "ULKS46189", "1.13")
            with mock.patch.object(metro_pipeline, "Pipeline", side_effect=AssertionError("prepared")):
                rc, out, _err = prepare(td, f"--disc=ce_kr={iso}")
            self.assertEqual(rc, 1)
            self.assertEqual(out, ["wrong-input ce_kr This is DJMAX Portable Black Square (Korea). Choose DJMAX Portable "
                                   "Clazziquai Edition (Korea), ULKS46190 version 1.04."])

    def test_a_file_that_is_no_disc_is_the_wrong_input_too(self):
        with tempfile.TemporaryDirectory() as td:
            f = Path(td) / "x.iso"
            f.write_bytes(b"no disc")
            rc, out, _err = prepare(td, f"--disc=bs_kr={f}")
            self.assertEqual(rc, 1)
            self.assertTrue(out[0].startswith("wrong-input bs_kr "), out)

    def test_an_unknown_edition_or_no_image_is_not_accepted(self):
        for bad in ("bs_jp=x.iso", "ce_kr", "ce_kr="):
            with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                metro_launcher.build_parser().parse_args(["--prepare", f"--disc={bad}"])


class Kept(unittest.TestCase):
    """The step run again without a disc image (an update, or the image deleted): from what the preparation kept, with no window."""

    def stage(self, td, edition, version=metro_pipeline.VERSION, built=True, extracted=True):
        e = metro_edition.edition_dir(Path(td), edition)
        files = [e / "module" / "eboot.elf"]
        files += [metro_config.game_binary(Path(td), edition)] if built else []
        files += [e / ".extracted.json", e / "disc/PSP_GAME/SYSDIR/EBOOT.BIN"] if extracted else []
        for f in files:
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_bytes(b"x")
        if built:
            (e / "prepared.json").write_text(json.dumps({"version": version, "edition": edition}))

    def run_step(self, td, *args):
        with mock.patch.object(metro_launcher, "rebuild") as rebuild:
            rc, out, err = prepare(td, *args)
        return rc, [c.args[1] for c in rebuild.call_args_list], out, err

    def test_every_game_of_an_older_version_is_rebuilt(self):
        with tempfile.TemporaryDirectory() as td:
            self.stage(td, "ce_kr", "0.0.1")
            self.stage(td, "bs_kr", "0.0.1")
            rc, rebuilt, out, err = self.run_step(td)
            self.assertEqual((rc, rebuilt, out[-1]), (0, ["ce_kr", "bs_kr"], "progress 1.000 done"), err)
            self.assertEqual(metro_config.prepared_editions(Path(td)), ["bs_kr", "ce_kr"])

    def test_only_what_is_out_of_date_is_rebuilt(self):
        with tempfile.TemporaryDirectory() as td:
            self.stage(td, "ce_kr")
            self.stage(td, "bs_kr", "0.0.1")
            self.assertEqual(self.run_step(td)[:2], (0, ["bs_kr"]))

    def test_nothing_to_do_says_done(self):
        with tempfile.TemporaryDirectory() as td:
            self.stage(td, "bs_kr")
            self.assertEqual(self.run_step(td)[:3], (0, [], ["progress 1.000 done"]))
            self.assertEqual(metro_config.prepared_editions(Path(td)), ["bs_kr"])       # the other game is not claimed

    def test_a_build_cut_short_is_finished_from_the_extracted_disc(self):
        with tempfile.TemporaryDirectory() as td:
            self.stage(td, "bs_kr", built=False)
            self.assertEqual(self.run_step(td)[:2], (0, ["bs_kr"]))

    def test_a_failed_rebuild_is_a_failed_step(self):
        with tempfile.TemporaryDirectory() as td:
            self.stage(td, "ce_kr", "0.0.1")
            with mock.patch.object(metro_launcher, "rebuild", side_effect=metro_pipeline.PipelineError("no room")):
                rc, _out, err = prepare(td)
            self.assertEqual((rc, err.splitlines()[-1]), (1, "error: no room"))

    def test_the_texture_pack_is_built_for_each_game(self):
        with tempfile.TemporaryDirectory() as td:
            self.stage(td, "ce_kr")
            self.stage(td, "bs_kr")
            seen = []
            with mock.patch.object(metro_launcher, "_texpack", side_effect=lambda d, a, p: seen.append(a.edition)):
                self.assertEqual(self.run_step(td, "--build-texpack")[0], 0)
            self.assertEqual(seen, ["ce_kr", "bs_kr"])

    def test_nothing_kept_still_opens_the_window(self):
        with tempfile.TemporaryDirectory() as td, redirect_stdout(io.StringIO()), \
                mock.patch.object(metro_launcher, "_open_window", return_value=True) as window:
            self.assertEqual(metro_launcher.main(["--prepare", "--progress-lines", "--data", td]), 2)
            self.assertTrue(window.called)


class Progress(unittest.TestCase):
    def test_progress_lines_protocol(self):
        out = io.StringIO()
        p = metro_launcher.ProgressLines(out, lo=0.0, hi=0.5)
        p.progress(0.0, "check")
        p.progress(0.0, "check")          # no repeat
        p.progress(1.0, "done")
        self.assertEqual(out.getvalue().splitlines(), ["progress 0.000 check", "progress 0.500 done"])

    def test_marker_is_the_done_file_of_recomplauncher(self):
        m = json.loads((ROOT / "recomplauncher.json").read_text(encoding="utf-8"))
        self.assertEqual(m["prepare"]["done"], ["{data}/" + metro_config.PREPARED_MARKER])


if __name__ == "__main__":
    unittest.main()
