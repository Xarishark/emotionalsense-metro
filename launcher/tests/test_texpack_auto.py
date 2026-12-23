"""Round 28: the background upscaler that runs beside the game (metro_texpack.AutoUpscaler); ported from the P3's test_texpack_auto."""
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import metro_config  # noqa: E402
import metro_launcher  # noqa: E402
import metro_texpack as T  # noqa: E402


def make_data(d: Path, n_queue: int = 3, model: str = "avideo4") -> Path:
    (d / "texpack").mkdir(parents=True)
    (d / "texpack" / T.COMPLETE_MARKER).write_text(json.dumps({"textures": 1, "model": model, "rules": T.RULES_VERSION}))
    (d / "texqueue").mkdir()
    for i in range(n_queue):
        f = d / "texqueue" / f"{i:016x}.png"
        f.write_bytes(b"png")
        os.utime(f, (time.time() - 60,) * 2)
    return d


def fake_build(src, out, backend, cancelled=lambda: False, **kw):
    out.mkdir(parents=True, exist_ok=True)
    for f in Path(src).glob("*.png"):          # the "upscale": a file of the same name in the staging folder
        (out / f.name).write_bytes(b"4x")
    return 1


REAL_TOOLS_READY = T.tools_ready          # setUp replaces it


class Auto(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.data = make_data(Path(self.tmp.name))
        self.cfg = {"tex_pack": "on", "texpack_auto": "on", "tex_model": "avideo4"}
        p = [mock.patch.object(T, "build_pack", fake_build), mock.patch.object(T, "tools_ready", lambda d, m="avideo4": True),
             mock.patch.object(T, "ensure_tools_present", lambda d: {"realesrgan": Path("x")})]
        for x in p:
            x.start()
            self.addCleanup(x.stop)
        self.addCleanup(self.tmp.cleanup)

    def test_wanted_only_with_pack_on_built_and_option(self):
        self.assertTrue(T.auto_wanted(self.data, self.cfg))
        self.assertTrue(T.auto_wanted(self.data, {"tex_pack": "on"}))                      # the default is on
        self.assertFalse(T.auto_wanted(self.data, {"tex_pack": "off"}))
        self.assertFalse(T.auto_wanted(self.data, dict(self.cfg, texpack_auto="off")))
        self.assertFalse(T.auto_wanted(self.data, dict(self.cfg, tex_pack="/some/folder")))   # a hand-chosen folder is never touched
        with mock.patch.dict(os.environ, {T.AUTO_ENV: "off"}):
            self.assertFalse(T.auto_wanted(self.data, self.cfg))
        self.assertFalse(T.auto_wanted(Path(self.tmp.name) / "nowhere", self.cfg))
        with tempfile.TemporaryDirectory() as d2:
            self.assertTrue(T.auto_wanted(make_data(Path(d2) / "x", model="dat2"), dict(self.cfg, tex_model="dat2")))
            self.assertFalse(T.auto_wanted(self.data, dict(self.cfg, tex_model="dat2")))     # that model has no pack yet
        (self.data / "texpack" / T.COMPLETE_MARKER).write_text(json.dumps({"model": "avideo4", "rules": 0}))   # an old pack is rebuilt, not fed
        self.assertFalse(T.auto_wanted(self.data, self.cfg))
        self.assertEqual(metro_config.CONFIG_DEFAULTS["texpack_auto"], "on")

    def test_start_auto_is_none_when_not_wanted_and_clears_files_a_crash_left(self):
        T.write_atomic(self.data / "texqueue" / T.SCENE_FILE, "play\n")
        T.write_atomic(self.data / "texqueue" / T.STATUS_FILE, "run 1 1\n")
        self.assertIsNone(T.start_auto(self.data, Path("g"), {"tex_pack": "off"}))
        self.assertIsNone(T.start_auto(self.data, Path("g"), dict(self.cfg, texpack_auto="off")))
        self.assertFalse((self.data / "texqueue" / T.SCENE_FILE).exists() or (self.data / "texqueue" / T.STATUS_FILE).exists())
        self.assertFalse(T.game_in_match(self.data))

    def test_processes_queue_bumps_added_and_stops_with_the_game(self):
        u = T.AutoUpscaler(self.data, None, self.cfg, period=0.05, batch=2, boot_wait=0)
        u.start()
        deadline = time.time() + 5
        while list((self.data / "texqueue").glob("*.png")) and time.time() < deadline:
            time.sleep(0.02)
        u.stop(5)
        self.assertFalse(u.is_alive())
        self.assertEqual(sorted(p.name for p in (self.data / "texpack").glob("*.png")), [f"{i:016x}.png" for i in range(3)])
        self.assertEqual(list((self.data / "texqueue").glob("*.png")), [])
        self.assertGreaterEqual(int((self.data / "texpack" / T.ADDED_MARKER).read_text()), 2)   # two batches: 2 + 1
        self.assertFalse((self.data / T.STAGE_DIR).exists() or (self.data / T.BATCH_DIR).exists())
        self.assertTrue(T.pack_built(self.data, "avideo4") and T.pack_rules(self.data, "avideo4") == T.RULES_VERSION)   # the marker survived, rules kept

    def test_stop_leaves_the_rest_queued_and_never_runs_after_stop(self):
        u = T.AutoUpscaler(self.data, None, self.cfg, period=30)
        u.halt.set()
        u.run()                                                                                    # returns at once
        self.assertEqual(len(list((self.data / "texqueue").glob("*.png"))), 3)
        self.assertFalse((self.data / "texpack" / T.ADDED_MARKER).exists())

    def test_young_files_wait_and_files_already_in_the_pack_are_dropped(self):
        q = self.data / "texqueue"
        (q / "ffffffffffffffff.png").write_bytes(b"png")                                           # just written by the game
        (self.data / "texpack" / "0000000000000000.estx").write_bytes(b"x")                        # done before
        u = T.AutoUpscaler(self.data, None, self.cfg, min_age=3.0)
        self.assertEqual([p.name for p in u.pending()], ["0000000000000001.png", "0000000000000002.png"])
        self.assertFalse((q / "0000000000000000.png").exists())

    def test_failures_stop_after_three_and_keep_the_queue(self):
        def boom(*a, **k):
            raise T.TexPackError("no gpu")
        logs = []
        with mock.patch.object(T, "build_pack", boom):
            u = T.AutoUpscaler(self.data, None, self.cfg, period=0.05, log=logs.append, boot_wait=0)
            u.start()
            u.join(5)
        self.assertFalse(u.is_alive())
        self.assertEqual(len([l for l in logs if "no gpu" in l]), 3)
        self.assertEqual(len(list((self.data / "texqueue").glob("*.png"))), 3)
        self.assertFalse((self.data / T.STAGE_DIR).exists())

    # -- only outside a song -------------------------------------------------------------------------------

    def scene(self, text):
        T.write_atomic(self.data / "texqueue" / T.SCENE_FILE, text)

    def status(self):
        try:
            return (self.data / "texqueue" / T.STATUS_FILE).read_text().split()
        except OSError:
            return None

    def wait_for(self, cond, secs=5.0):
        end = time.time() + secs
        while not cond() and time.time() < end:
            time.sleep(0.02)
        return cond()

    def queued(self):
        return len(list((self.data / "texqueue").glob("*.png")))

    def test_no_batch_during_a_song_and_it_starts_at_once_when_the_song_is_over(self):
        self.scene("play\n")
        u = T.AutoUpscaler(self.data, None, self.cfg, period=30, tick=0.05, boot_wait=0)
        u.start()
        time.sleep(0.5)
        self.assertEqual(self.queued(), 3)                                   # nothing taken during the song
        self.assertFalse((self.data / "texpack" / T.ADDED_MARKER).exists())
        self.scene("out\n")                                                  # the song is over: no 30 s wait
        self.assertTrue(self.wait_for(lambda: self.queued() == 0, 3))
        self.assertTrue(self.wait_for(lambda: (self.status() or [""])[0] == "done"))
        u.stop(5)
        self.assertEqual(self.status()[:2], ["done", "3"])                   # the notice's last word: 3 textures made

    def test_a_song_in_the_middle_of_a_batch_kills_the_tool_and_leaves_the_queue_intact(self):
        started, procs = threading.Event(), []

        def slow_build(src, out, backend, cancelled=lambda: False, **kw):
            p = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])     # the upscaler tool
            procs.append(p)
            backend.on_spawn(p)
            started.set()
            p.wait()
            raise T.TexPackError("tool killed") if cancelled() else AssertionError("not killed by a song")

        self.scene("out\n")
        logs = []
        with mock.patch.object(T, "build_pack", slow_build):
            u = T.AutoUpscaler(self.data, None, self.cfg, period=30, tick=0.05, boot_wait=0, log=logs.append)
            u.start()
            self.assertTrue(started.wait(5))
            self.assertEqual(self.status()[:2], ["run", "3"])
            t0 = time.time()
            self.scene("play\n")                                              # a song begins in the middle of the batch
            self.assertTrue(self.wait_for(lambda: procs[0].poll() is not None, 3))
            self.assertLess(time.time() - t0, 2)
            self.assertTrue(self.wait_for(lambda: (self.status() or [""])[0] == "idle"))
            self.assertEqual(self.queued(), 3)                                   # the queue is intact
            self.assertEqual(list((self.data / "texpack").glob("*.png")), [])    # nothing partial in the pack
            self.assertFalse((self.data / T.STAGE_DIR).exists() or (self.data / T.BATCH_DIR).exists())
            time.sleep(0.4)
            self.assertEqual(len(procs), 1)                                      # and no new batch during the song
            started.clear()
            self.scene("out\n")                                                  # resumes at once outside it
            self.assertTrue(started.wait(5))
            self.assertEqual(len(procs), 2)
            u.stop(5)                                                            # the game ended: stop kills the batch in hand
            self.assertFalse(u.is_alive())
            self.assertIsNotNone(procs[1].poll())
        self.assertTrue(any("batch interrupted by a song" in l for l in logs))

    def test_dat2_goes_one_file_at_a_time_and_a_song_stops_its_inference(self):
        u = T.AutoUpscaler(self.data, None, dict(self.cfg, tex_model="dat2"))
        self.assertEqual(u.batch, 1)
        u.dat2 = mock.Mock()
        u.interrupt()
        u.dat2.interrupt.assert_called_once_with()
        d = T.Dat2.__new__(T.Dat2)
        d.running = mock.Mock(terminate=False)
        d.interrupt()
        self.assertTrue(d.running.terminate)

    def test_dat2_is_ready_only_with_weights_and_runtime_on_disk(self):
        ort = self.data / "tools" / "ort" / "x"                 # the real path depends on this Python having a pinned wheel
        with mock.patch.dict(os.environ, {}, clear=False), mock.patch.object(T.dl, "ort_dir", lambda d: ort):
            os.environ.pop("METRO_ORT_PATH", None)
            self.assertFalse(REAL_TOOLS_READY(self.data, "dat2"))
            T.dl.dat2_weights(self.data).parent.mkdir(parents=True, exist_ok=True)
            T.dl.dat2_weights(self.data).write_bytes(b"x")
            self.assertFalse(REAL_TOOLS_READY(self.data, "dat2"))
            (ort / "onnxruntime").mkdir(parents=True)
            self.assertTrue(REAL_TOOLS_READY(self.data, "dat2"))
            with mock.patch.object(T.dl, "ort_dir", mock.Mock(side_effect=T.TexPackError("no build for this Python"))):
                self.assertFalse(REAL_TOOLS_READY(self.data, "dat2"))

    def test_without_a_scene_file_it_counts_as_outside(self):
        self.assertFalse(T.game_in_match(self.data))
        (self.data / "texqueue" / T.SCENE_FILE).write_text("garbage")
        self.assertFalse(T.game_in_match(self.data))

    def test_one_auto_serves_every_game_and_waits_for_a_song_in_any(self):
        with tempfile.TemporaryDirectory() as d2:
            other = make_data(Path(d2) / "bs")
            u = T.AutoUpscaler(self.data, None, self.cfg, others=((other, None),), min_age=0)
            for f in [*(self.data / "texqueue").glob("*.png"), *(other / "texqueue").glob("*.png")]:
                f.unlink()
            (other / "texqueue" / "00000000000000aa.png").write_bytes(b"x")
            self.assertEqual([f.name for f in u.pending()], ["00000000000000aa.png"])
            self.assertEqual(u.edata, other)
            T.write_atomic(other / "texqueue" / T.SCENE_FILE, "play\n")
            self.assertTrue(u.in_match())
            u.status("idle")
            self.assertTrue((self.data / "texqueue" / T.STATUS_FILE).exists() and (other / "texqueue" / T.STATUS_FILE).exists())

    def test_run_game_starts_the_auto_with_every_game_and_stops_it_even_on_ctrl_c(self):
        with tempfile.TemporaryDirectory() as td:
            auto = [mock.Mock(), mock.Mock()]
            starts = mock.Mock(side_effect=auto)
            codes = iter([metro_config.GAME_EXIT_RESTART, 0])
            with mock.patch.object(T, "start_auto", starts):
                self.assertEqual(metro_launcher.run_game(Path(td), metro_config.load_config(Path(td)), [], call=lambda c, env: next(codes)), 0)
            self.assertEqual(starts.call_count, 2)                               # the restart (76) gets its own upscaler
            auto[0].stop.assert_called_once()
            auto[1].stop.assert_called_once()

            def interrupted(c, env):
                raise KeyboardInterrupt
            a = mock.Mock()
            with mock.patch.object(T, "start_auto", lambda *x, **k: a):
                with self.assertRaises(KeyboardInterrupt):
                    metro_launcher.run_game(Path(td), metro_config.load_config(Path(td)), [], call=interrupted)
            a.stop.assert_called_once()

    def test_option_in_the_config_and_the_cli(self):
        self.assertEqual(metro_config.validate_config({"texpack_auto": "off"})["texpack_auto"], "off")
        self.assertEqual(metro_config.validate_config({"texpack_auto": "bad"})["texpack_auto"], "on")
        args = metro_launcher.build_parser().parse_args(["--texpack-auto", "off"])
        self.assertEqual(metro_launcher._apply_cli_overrides({}, args)["texpack_auto"], "off")


if __name__ == "__main__":
    unittest.main()
