"""Tests for the AI texture pack: images, downloads (local server), build, routes, job (no game, no network)."""

from __future__ import annotations

import hashlib
import http.server
import json
import random
import os
import subprocess
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from unittest import mock

LAUNCHER_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(LAUNCHER_DIR))

import metro_texdl as dl  # noqa: E402
import metro_texpack as tp  # noqa: E402

BLOB = bytes(range(256)) * 4096   # 1 MiB


@unittest.skipIf(sys.platform.startswith("win"), "the fake tool is a script")
class TestUpscalerEnvironment(unittest.TestCase):
    """The AppImage's own library path must not reach the upscaler: its Vulkan fails with it."""

    def test_bundle_libraries_are_not_passed_on(self):
        from PIL import Image
        with tempfile.TemporaryDirectory() as td:
            tool = Path(td) / "tool"
            tool.write_text(f"#!{sys.executable}\nimport os, shutil, sys\n"
                            f"if {td!r} in os.environ.get('LD_LIBRARY_PATH', ''): sys.exit('bundle libraries')\n"
                            "a = sys.argv\nshutil.copytree(a[a.index('-i') + 1], a[a.index('-o') + 1], dirs_exist_ok=True)\n")
            tool.chmod(0o755)
            with mock.patch.object(sys, "_MEIPASS", td, create=True), mock.patch.dict(os.environ, {"LD_LIBRARY_PATH": td}):
                out = tp.Ncnn(tool)({"a": Image.new("RGB", (4, 4))})
            self.assertEqual(out["a"].size, (4, 4))


class _Handler(http.server.BaseHTTPRequestHandler):
    hits = 0

    def do_GET(self):
        type(self).hits += 1
        body = BLOB
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        for i in range(0, len(body), 1 << 16):
            self.wfile.write(body[i:i + (1 << 16)])

    def log_message(self, *a):
        pass


class TestDownload(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), _Handler)
        cls.url = f"http://127.0.0.1:{cls.srv.server_address[1]}/blob"
        threading.Thread(target=cls.srv.serve_forever, daemon=True).start()
        cls.sha = hashlib.sha256(BLOB).hexdigest()

    @classmethod
    def tearDownClass(cls):
        cls.srv.shutdown()

    def test_ok_then_resume_skips_the_network(self):
        with tempfile.TemporaryDirectory() as td:
            dest = Path(td) / "dl" / "blob"
            dl.download(self.url, self.sha, dest)
            self.assertEqual(dest.read_bytes(), BLOB)
            hits = _Handler.hits
            dl.download(self.url, self.sha, dest)         # already verified: nothing fetched
            self.assertEqual(_Handler.hits, hits)

    def test_wrong_sha256_is_refused_and_leaves_nothing(self):
        with tempfile.TemporaryDirectory() as td:
            dest = Path(td) / "blob"
            with self.assertRaises(dl.TexPackError):
                dl.download(self.url, "0" * 64, dest)
            self.assertEqual(os.listdir(td), [])

    def test_cancel_removes_the_partial_file(self):
        with tempfile.TemporaryDirectory() as td:
            dest = Path(td) / "blob"
            with self.assertRaises(dl.Cancelled):
                dl.download(self.url, self.sha, dest, cancelled=lambda: True)
            self.assertEqual(os.listdir(td), [])

    def test_unreachable_server(self):
        with tempfile.TemporaryDirectory() as td:
            with self.assertRaises(dl.TexPackError):
                dl.download("http://127.0.0.1:1/x", self.sha, Path(td) / "x")

    def test_ensure_tools_downloads_unpacks_and_is_resumable(self):
        with tempfile.TemporaryDirectory() as td:
            z = Path(td) / "tool.zip"
            with zipfile.ZipFile(z, "w") as zf:
                zf.writestr("realesrgan/realesrgan-ncnn-vulkan", "#!/bin/sh\n")
                zf.writestr("realesrgan/models/m.param", "x")
            tool = dl.Tool("realesrgan", "http://x/tool.zip", hashlib.sha256(z.read_bytes()).hexdigest(), 1,
                           "realesrgan/realesrgan-ncnn-vulkan", "realesrgan/models", "")
            data = Path(td) / "data"
            calls = []
            with mock.patch.dict(dl.TOOLS, {"linux-x86_64": [tool]}), mock.patch.object(dl, "platform_key", return_value="linux-x86_64"), \
                    mock.patch.object(dl, "download", side_effect=lambda url, sha, dest, *a, **k: (calls.append(url), dest.parent.mkdir(parents=True, exist_ok=True), dest.write_bytes(z.read_bytes()))):
                out = dl.ensure_tools(data, model="avideo4")
                self.assertTrue(out["realesrgan"].exists())
                dl.ensure_tools(data, model="avideo4")          # second run: nothing to fetch
            self.assertEqual(len(calls), 1)

    def test_unpack_refuses_paths_outside(self):
        with tempfile.TemporaryDirectory() as td:
            z = Path(td) / "bad.zip"
            with zipfile.ZipFile(z, "w") as zf:
                zf.writestr("../evil", "x")
            with self.assertRaises(dl.TexPackError):
                dl.unpack(z, Path(td) / "out")
            self.assertFalse((Path(td) / "evil").exists())

    def test_pins_are_well_formed(self):
        for tools in dl.TOOLS.values():
            for t in tools:
                self.assertEqual(len(t.sha256), 64)
                self.assertTrue(t.url.startswith("https://"))
        self.assertEqual(len(dl.MODEL_SHA256), 64)
        for v in dl.ORT.values():
            for url, sha, _ in v.values():
                self.assertEqual(len(sha), 64)
                self.assertTrue(url.startswith("https://files.pythonhosted.org/"))


class TestImages(unittest.TestCase):
    def test_bleed_and_reflect_pad_small_texture(self):
        from PIL import Image

        im = Image.new("RGBA", (4, 4), (0, 0, 0, 0))
        im.putpixel((1, 1), (200, 100, 50, 255))
        im.putpixel((2, 1), (200, 100, 50, 255))
        self.assertEqual(tp.bleed_rgb(im).getpixel((0, 0)), (200, 100, 50, 0))   # colour bled in, alpha kept

        rgb, alpha_rgb, pad = tp.prepare_for_upscale(im)
        self.assertEqual((pad, rgb.size), (8, (20, 20)))
        self.assertEqual(alpha_rgb.size, (20, 20))
        final = tp.finish_upscale(rgb.resize((80, 80)), alpha_rgb.resize((80, 80)), 4, 4, 4, pad)
        self.assertEqual((final.size, final.mode), ((16, 16), "RGBA"))

    def test_magenta_atlas_filler_is_bled_over_but_a_few_magenta_pixels_stay(self):
        from PIL import Image

        im = Image.new("RGBA", (16, 16), (255, 0, 255, 255))        # half filler, half art
        for y in range(16):
            for x in range(8):
                im.putpixel((x, y), (200, 150, 20, 255))
        rgb, alpha, _ = tp.prepare_for_upscale(im)
        self.assertEqual((alpha.getpixel((0, 0))[0], alpha.getpixel((alpha.width - 1, 0))[0]), (255, 0))   # art opaque, key transparent
        self.assertEqual(rgb.getpixel((9, 8))[:2], (200, 150))        # no magenta next to the art
        art = Image.new("RGBA", (16, 16), (10, 10, 10, 255))
        art.putpixel((3, 3), (255, 0, 255, 255))                      # real magenta in the art: kept
        self.assertEqual(tp.prepare_for_upscale(art)[0].getpixel((3, 3)), (255, 0, 255))

    def test_sprite_and_text_rules(self):
        from PIL import Image, ImageDraw

        strip = Image.new("RGBA", (128, 24), (0, 0, 0, 0))                 # effect strip: binary alpha, short side 24
        ImageDraw.Draw(strip).rectangle((10, 4, 90, 20), fill=(200, 80, 40, 255))
        self.assertEqual(tp.classify(strip), "sprite")
        text = Image.new("RGBA", (128, 64), (255, 255, 255, 0))             # white text, antialiased: hard alpha edges
        d = ImageDraw.Draw(text)
        for x in range(4, 120, 6):
            d.rectangle((x, 10, x + 2, 50), fill=(255, 255, 255, 255))
            d.rectangle((x + 3, 10, x + 3, 50), fill=(255, 255, 255, 120))
        self.assertEqual(tp.classify(text), "text")
        glow = Image.new("RGBA", (100, 100))                                 # soft white glow: not an illustration
        glow.putdata([(255, 255, 255, max(0, 255 - int(((x - 50) ** 2 + (y - 50) ** 2) ** 0.5 * 4))) for y in range(100) for x in range(100)])
        self.assertEqual(tp.classify(glow), "interface")
        label = Image.new("RGBA", (128, 64), (230, 230, 230, 255))        # grey labels on a light gradient panel (118 colours)
        ImageDraw.Draw(label).text((4, 20), "HIGH SCORE", fill=(90, 90, 90, 255))
        self.assertEqual(tp.classify(label), "interface")
        import random
        rnd = random.Random(1)
        art = Image.new("RGBA", (128, 128))                                  # a cover: many colours
        art.putdata([(rnd.randrange(256), rnd.randrange(256), rnd.randrange(256), 255) for _ in range(128 * 128)])
        self.assertIsNone(tp.classify(art))
        gear = Image.new("RGBA", (256, 256), (40, 40, 44, 255))
        gear.paste((255, 0, 255, 255), (128, 0, 256, 256))
        self.assertEqual(tp.classify(gear), "gear")
        self.assertIsNone(tp.classify(Image.new("RGBA", (64, 64), (0, 0, 0, 0))))

    def test_classes_go_through_lanczos_not_the_model(self):
        from PIL import Image, ImageDraw

        with tempfile.TemporaryDirectory() as td:
            q = Path(td) / "q"
            q.mkdir()
            strip = Image.new("RGBA", (64, 16), (0, 0, 0, 0))
            ImageDraw.Draw(strip).rectangle((8, 2, 40, 12), fill=(9, 9, 9, 255))
            strip.save(q / "0001.png")
            import random
            rnd = random.Random(2)
            art = Image.new("RGBA", (64, 64))
            art.putdata([(rnd.randrange(256), rnd.randrange(256), rnd.randrange(256), 255) for _ in range(64 * 64)])
            art.save(q / "0002.png")
            seen = []
            logs = []
            tp.build_pack(q, Path(td) / "out", lambda b: (seen.append(sorted(b)), fake_backend(b))[1], log=logs.append)
            self.assertEqual(seen, [["0002.png"]])                              # the strip never reached the model
            self.assertTrue((Path(td) / "out" / "0001.png").is_file())
            self.assertIn("1 sprite, 0 text and 0 interface", logs[0])

    def test_opaque_texture_has_no_alpha_pass(self):
        from PIL import Image

        rgb, alpha, pad = tp.prepare_for_upscale(Image.new("RGBA", (64, 32), (1, 2, 3, 255)))
        self.assertEqual((alpha, pad), (None, 0))

    def test_one_pixel_line_pads(self):
        from PIL import Image

        rgb, _, pad = tp.prepare_for_upscale(Image.new("RGBA", (1, 16), (9, 9, 9, 255)))
        self.assertEqual(rgb.size, (17, 32))


def fake_backend(batch):
    return {n: im.resize((im.width * 4, im.height * 4)) for n, im in batch.items()}


class TestBuild(unittest.TestCase):
    def _queue(self, root, names, size=(64, 64), alpha=255):
        from PIL import Image

        q = root / "q"
        q.mkdir(exist_ok=True)
        rnd = random.Random(3)
        for n in names:   # many colours: an illustration, so the model (the fake one) sees it
            im = Image.new("RGBA", size)
            im.putdata([(rnd.randrange(256), rnd.randrange(256), rnd.randrange(256), alpha) for _ in range(size[0] * size[1])])
            im.save(q / n)
        return q

    def test_build_resumable_and_estx_counts_as_present(self):
        from PIL import Image

        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            q = self._queue(root, ["0001.png", "0002.png", "0003.png"], alpha=128)
            out = root / "texpack"
            out.mkdir()
            Image.new("RGBA", (64, 64)).save(out / "0001.png")
            (out / "0002.estx").write_bytes(b"x")
            seen = []
            n = tp.build_pack(q, out, lambda b: (seen.append(sorted(b)), fake_backend(b))[1])
            self.assertEqual(n, 1)
            self.assertEqual(seen, [["0003.png", "a_0003.png"]])       # alpha goes through the model as a second picture
            with Image.open(out / "0003.png") as im:
                self.assertEqual((im.size, im.getpixel((0, 0))[3]), ((256, 256), 128))
            self.assertEqual([p.name for p in out.glob("*.part")], [])

    def test_cancel_keeps_finished_chunks_and_a_rerun_finishes(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            q = self._queue(root, [f"{i:04d}.png" for i in range(5)])
            out = root / "texpack"
            flag = {"stop": False}

            def backend(b):
                flag["stop"] = True                 # cancel after the first chunk
                return fake_backend(b)

            with self.assertRaises(dl.Cancelled):
                tp.build_pack(q, out, backend, cancelled=lambda: flag["stop"], chunk=2)
            self.assertEqual(len(list(out.glob("*.png"))), 2)
            self.assertEqual(tp.build_pack(q, out, fake_backend, chunk=2), 3)
            self.assertEqual(len(list(out.glob("*.png"))), 5)


class TestMarkersAndEnv(unittest.TestCase):
    def test_marker_model_rebuild_and_pack_arg(self):
        with tempfile.TemporaryDirectory() as td:
            ed = Path(td)
            self.assertEqual(tp.pack_arg(ed, "on", "avideo4"), "on")                  # nothing yet
            self.assertEqual(tp.pack_arg(ed, "off", "avideo4"), "off")
            self.assertEqual(tp.pack_arg(ed, "/my/pack", "avideo4"), "/my/pack")
            (ed / "texpack").mkdir()
            (ed / "texpack" / "0001.png").write_bytes(b"x")                           # the player's own file: used
            self.assertEqual(tp.pack_arg(ed, "on", "avideo4"), "on")
            (ed / "texpack" / tp.BUILDING_MARKER).write_text("")                      # half built
            self.assertTrue(tp.pack_arg(ed, "on", "avideo4").endswith(tp.DISABLED_DIR))
            (ed / "texpack" / tp.BUILDING_MARKER).unlink()
            (ed / "texpack" / tp.COMPLETE_MARKER).write_text(json.dumps({"model": "avideo4", "rules": tp.RULES_VERSION}))
            self.assertEqual(tp.pack_arg(ed, "on", "avideo4"), "on")                  # built
            self.assertEqual(tp.pack_dir(ed, "dat2"), ed / "texpack-dat2")            # another model has its own folder
            self.assertEqual(tp.pack_arg(ed, "auto", "dat2"), "off")                  # and nothing in it yet
            self.assertEqual(tp.pack_dir(ed, "avideo4"), ed / "texpack")
            (ed / "texpack" / tp.COMPLETE_MARKER).write_text(json.dumps({"model": "avideo4"}))   # a pack from before the rules
            self.assertTrue(tp.needs_rebuild(ed, "avideo4"))
            (ed / "texpack" / tp.COMPLETE_MARKER).unlink()
            (ed / "texpack" / tp.BUILDING_MARKER).write_text("dat2")                  # half built by the other model
            self.assertEqual(tp.pack_dir(ed, "avideo4"), ed / "texpack-avideo4")
            (ed / "texpack-avideo4").mkdir()                                          # its own folder wins from then on
            (ed / "texpack" / tp.BUILDING_MARKER).write_text("avideo4")
            self.assertEqual(tp.pack_dir(ed, "avideo4"), ed / "texpack-avideo4")


class TestRoutes(unittest.TestCase):
    def test_every_route_has_a_script_and_the_profile_route_exists(self):
        for ed in ("ce_kr", "bs_kr"):
            routes = tp.read_routes(ed)
            self.assertIn(tp.PROFILE_ROUTE, [r[0] for r in routes], ed)
            for name, frames, _ in routes:
                self.assertGreater(frames, 100)
                self.assertTrue((tp.routes_dir(ed) / f"{name}.script").is_file(), (ed, name))

    def test_each_edition_has_its_own_routes(self):
        self.assertNotEqual(tp.routes_dir("ce_kr"), tp.routes_dir("bs_kr"))
        self.assertEqual(tp.routes_dir("bs_kr").name, "bs_kr")
        self.assertEqual({n: f for n, _, f in tp.read_routes("bs_kr")}["play_4b"], "")   # the BS has no debug autoplay (the route mashes)

    def test_autoplay_flag_is_only_on_the_result_route(self):
        flags = {n: f for n, _, f in tp.read_routes()}
        self.assertEqual(flags["play_4b"], "ap")
        self.assertEqual(flags["season2"], "s2")

    def test_scratch_data_links_the_disc_and_copies_the_save(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            ed = root / "data"
            (ed / "disc").mkdir(parents=True)
            (ed / "module").mkdir()
            (ed / "disc_lba.txt").write_text("1")
            s2 = ed / "ms" / "PSP" / "SAVEDATA" / "ULKS46190DAT"
            s2.mkdir(parents=True)
            (s2 / "DATA.TPA").write_text("s2")
            ms = root / "base"
            (ms / "PSP" / "SAVEDATA" / "X").mkdir(parents=True)
            (ms / "PSP" / "SAVEDATA" / "X" / "SD.BIN").write_text("sd")
            sc = tp.scratch_data(ed, root / "sc", ms=ms, season2=True)
            self.assertTrue((sc / "disc").is_symlink() or (sc / "disc").exists())
            self.assertTrue(tp.has_save(sc / "ms"))
            self.assertEqual((sc / "ms/PSP/SAVEDATA/ULKS46190DAT/DATA.TPA").read_text(), "s2")
            (sc / "ms/PSP/SAVEDATA/X/SD.BIN").write_text("changed")
            self.assertEqual((ms / "PSP/SAVEDATA/X/SD.BIN").read_text(), "sd")          # a copy
            self.assertFalse((tp.scratch_data(ed, root / "sc2") / "ms" / "PSP").exists())   # empty save by default

    def test_merge_dump_is_the_union(self):
        with tempfile.TemporaryDirectory() as td:
            out = Path(td)
            for r, names in (("a", ["1.png", "2.png"]), ("b", ["2.png", "3.png"])):
                (out / r).mkdir()
                for n in names:
                    (out / r / n).write_bytes(n.encode())
            self.assertEqual(tp.merge_dump(out, ["a", "b"]), 3)


class TestJob(unittest.TestCase):
    def test_run_builds_marks_and_each_model_keeps_its_pack(self):
        from PIL import Image

        with tempfile.TemporaryDirectory() as td:
            ed = Path(td)
            allp = ed / "texdump" / "all"
            allp.mkdir(parents=True)
            Image.new("RGBA", (16, 16), (1, 2, 3, 255)).save(allp / "0001.png")
            steps = []

            def run(model):
                job = tp.Job(ed, ed / "game" / "x", model, step=steps.append)
                with mock.patch.object(tp.Job, "_backend", return_value=fake_backend), \
                        mock.patch.object(tp, "dump_textures", return_value=1), \
                        mock.patch.object(tp, "compress_pack", return_value=0):
                    return job.run()

            self.assertEqual(run("avideo4"), 1)
            self.assertEqual((tp.pack_built(ed, "avideo4"), tp.pack_model(ed, "avideo4"), tp.pack_textures(ed, "avideo4")), (True, "avideo4", 1))
            (ed / "texpack" / "kept.png").write_bytes(b"old")
            run("dat2")                                                        # another model: its own folder
            self.assertEqual((tp.pack_dir(ed, "dat2"), tp.pack_model(ed, "dat2")), (ed / "texpack-dat2", "dat2"))
            self.assertEqual(tp.pack_dir(ed, "avideo4"), ed / "texpack")
            self.assertTrue((ed / "texpack" / "kept.png").exists())
            self.assertEqual(steps[:3], ["tools", "dump", "build"])

    def test_run_queue_empties_the_queue_into_the_pack(self):
        from PIL import Image

        with tempfile.TemporaryDirectory() as td:
            ed = Path(td)
            (ed / "texqueue").mkdir()
            Image.new("RGBA", (16, 16), (1, 2, 3, 255)).save(ed / "texqueue" / "00aa.png")
            job = tp.Job(ed, ed / "game" / "x", "avideo4")
            with mock.patch.object(tp.Job, "_backend", return_value=fake_backend), mock.patch.object(tp, "compress_pack", return_value=0):
                self.assertEqual(job.run_queue(), 1)
            self.assertEqual(tp.queue_count(ed), 0)
            self.assertTrue(tp.pack_built(ed, "avideo4"))

    def test_unknown_model_is_refused(self):
        with self.assertRaises(dl.TexPackError):
            tp.Job(Path("."), Path("."), "nope")

    def test_compress_pack_reads_the_game_report(self):
        with tempfile.TemporaryDirectory() as td:
            ed = Path(td)
            (ed / "texpack").mkdir()
            exe = ed / "fakegame"
            exe.write_text("#!/bin/sh\necho 'compressed 7, failed 0'\n")
            exe.chmod(0o755)
            with mock.patch("platform.machine", return_value="x86_64"):
                self.assertEqual(tp.compress_pack(ed, exe), 7)
                exe.write_text("#!/bin/sh\necho 'compressed 1, failed 1'\nexit 1\n")
                with self.assertRaises(dl.TexPackError):
                    tp.compress_pack(ed, exe)

    def test_compress_pack_beats_when_the_game_stays_silent(self):
        # The "frozen UI" bug: BC7 compression prints nothing for minutes, so the
        # progress text must still advance. A fake game that sleeps past one beat
        # interval without printing must produce at least one heartbeat log line.
        with tempfile.TemporaryDirectory() as td:
            ed = Path(td)
            (ed / "texpack").mkdir()
            exe = ed / "fakegame"
            exe.write_text("#!/bin/sh\nsleep 3\necho 'compressed 4, failed 0'\n")
            exe.chmod(0o755)
            beats: List[str] = []
            with mock.patch("platform.machine", return_value="x86_64"):
                self.assertEqual(tp.compress_pack(ed, exe, beats.append), 4)
            self.assertTrue(any("compressing textures" in b for b in beats),
                            f"expected a heartbeat log, got {beats!r}")


@unittest.skipUnless(os.environ.get("METRO_GAME"), "set METRO_GAME to the game binary to test --compress-textures")
class TestHostCompress(unittest.TestCase):
    def test_png_to_estx_and_keep_list(self):
        import random
        from PIL import Image

        random.seed(1)
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            for n in ("00000000000000aa", "00000000000000bb"):
                im = Image.new("RGBA", (64, 64))
                im.putdata([(random.randrange(256), random.randrange(256), random.randrange(256), 255) for _ in range(4096)])
                im.save(d / f"{n}.png")
            keep = d.parent / "keep.txt"
            keep.write_text("bb\n")
            r = subprocess.run([os.environ["METRO_GAME"], "--compress-textures", str(d)],
                               env={**os.environ, "EMOTIONALSENSE_KEEP_PNG": str(keep)}, capture_output=True, text=True)
            keep.unlink()
            self.assertIn("compressed 1, failed 0", r.stdout)
            self.assertEqual(sorted(p.name for p in d.iterdir()), ["00000000000000aa.estx", "00000000000000bb.png"])


class DumpEnvironment(unittest.TestCase):
    def test_routes_run_with_the_buttons_they_were_recorded_with(self):
        with tempfile.TemporaryDirectory() as d, mock.patch.object(tp.subprocess, "Popen") as popen, \
                mock.patch.dict(os.environ, {"EMOTIONALSENSE_METRO_CONFIRM": "cross", "EMOTIONALSENSE_METRO_BUTTONS": "xbox"}):
            popen.return_value.poll.return_value = 0
            tp._run_game(Path(d) / "game", Path(d), {}, 1, 5, lambda: False)
        env = popen.call_args.kwargs["env"]
        self.assertEqual((env["EMOTIONALSENSE_METRO_CONFIRM"], env["EMOTIONALSENSE_METRO_BUTTONS"]), ("circle", "playstation"))


if __name__ == "__main__":
    unittest.main()
