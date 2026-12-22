import hashlib
import json
import os
import sys
import tarfile
import tempfile
import threading
import unittest
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from functools import partial
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import metro_appupdate as au
import metro_config
import metro_launcher
import metro_pipeline


def rel(tag, **kw):
    return {"tag_name": tag, "assets": [], **kw}


class Versions(unittest.TestCase):
    def test_order(self):
        order = ["0.1.0-rc3", "0.1.0-rc4", "0.1.0", "0.1.1-rc1"]
        for a, b in zip(order, order[1:]):
            self.assertTrue(au.is_newer(b, a), (a, b))
            self.assertFalse(au.is_newer(a, b), (a, b))
        self.assertIsNone(au.parse_version("deps-ffmpeg-n8.1.3"))

    def test_candidates_see_candidates_finals_only_finals(self):
        rels = [rel("deps-ffmpeg-n8.1", prerelease=True), rel("v0.1.1-rc1", prerelease=True), rel("v0.1.0"),
                rel("v0.2.0", draft=True)]
        self.assertEqual(au.newest(rels, "0.1.0-rc3")["tag_name"], "v0.1.1-rc1")
        self.assertIsNone(au.newest(rels, "0.1.0"))
        self.assertEqual(au.newest(rels, "0.0.9")["tag_name"], "v0.1.0")

    def test_never_under_a_launcher(self):
        cfg = {"app_update_check": "on"}
        url = {au.API_ENV: "x"}
        self.assertTrue(au.allowed(cfg, url))
        self.assertFalse(au.allowed({"app_update_check": "off"}, url))
        for var in ("RECOMPLAUNCHER", "RECOMPLAUNCHER_DATA"):
            self.assertFalse(au.allowed(cfg, {**url, var: "1"}))


class Launcher(unittest.TestCase):
    def test_exit_77_from_the_game_updates_and_starts_the_new_program(self):
        codes = iter([metro_config.GAME_EXIT_RESTART, metro_config.GAME_EXIT_UPDATE])
        shown = []

        def call(cmd, env=None):
            shown.append("EMOTIONALSENSE_UPDATE_SHOWN" in env)
            return next(codes)
        with tempfile.TemporaryDirectory() as d, mock.patch.object(au, "start"), \
                mock.patch.object(au, "apply", return_value=["new"]), mock.patch.object(au, "restart") as restart, \
                mock.patch.object(sys, "argv", ["old", "--play"]), mock.patch("builtins.print"):
            rc = metro_launcher.run_game(Path(d), dict(metro_config.CONFIG_DEFAULTS), [], call=call)
        self.assertEqual((rc, shown), (0, [False, True]))      # "Restart the game" is not a new opening
        restart.assert_called_once_with(["new", "--play"])

    def test_a_failed_update_opens_the_launcher_with_the_reason(self):
        seen = []
        with tempfile.TemporaryDirectory() as d, mock.patch.object(au, "apply", side_effect=au.UpdateError("no newer release")), \
                mock.patch("builtins.print"):
            self.assertEqual(metro_launcher.update_and_restart(Path(d), seen.append), 1)
        self.assertEqual(seen, ["no newer release"])

    def test_a_rebuild_without_the_image_keeps_what_is_known_about_it(self):
        with tempfile.TemporaryDirectory() as d:
            opts = metro_pipeline.PipelineOptions(iso=Path("."), data_dir=Path(d), edition="ce_kr")
            p = metro_pipeline.Pipeline(opts)
            p.prepared_file.parent.mkdir(parents=True, exist_ok=True)
            p.prepared_file.write_text(json.dumps({"version": "0.0.9", "iso_name": "a.iso", "iso_size": 5}))
            p._write_prepared()
            meta = json.loads(p.prepared_file.read_text())
        self.assertEqual((meta["version"], meta["iso_name"], meta["iso_size"]), (metro_pipeline.VERSION, "a.iso", 5))


class Check(unittest.TestCase):
    """Against a local server: GitHub is never touched."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name)
        self.data, self.web = root / "data", root / "web"
        self.web.mkdir()
        quiet = type("Quiet", (SimpleHTTPRequestHandler,), {"log_message": lambda *a: None})
        self.srv = ThreadingHTTPServer(("127.0.0.1", 0), partial(quiet, directory=str(self.web)))
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.base = f"http://127.0.0.1:{self.srv.server_address[1]}"
        self.env = mock.patch.dict(os.environ, {au.API_ENV: self.base + "/releases.json"})
        self.env.start()
        for var in ("RECOMPLAUNCHER", "RECOMPLAUNCHER_DATA", "APPIMAGE"):
            os.environ.pop(var, None)

    def tearDown(self):
        self.env.stop()
        self.srv.shutdown()
        self.srv.server_close()
        self.tmp.cleanup()

    def serve(self, releases):
        (self.web / "releases.json").write_text(json.dumps(releases))

    def test_notice_once_a_day_and_gone_after_updating(self):
        self.serve([rel("v0.1.1")])
        au.start(self.data, {}, "0.1.0", now=1e9).join(10)
        self.assertEqual((self.data / au.NOTICE).read_text().strip(), "0.1.1")
        self.assertIsNone(au.start(self.data, {}, "0.1.0", now=1e9 + 3600))     # not asked again within the day
        self.assertIsNone(au.start(self.data, {}, "0.1.1", now=1e9 + 3600))     # updated: the notice goes away
        self.assertFalse((self.data / au.NOTICE).exists())

    def test_off_removes_the_notice(self):
        self.serve([rel("v0.1.1")])
        au.start(self.data, {}, "0.1.0", now=1e9).join(10)
        self.assertIsNone(au.start(self.data, {"app_update_check": "off"}, "0.1.0", now=1e9))
        self.assertFalse((self.data / au.NOTICE).exists())

    def test_check_now_answers_the_game(self):
        ask = self.data / au.REQUEST
        ans = self.data / au.ANSWER
        self.data.mkdir()
        for releases, cfg, answer in (([rel("v0.1.1")], {}, "0.1.1"), ([rel("v0.1.0")], {}, "none"),
                                      ([rel("v0.1.1")], {"app_update_check": "off"}, "0.1.1")):
            (self.data / au.NOTICE).unlink(missing_ok=True)
            self.serve(releases)
            ask.write_text("")
            self.assertTrue(au.answer_request(self.data, cfg, "0.1.0"))
            self.assertEqual((ans.read_text().strip(), ask.exists()), (answer, False))
            self.assertEqual((self.data / au.NOTICE).exists(), answer != "none" and not cfg)
        (self.web / "releases.json").unlink()
        ask.write_text("")
        au.answer_request(self.data, {}, "0.1.0")
        self.assertEqual(ans.read_text().strip(), "error")
        self.assertFalse(au.answer_request(self.data, {}, "0.1.0"))      # nothing asked

    def test_no_server_is_silent(self):
        au.start(self.data, {}, "0.1.0", now=1e9).join(10)     # releases.json is not there: 404
        self.assertFalse((self.data / au.NOTICE).exists())

    def package(self, name, files):
        src = Path(self.tmp.name) / "src" / au.PRODUCT
        for rel_path, text in files.items():
            (src / rel_path).parent.mkdir(parents=True, exist_ok=True)
            (src / rel_path).write_text(text)
        with tarfile.open(self.web / name, "w:gz") as tf:
            tf.add(src, arcname=au.PRODUCT)
        return hashlib.sha256((self.web / name).read_bytes()).hexdigest()

    def test_find_package_checks_the_sums_file(self):
        name = f"{au.PRODUCT}-0.1.1-linux-x86_64.tar.gz"
        sha = self.package(name, {"a": "new"})
        (self.web / "SHA256SUMS").write_text(f"{sha}  {name}\n")
        assets = [{"name": n, "browser_download_url": f"{self.base}/{n}"} for n in (name, "SHA256SUMS")]
        self.serve([rel("v0.1.1", assets=assets)])
        info = au.find_package("0.1.0", "linux-x86_64.tar.gz")
        self.assertEqual((info["version"], info["sha256"]), ("0.1.1", sha))
        with self.assertRaises(au.UpdateError):
            au.find_package("0.1.1", "linux-x86_64.tar.gz")

    def test_the_updater_is_pointed_at_the_chosen_release(self):
        with mock.patch("subprocess.Popen") as popen:
            popen.return_value.stdout.read1.side_effect = [b"50% done", b""]
            popen.return_value.returncode = 0
            seen = []
            au.run_appimage_tool(Path("tool"), Path(self.tmp.name) / "M.AppImage", seen.append, lambda: False, "https://x/m.zsync")
        self.assertEqual(popen.call_args[0][0][1:3], ["-u", "zsync|https://x/m.zsync"])
        self.assertEqual(seen, [0.5])

    def test_swap_keeps_what_is_not_in_the_package_and_rolls_back(self):
        app = Path(self.tmp.name) / au.PRODUCT
        (app / "kit").mkdir(parents=True)
        (app / "kit" / "f").write_text("old")
        (app / "ms").mkdir()
        (app / "ms" / "SD.BIN").write_text("save")
        self.package("p.tar.gz", {"kit/f": "new", "prog": "new"})
        with mock.patch.object(au, "_move", side_effect=OSError("disk full")):
            with self.assertRaises(au.UpdateError):
                au.install_tree(self.web / "p.tar.gz", app)
        self.assertEqual((app / "kit" / "f").read_text(), "old")
        au.install_tree(self.web / "p.tar.gz", app)
        self.assertEqual(((app / "kit" / "f").read_text(), (app / "ms" / "SD.BIN").read_text()), ("new", "save"))
        self.assertEqual(au.cleanup_old(app), 1)
        self.assertFalse((app / "kit" / "f.old").exists())

    def test_appimage_is_replaced_in_place_only_when_the_download_checks_out(self):
        app = Path(self.tmp.name) / "Metro.AppImage"
        app.write_bytes(b"old")
        info = {"name": f"{au.PRODUCT}-0.1.1-linux-x86_64.AppImage", "sha256": hashlib.sha256(b"new").hexdigest(),
                "zsync": "https://x/m.zsync"}

        def tool(content):
            def run(_tool, appimage, _p, _c, zsync):
                self.assertEqual(zsync, "https://x/m.zsync")
                appimage.with_name(info["name"]).write_bytes(content)
            return run

        def fetch(url, sha, dest, *_):
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(b"tool")

        with mock.patch("metro_texdl.download", fetch):
            with self.assertRaises(au.UpdateError):
                au.update_appimage(info, self.data, app, lambda f: None, lambda: False, run_tool=tool(b"bad"))
            self.assertEqual(app.read_bytes(), b"old")
            self.assertFalse(app.with_name(info["name"]).exists())
            au.update_appimage(info, self.data, app, lambda f: None, lambda: False, run_tool=tool(b"new"))
        self.assertEqual(app.read_bytes(), b"new")
        self.assertFalse(app.with_name(info["name"]).exists())


if __name__ == "__main__":
    unittest.main()
