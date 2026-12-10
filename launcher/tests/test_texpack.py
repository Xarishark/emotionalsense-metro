"""Tests for metro_texpack (`texqueue/` -> `texpack/`, <=8px reflect pad/crop, alpha bleed)."""

from __future__ import annotations

import sys
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

LAUNCHER_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(LAUNCHER_DIR))

import metro_texpack  # noqa: E402


class TestTexpack(unittest.TestCase):
    def test_bleed_and_reflect_pad_small_texture(self):
        from PIL import Image

        im = Image.new("RGBA", (4, 4), (0, 0, 0, 0))
        im.putpixel((1, 1), (200, 100, 50, 255))
        im.putpixel((2, 1), (200, 100, 50, 255))

        bled = metro_texpack.bleed_rgb(im)
        # Transparent pixel adjacent to visible pixel inherits RGB while keeping alpha=0
        r, g, b, a = bled.getpixel((0, 0))
        self.assertEqual((r, g, b, a), (200, 100, 50, 0))

        rgb, alpha_rgb, pad = metro_texpack.prepare_for_upscale(im)
        self.assertEqual(pad, 8)
        self.assertEqual(rgb.size, (4 + 16, 4 + 16))
        self.assertIsNotNone(alpha_rgb)

        rgb_up = rgb.resize((rgb.width * 4, rgb.height * 4))
        alpha_up = alpha_rgb.resize((rgb.width * 4, rgb.height * 4))
        final = metro_texpack.finish_upscale(rgb_up, alpha_up, 4, 4, 4, pad)
        self.assertEqual(final.size, (16, 16))
        self.assertEqual(final.mode, "RGBA")

    def test_process_queue_resumable_and_cancellable_with_mock_upscaler(self):
        from PIL import Image

        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            qdir = root / "texqueue"
            pdir = root / "texpack"
            qdir.mkdir()
            for name, sz in (("0001.png", (4, 4)), ("0002.png", (16, 16))):
                Image.new("RGBA", sz, (10, 20, 30, 255)).save(qdir / name)
            # Pre-populate 0001.png in pack_dir so resumable skip is tested
            Image.new("RGBA", (16, 16), (10, 20, 30, 255)).save(pdir_pre := (pdir)) if False else None
            pdir.mkdir()
            Image.new("RGBA", (16, 16), (10, 20, 30, 255)).save(pdir / "0001.png")

            fake_bin = root / "realesrgan-ncnn-vulkan"
            fake_bin.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")

            calls = []

            def fake_run(exe, src_png, dst_png, model, scale):
                calls.append((src_png.name, model, scale))
                im = Image.open(src_png)
                im.resize((im.width * scale, im.height * scale)).save(dst_png)

            with mock.patch.object(metro_texpack, "_run_upscaler", side_effect=fake_run):
                res = metro_texpack.process_queue(
                    qdir, pdir, model="avideo4", scale=4, realesrgan_bin=fake_bin
                )
            self.assertFalse(res["cancelled"])
            self.assertEqual(res["done"], 1)
            self.assertEqual(res["total"], 1)
            self.assertEqual(len(calls), 1)
            with Image.open(pdir / "0002.png") as im_out:
                self.assertEqual(im_out.size, (64, 64))

            # Cancellation before processing
            Image.new("RGBA", (16, 16), (1, 2, 3, 255)).save(qdir / "0003.png")
            ev = threading.Event()
            ev.set()
            res_cancel = metro_texpack.process_queue(
                qdir, pdir, model="avideo4", scale=4, realesrgan_bin=fake_bin, cancel=ev
            )
            self.assertTrue(res_cancel["cancelled"])
            self.assertFalse((pdir / "0003.png").exists())


if __name__ == "__main__":
    unittest.main()
