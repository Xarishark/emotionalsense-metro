import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import build_launcher
import make_manifest
import release_guard


class ReleaseVersion(unittest.TestCase):
    def test_candidate_keeps_its_suffix_and_follows_candidates(self):
        with mock.patch.dict(os.environ, {"METRO_VERSION": "v0.1.0-rc4"}):
            self.assertEqual(build_launcher.project_version(), "0.1.0-rc4")
            self.assertEqual(make_manifest.version(), "0.1.0-rc4")
            self.assertIn("|latest-all|", build_launcher.update_info("linux-x86_64"))
        for name in ("linux-x86_64.AppImage", "windows-x86_64.zip", "android-arm64.apk"):
            self.assertTrue(release_guard.PACKAGE_NAME.match("EmotionalSense-Metro-0.1.0-rc4-" + name), name)

    def test_final_follows_final_releases_only(self):
        with mock.patch.dict(os.environ, {"METRO_VERSION": "v0.1.0"}):
            self.assertIn("|latest|", build_launcher.update_info("linux-x86_64"))


if __name__ == "__main__":
    unittest.main()
