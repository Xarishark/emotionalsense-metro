"""Crash and Vulkan report helpers of the launcher (no display)."""

from __future__ import annotations

import os
import sys
import tempfile
import time
import unittest
from pathlib import Path
from urllib.parse import parse_qs, urlparse

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import metro_launcher as ml  # noqa: E402

REPORT = ("EmotionalSense-Metro crash report\nkind: crash\ndetail: SIGSEGV\nedition: bs_kr\ndisc: ULKS46189\n"
          "version: 0.1.0\nos: Linux 7 x86_64 in {home}/x\nrenderer: vulkan, internal scale 1\ngpu: g\noptions: RENDERER=vulkan\n\n"
          "[guest]\nversion: not-header\n")


class TestCrashReport(unittest.TestCase):
    def test_summary_and_issue_url(self):
        with tempfile.TemporaryDirectory() as td:
            ed = Path(td)
            self.assertEqual(ml.crash_reports(ed), [])
            (ed / "crashes").mkdir()
            p = ed / "crashes" / "crash-2026-12-13-1.txt"
            p.write_text(REPORT.format(home=Path.home()))
            (ed / "crashes" / "other.txt").write_text("")
            self.assertEqual(ml.crash_reports(ed), [p])
            i = ml.crash_summary(p)
            self.assertEqual((i["kind"], i["edition"], i["disc"], i["version"]), ("crash", "bs_kr", "ULKS46189", "0.1.0"))
            self.assertNotIn(str(Path.home()), i["os"])
            u = urlparse(ml.issue_url(p))
            q = parse_qs(u.query)
            self.assertTrue(ml.issue_url(p).startswith(ml.ISSUES_URL + "?template=crash.yml"))
            self.assertIn("bs_kr", q["title"][0])
            self.assertIn("Edition: bs_kr (ULKS46189)", q["summary"][0])
            self.assertIn("RENDERER=vulkan", q["summary"][0])

    def test_renderer_report(self):
        with tempfile.TemporaryDirectory() as td:
            ed = Path(td)
            self.assertIsNone(ml.renderer_report(ed))
            (ed / "logs").mkdir()
            p = ed / "logs" / "renderer.log"
            p.write_text("EmotionalSense-Metro renderer report\nedition: ce_kr (ULKS46190)\nversion: 0.1.0\nresult: software-fallback\n")
            self.assertEqual(ml.renderer_report(ed, 0.0), (p, "software-fallback"))
            self.assertIsNone(ml.renderer_report(ed, time.time() + 100))          # from an earlier run
            p.write_text("result: vulkan\n")
            self.assertIsNone(ml.renderer_report(ed))
            p.write_text("edition: ce_kr (ULKS46190)\nversion: 0.1.0\nresult: failed\n")
            q = parse_qs(urlparse(ml.renderer_issue_url(p, "failed")).query)
            self.assertIn("did not start", q["title"][0])
            self.assertIn("Edition: ce_kr", q["body"][0])


if __name__ == "__main__":
    unittest.main()
