import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import metro_config  # noqa: E402
import metro_keymap as km  # noqa: E402


class Keymap(unittest.TestCase):
    def test_swap_reserved_and_round_trip(self):
        m = km.parse("")
        self.assertEqual(km.set_key(m, "cross", "x"), km.OK)
        self.assertEqual(km.serialize(m), "cross=x,circle=z")
        self.assertEqual(km.set_key(m, "cross", "F11"), km.RESERVED_KEY)
        self.assertEqual(km.set_key(m, "cross", "none"), km.UNKNOWN)
        for key in ("=", "\\", '"', "\u00e7"):
            self.assertEqual(km.normalize("l=" + key), "l=" + key)
        self.assertEqual(km.normalize("junk,cross=z,l=Escape"), "")

    def test_capture_names(self):
        for keysym, char, name in (("Return", "\r", "Return"), ("Up", "", "Up"), ("A", "A", "a"), ("dead_acute", "", "'"), ("ccedilla", "\u00e7", "\u00e7")):
            self.assertEqual(km.from_tk(keysym, char), name)
        self.assertIsNone(km.from_tk("dead_circumflex", ""))

    def test_config_keeps_the_map(self):
        with tempfile.TemporaryDirectory() as d:
            cfg = metro_config.load_config(Path(d))
            cfg["keymap"] = "l=\u00e7,cross=x,circle=z"
            metro_config.save_config(Path(d), cfg)
            self.assertEqual(metro_config.load_config(Path(d))["keymap"], "cross=x,circle=z,l=\u00e7")


if __name__ == "__main__":
    unittest.main()
