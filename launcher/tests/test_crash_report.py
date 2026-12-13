"""Crash and Vulkan report helpers of the launcher (no display)."""

from __future__ import annotations

import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock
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


class TestDialog(unittest.TestCase):
    def run_dialog(self, platform, tools, rc=0, **kw):
        """report_dialog with a fake system: which tools exist, and the return code of the one that runs."""
        calls = []
        run = lambda cmd, check: calls.append(cmd) or subprocess.CompletedProcess(cmd, rc)  # noqa: E731
        tk = lambda t, m: calls.append(["tk", t]) or kw.get("tk", True)  # noqa: E731
        ans = ml.report_dialog("T", "text", "yn", platform=platform, which=lambda n: n if n in tools else None, run=run, tk_ask=tk)
        return ans, calls

    def test_backend_per_platform_and_tool(self):
        ans, c = self.run_dialog("linux", {"zenity", "kdialog"})
        self.assertEqual((ans, c[0][0]), (True, "zenity"))
        ans, c = self.run_dialog("linux", {"zenity"}, rc=1)
        self.assertFalse(ans)                                                     # "Close"
        ans, c = self.run_dialog("linux", {"kdialog"})
        self.assertEqual(c[0][0], "kdialog")
        ans, c = self.run_dialog("linux", set(), tk=False)
        self.assertEqual((ans, c), (False, [["tk", "T"]]))
        with mock.patch.dict(sys.modules, {"ctypes": mock.Mock()}) as _:
            import ctypes
            ctypes.windll.user32.MessageBoxW.return_value = 6
            self.assertTrue(ml.report_dialog("T", "x", "yn", platform="win32"))
            ctypes.windll.user32.MessageBoxW.return_value = 7
            self.assertFalse(ml.report_dialog("T", "x", "yn", platform="win32"))

    def test_only_a_new_crash_or_a_vulkan_report_opens_one(self):
        with tempfile.TemporaryDirectory() as td:
            ed = Path(td)
            (ed / "crashes").mkdir()
            rep = ed / "crashes" / "crash-a.txt"
            rep.write_text("kind: hang\n")
            shown, opened = [], []
            dlg = lambda t, b, y: shown.append((t, b)) or True  # noqa: E731
            go = lambda code, before: ml.report_dialogs(ed, code, before, 0.0, dialog=dlg, opener=opened.append)  # noqa: E731
            self.assertEqual(go(0, set()), 0)                                     # a freeze, game ended normally
            self.assertEqual(go(1, {rep}), 0)                                     # from before the run
            self.assertEqual(go(1, set()), 1)
            self.assertEqual(opened, [ed / "crashes"])                            # "Open folder" was picked
            self.assertIn("crash-a.txt", shown[0][1])
            self.assertIn("emotionalsense-metro/issues\n", shown[0][1] + "\n")
            (ed / "logs").mkdir()
            (ed / "logs" / "renderer.log").write_text("version: 0.1.0\nresult: failed\n")
            self.assertEqual(go(1, {rep}), 1)                                     # Vulkan only
            self.assertEqual(go(1, set()), 2)                                     # crash, then Vulkan
            for lang in ("en", "pt-BR", "es", "ja", "ko"):
                import metro_i18n
                metro_i18n.set_language(lang)
                go(1, set())
            metro_i18n.set_language("en")


if __name__ == "__main__":
    unittest.main()
