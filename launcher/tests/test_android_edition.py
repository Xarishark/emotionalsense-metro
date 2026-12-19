"""The Android app has no JVM test setup: this checks that Edition.kt (the port of metro_edition.py) and the kit
script agree with the Python tables, so a new edition cannot be added on one side only.
Run: python3 -m unittest discover -s launcher/tests"""
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import metro_edition  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
KT = (ROOT / "android/app/src/main/java/com/burnermanx/emotionalsense/metro/Edition.kt").read_text()


class AndroidEdition(unittest.TestCase):
    def test_table_matches_python(self):
        rows = re.findall(
            r'Ed\("(\w+)", "(\w+)", "([\d.]+)", "([^"]*)", "([0-9a-f]{64})",\s*"([^"]+)",\s*(\d+)L, "([0-9a-f]{64})"\)', KT)
        got = {r[0]: (r[1], r[2], r[3], r[4], r[5], int(r[6]), r[7]) for r in rows}
        want = {e.key: (e.disc_id, e.disc_version, e.app_ver, e.sha256, e.title, e.iso_size, e.iso_sha256)
                for e in metro_edition.EDITIONS.values() if e.supported}
        self.assertEqual(got, want)

    def test_default_matches_python(self):
        m = re.search(r'const val DEFAULT = "(\w+)"', KT)
        self.assertIsNotNone(m)
        self.assertEqual(m.group(1), metro_edition.DEFAULT)

    def test_kit_script_builds_every_supported_edition(self):
        sh = (ROOT / "scripts/android_build_deps.sh").read_text()
        m = re.search(r'ALL_EDITIONS="([^"]+)"', sh)
        self.assertIsNotNone(m)
        self.assertEqual(sorted(m.group(1).split()), sorted(metro_edition.EDITIONS))

    def test_kit_script_uses_metro_edition_macros(self):
        sh = (ROOT / "scripts/android_build_deps.sh").read_text()
        self.assertIn("METRO_EDITION_HEADER", sh)
        self.assertIn("METRO_FN_", sh)
        self.assertIn("libmetro_prxreloc.so", sh)


if __name__ == "__main__":
    unittest.main()
