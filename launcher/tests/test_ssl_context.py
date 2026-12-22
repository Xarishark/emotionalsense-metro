import sys
import types
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import metro_texdl


class SslContext(unittest.TestCase):
    def test_certifi_is_added_on_windows_only_among_non_linux(self):
        for platform, loaded in (("win32", ["ca.pem"]), ("darwin", [])):
            ctx = mock.Mock()
            with mock.patch.object(sys, "platform", platform), \
                    mock.patch.object(metro_texdl.ssl, "create_default_context", return_value=ctx), \
                    mock.patch.dict(sys.modules, {"certifi": types.SimpleNamespace(where=lambda: "ca.pem")}):
                self.assertIs(metro_texdl.ssl_context(), ctx)
            self.assertEqual([c.kwargs["cafile"] for c in ctx.load_verify_locations.call_args_list], loaded, platform)


if __name__ == "__main__":
    unittest.main()
