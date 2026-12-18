"""Static checks between the Android launcher (Kotlin tables, Android-only texts, theme colours) and the Python
launcher tables they port. Run: python3 -m unittest discover -s launcher/tests"""
import json
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "launcher"))
import metro_config  # noqa: E402
import metro_edition  # noqa: E402

APP = ROOT / "android/app/src/main/java/com/burnermanx/emotionalsense/metro"
KT = (APP / "MetroConfig.kt").read_text()


def kotlin_defaults():
    body = KT.split("val CONFIG_DEFAULTS", 1)[1].split("\n    )", 1)[0]
    out = {}
    for key, val in re.findall(r'"(\w+)" to ("[^"]*"|\d+|true|false)', body):
        if val.startswith('"'):
            out[key] = val[1:-1]
        elif val in ("true", "false"):
            out[key] = val == "true"
        else:
            out[key] = int(val)
    return out


def kotlin_list(name):
    m = re.search(rf"val {name} = listOf\((.*?)\)", KT, re.S)
    if not m:
        return None
    vals = re.findall(r'"([^"]*)"', m.group(1))
    if vals:
        return vals
    return [str(v) for v in range(0, 9)] if "(0..8)" in m.group(1) else []


class AndroidConfig(unittest.TestCase):
    def test_defaults_match_python(self):
        self.assertEqual(kotlin_defaults(), metro_config.CONFIG_DEFAULTS)

    def test_value_tables_match_python(self):
        for kotlin, py in (
            ("RENDERER_VALUES", metro_config.RENDERER_VALUES),
            ("FULLSCREEN_VALUES", metro_config.FULLSCREEN_VALUES),
            ("RESPECT_VALUES", metro_config.RESPECT_VALUES),
            ("UNLOCK_VALUES", metro_config.UNLOCK_VALUES),
            ("BUTTONS_VALUES", metro_config.BUTTONS_VALUES),
            ("CONFIRM_VALUES", metro_config.CONFIRM_VALUES),
            ("HIGH_FPS_VALUES", metro_config.HIGH_FPS_VALUES),
            ("TEX_PACK_VALUES", metro_config.TEX_PACK_VALUES),
            ("TEX_FILTER_VALUES", metro_config.TEX_FILTER_VALUES),
            ("TEX_MODEL_VALUES", metro_config.TEX_MODEL_VALUES),
            ("THEME_VALUES", metro_config.THEME_VALUES),
            ("LANGUAGE_VALUES", metro_config.LANGUAGE_VALUES),
            ("AUDIO_BUF_VALUES", metro_config.AUDIO_BUF_VALUES),
        ):
            self.assertEqual(tuple(kotlin_list(kotlin) or ()), tuple(py), kotlin)

    def test_edition_only_matches_python(self):
        m = re.search(r"val EDITION_ONLY: Map<String, String> = mapOf\((.*?)\)", KT)
        got = dict(re.findall(r'"(\w+)" to "(\w+)"', m.group(1)))
        self.assertEqual(got, dict(metro_edition.EDITION_ONLY))

    def test_audio_offset_range(self):
        m = re.search(r"const val AUDIO_OFFSET_MIN = (-?\d+)", KT)
        n = re.search(r"const val AUDIO_OFFSET_MAX = (-?\d+)", KT)
        self.assertEqual((int(m.group(1)), int(n.group(1))), metro_config.AUDIO_OFFSET_RANGE)

    def test_video_offset_range(self):
        m = re.search(r"const val VIDEO_OFFSET_MIN = (-?\d+)", KT)
        n = re.search(r"const val VIDEO_OFFSET_MAX = (-?\d+)", KT)
        self.assertEqual((int(m.group(1)), int(n.group(1))), metro_config.VIDEO_OFFSET_RANGE)

    def test_ui_tabs_only_known_keys(self):
        body = KT.split("val UI_TABS", 1)[1].split("\n    )", 1)[0]
        keys = []
        for _, vals in re.findall(r'"(\w+)" to listOf\(([^)]*)\)', body):
            keys += re.findall(r'"(\w+)"', vals)
        self.assertIn("renderer", keys)
        self.assertIn("theme", keys)
        known = set(metro_config.CONFIG_DEFAULTS) | {
            "touch_mode", "touch_layout", "touch_haptics", "export_logs", "calibrate_av",
        }
        self.assertEqual(set(keys) - known, set())

    def test_android_locales_have_the_same_keys(self):
        base_dir = ROOT / "android/app/src/main/assets/android-locales"
        base = set(json.loads((base_dir / "en.json").read_text()))
        self.assertGreater(len(base), 20)
        for lg in ("pt-BR", "es", "ja", "ko"):
            self.assertEqual(set(json.loads((base_dir / f"{lg}.json").read_text())), base, lg)

    def test_android_kotlin_txt_keys_exist(self):
        pc_keys = set(json.loads((ROOT / "launcher/locales/en.json").read_text()))
        android_keys = set(json.loads((ROOT / "android/app/src/main/assets/android-locales/en.json").read_text()))
        all_keys = pc_keys | android_keys

        missing = []
        for kt_path in sorted(APP.glob("*.kt")):
            src = kt_path.read_text()
            for m in re.finditer(r'Txt\.(?:s|has|wrapKey)\("([^"]+)"', src):
                key = m.group(1)
                if "$" not in key and key not in all_keys:
                    missing.append((kt_path.name, key))
        self.assertEqual(missing, [])

        body = KT.split("val UI_TABS", 1)[1].split("\n    )", 1)[0]
        tabs = re.findall(r'"(\w+)" to listOf\(', body)
        self.assertGreater(len(tabs), 0)
        for tab in tabs:
            self.assertIn(f"options.tab.{tab}", all_keys)


class AndroidTheme(unittest.TestCase):
    def test_theme_colours_match_python(self):
        import metro_theme  # noqa: E402 (needs Pillow, already a test dependency)
        src = (APP / "MetroTheme.kt").read_text()
        for name, py in (("LIGHT", metro_theme.LIGHT), ("DARK", metro_theme.DARK)):
            body = src.split(f"val {name} = MetroTheme(", 1)[1].split("\n    )", 1)[0]
            got = {}
            for field, r, g, b in re.findall(r"(\w+) = rgb\((\d+), (\d+), (\d+)\)", body):
                got[field] = (int(r), int(g), int(b))
            self.assertEqual(got.get("text"), py.text, name)
            self.assertEqual(got.get("dim"), py.dim, name)
            self.assertEqual(got.get("onBand"), py.on_band, name)
            self.assertEqual(got.get("accent"), py.accent, name)
            self.assertEqual(got.get("accent2"), py.accent2, name)
            self.assertEqual(got.get("ok"), py.ok, name)
            self.assertEqual(got.get("err"), py.err, name)
            self.assertEqual(got.get("barBg"), py.bar_bg, name)
            self.assertEqual(got.get("barA"), py.bar_a, name)
            self.assertEqual(got.get("barB"), py.bar_b, name)
            self.assertEqual(got.get("chip"), py.chip, name)
            self.assertEqual(got.get("chipEdge"), py.chip_edge, name)
            self.assertEqual(got.get("titleA"), py.title_a, name)
            self.assertEqual(got.get("titleB"), py.title_b, name)
            self.assertIn(f"shadow = {'true' if py.shadow else 'false'}", body, name)
            sl = re.search(r"slant = ([\d.]+)f", body)
            self.assertEqual(float(sl.group(1)), float(py.slant), name)


if __name__ == "__main__":
    unittest.main()
