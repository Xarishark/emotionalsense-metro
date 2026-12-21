"""The kit manifest and the names the launcher and the packaging scripts share."""
import re
import sys
import unittest
from pathlib import Path

LAUNCHER_DIR = Path(__file__).resolve().parent.parent
ROOT = LAUNCHER_DIR.parent
sys.path.insert(0, str(LAUNCHER_DIR))
sys.path.insert(0, str(ROOT / "scripts"))

import metro_config  # noqa: E402
import metro_env  # noqa: E402
import make_kit  # noqa: E402
import make_manifest  # noqa: E402


class KitManifest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = make_manifest.build_manifest()

    def test_the_two_editions_have_their_wraps(self):
        for key in ("ce_kr", "bs_kr"):
            self.assertIn(key, self.m["editions"])
            text = (ROOT / "game" / "editions" / f"{key}.h").read_text(encoding="utf-8")
            want = re.findall(r"^#define METRO_FN_\w+\s+([0-9A-Fa-f]{8})", text, re.M)
            self.assertEqual(len(self.m["editions"][key]["wrap"]), len(want))

    def test_sources_and_shell_are_in_the_kit(self):
        self.assertIn("shell/main.c", self.m["shell_sources"])
        self.assertIn("game/host.c", self.m["game_sources"])
        self.assertIn("psprecomp/src/log.c", self.m["runtime_sources"])
        self.assertIn("psprecomp/tools/allegrexrecomp/main.c", self.m["recompiler_sources"])
        self.assertEqual(self.m["generated_glob"], "metro_*.c")
        for dest, src in self.m["embedded"]:
            self.assertTrue((ROOT / src).is_file(), src)
            self.assertTrue(dest.startswith("game/"), dest)

    def test_the_game_name_matches_the_launcher(self):
        self.assertEqual(make_kit.GAME_EXE, "EmotionalSense-Metro-game")
        self.assertEqual(metro_config.GAME_BIN,
                         "EmotionalSense-Metro-game.exe" if sys.platform.startswith("win")
                         else "EmotionalSense-Metro-game")
        self.assertEqual(make_kit.SHELL_EXE, metro_env.shell_name("linux"))
        self.assertEqual(make_kit.SHELL_EXE + ".exe", metro_env.shell_name("win32"))
        for system, platform in (("linux", "linux"), ("windows", "win32")):
            self.assertEqual(make_kit.LIB_FORMAT[system] % "bs_kr", metro_env.game_lib_name("bs_kr", platform))

    def test_the_link_roles_have_a_place_in_the_target(self):
        for role in self.m["link_roles"]:
            self.assertIn(role, ("m", "sdl2", "vulkan", "avcodec", "avutil", "swresample", "threads", "dl"))
        for role in self.m["shell_link_roles"]:
            self.assertIn(role, self.m["link_roles"])


if __name__ == "__main__":
    unittest.main()
