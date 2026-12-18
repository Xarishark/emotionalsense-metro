import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import metro_icon  # noqa: E402


class TestMetroIcon(unittest.TestCase):
    def test_render_and_write_all(self):
        img = metro_icon.render(256)
        self.assertEqual(img.size, (256, 256))
        self.assertEqual(img.mode, "RGBA")
        self.assertIsNotNone(img.getbbox())

        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            metro_icon.write_all(out)
            for n in metro_icon.SIZES:
                self.assertTrue((out / f"icon-{n}.png").is_file())
            ico = out / "icon.ico"
            self.assertTrue(ico.is_file())
            self.assertGreater(ico.stat().st_size, 0)


if __name__ == "__main__":
    unittest.main()
