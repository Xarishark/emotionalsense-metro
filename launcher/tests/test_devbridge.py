"""devbridge: host filter, command assembly, profile, shortcut ids, VDF, session.json (no network)."""

from __future__ import annotations

import json
import shlex
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO / "scripts"))

import devbridge as d  # noqa: E402


class TestDevbridge(unittest.TestCase):
    def test_host_filter(self):
        for ok in ("deck@192.168.1.5", "deck@steamdeck.local", "10.0.0.2:22", "deck@169.254.1.1", "localhost", "deck@127.0.0.1", "[fe80::1]"):
            self.assertTrue(d.host_allowed(ok), ok)
        for bad in ("deck@8.8.8.8", "deck@example.com", "deck@steamdeck", "1.2.3.4"):
            self.assertFalse(d.host_allowed(bad), bad)

    def test_shortcut_ids(self):
        # fixed vector: crc32 of '"/home/deck/x/run-dev.sh"EmotionalSense-Metro (dev)' with the top bit set
        exe = "/home/deck/x/run-dev.sh"
        want = (zlib.crc32(b'"/home/deck/x/run-dev.sh"EmotionalSense-Metro (dev)') & 0xFFFFFFFF) | 0x80000000
        self.assertEqual(d.shortcut_appid(exe, d.SHORTCUT_NAME), want)
        self.assertEqual(want, 0xA170C54D)  # frozen literal: guards the formula against edits
        self.assertTrue(want & 0x80000000)
        self.assertEqual(d.shortcut_id64(0x80000001), (0x80000001 << 32) | 0x02000000)
        self.assertEqual(d.shortcut_id64(0x80000001) & 0xFFFFFFFF, 0x02000000)

    def test_vdf_roundtrip_and_find(self):
        vdf = {"shortcuts": {}}
        appid = d.shortcuts_add(vdf, "/r/run-dev.sh", d.SHORTCUT_NAME, "/r")
        back, _ = d.vdf_parse(d.vdf_dump(vdf))
        e = d.shortcuts_find(back, "/r/run-dev.sh")
        self.assertEqual(e["appid"], appid)
        self.assertEqual(e["AppName"], d.SHORTCUT_NAME)
        self.assertIsNone(d.shortcuts_find(back, "/other"))

    def test_glibc_and_sniper(self):
        self.assertEqual(d.parse_glibc("ldd (GNU libc) 2.39"), (2, 39))
        self.assertEqual(d.parse_glibc("ldd (Ubuntu GLIBC 2.35-0ubuntu3) 2.35"), (2, 35))
        self.assertIsNone(d.parse_glibc("musl"))
        cmd = d.sniper_cmd("podman", Path("/g"), Path("/b"), "ce_kr", Path("/t"))
        self.assertEqual(cmd[:3], ["podman", "run", "--rm"])
        self.assertIn("/t:/src:ro", cmd)
        self.assertIn(d.SNIPER_IMAGE, cmd)
        self.assertIn("-DMETRO_GEN_DIR=/gen", cmd[-1])

    def test_commands(self):
        b = d.Bridge("deck@10.0.0.2", "/home/deck/dev", False, ["-p", "2222"])
        c = b.ssh_cmd("echo hi")
        self.assertEqual(c[0], "ssh")
        self.assertEqual(c[-2:], ["deck@10.0.0.2", "echo hi"])
        self.assertIn("BatchMode=yes", c)
        r = b.rsync_cmd(["/x/"], "/home/deck/dev/data/", True)
        self.assertEqual(r[:3], ["rsync", "-a", "--partial"])
        self.assertEqual(r[-1], "deck@10.0.0.2:/home/deck/dev/data/")
        r = b.rsync_cmd(["/home/deck/dev/game.out"], "/loc/", False)
        self.assertEqual(r[-2:], ["deck@10.0.0.2:/home/deck/dev/game.out", "/loc/"])
        loc = d.Bridge("x", "/r", True)
        self.assertEqual(loc.ssh_cmd("true"), ["sh", "-c", "true"])
        self.assertEqual(loc.rsync_cmd(["/a"], "/b", True)[-2:], ["/a", "/b"])

    def test_pair_refuses_wan_and_saves_profile(self):
        with tempfile.TemporaryDirectory() as t, mock.patch.object(d, "PROFILE", Path(t) / "p.json"):
            with self.assertRaises(SystemExit):
                d.main(["pair", "deck@8.8.8.8"])
            probe = ("uname=Linux 6.5\nos=SteamOS\nglibc=ldd (GNU libc) 2.39\nsdl2=1\nvulkan=1\n"
                     "gpu=AMD Custom GPU\nhome=/home/deck\n")
            fake = mock.Mock(returncode=0, stdout=probe, stderr="")
            with mock.patch.object(d.subprocess, "run", return_value=fake) as run:
                d.main(["pair", "deck@steamdeck.local"])
            self.assertEqual(run.call_args[0][0][0], "ssh")
            p = json.loads((Path(t) / "p.json").read_text())
            self.assertEqual((p["host"], p["glibc"], p["gpu"], p["remote"]),
                             ("deck@steamdeck.local", "2.39", "AMD Custom GPU", "/home/deck/emotionalsense-metro-dev"))

    def test_session(self):
        perf = ("perf[1]: vblank/s=60.0 switches/s=1 shown/s=59.5 present_ms=1\n"
                "perf[2]: vblank/s=30.0 shown/s=30.5 x\nperf[3]: shown/s=0.0\n")
        out = "boot\nvk error: device lost\nok\nFATAL: boom\n"
        s = d.build_session({"host": "h", "options": ["--fps", "60"], "start": "t0"}, out, perf, 3, None, "t1")
        self.assertEqual((s["fps_avg"], s["fps_min"], s["exit_code"], s["end"]), (45.0, 30.5, 3, "t1"))
        self.assertEqual(s["error_tail"], ["vk error: device lost", "FATAL: boom"])
        self.assertEqual(s["options"], ["--fps", "60"])
        s = d.build_session({}, "", "", None, None, None)
        self.assertIsNone(s["fps_avg"])

    def test_runner_starts_both_editions(self):
        with tempfile.TemporaryDirectory() as tmp:
            top = Path(tmp)
            (top / "bin").mkdir()
            (top / "data" / "editions" / "bs_kr").mkdir(parents=True)
            for n in ("libmetro_game_ce_kr.so", "libmetro_game_bs_kr.so"):
                (top / "bin" / n).touch()
            shell = top / "bin" / d.BIN
            shell.write_text('#!/bin/sh\necho "env=$SOS"\nfor a; do echo "$a"; done\n')
            (top / "next-run.env").write_text("export SOS=1\n")
            shell.chmod(0o755)
            (top / "run-dev.sh").write_text(d.RUNNER)
            (top / "next-run.args").write_text("-v")
            subprocess.run(["sh", str(top / "run-dev.sh")], check=True)
            out = (top / "game.out").read_text()
            self.assertIn("env=1\n", out)
            self.assertIn(f"ce={top}/bin/libmetro_game_ce_kr.so\x1f{top}/data\x1f{top}/data/ms", out)
            self.assertIn(f"bs={top}/bin/libmetro_game_bs_kr.so\x1f{top}/data/editions/bs_kr\x1f{top}/data/ms", out)
            self.assertTrue(out.endswith("--\n-v\n"))

    def test_runner_quotes_options(self):
        self.assertEqual(shlex.split(shlex.join(["--tex-pack", "a b.pack"])), ["--tex-pack", "a b.pack"])
        self.assertIn("next-run.args", d.RUNNER)
        self.assertIn("emotionalsense-metro-shell", d.RUNNER)   # r47: Linux plays through the shell, the game is a library beside it


if __name__ == "__main__":
    unittest.main()
