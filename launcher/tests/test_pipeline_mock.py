"""Mocked end-to-end Pipeline tests (no game files or external compilers required)."""

from __future__ import annotations

import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

LAUNCHER_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(LAUNCHER_DIR))

import metro_config  # noqa: E402
import metro_edition  # noqa: E402
import metro_pipeline  # noqa: E402
from test_cso_iso import build_sfo, build_synthetic_iso  # noqa: E402
from test_prxreloc import _make_synthetic_prx  # noqa: E402


class TestPipelineMocked(unittest.TestCase):
    def test_silent_command_reports_activity_and_can_be_cancelled(self):
        logs = []
        pipe = metro_pipeline.Pipeline(metro_pipeline.PipelineOptions(Path("unused")),
                                       log=logs.append, cancelled=lambda: len(logs) > 1)
        # The first log is the command. No output, not even a newline, follows it.
        with self.assertRaisesRegex(metro_pipeline.PipelineError, "cancelled"):
            pipe.run_cmd([sys.executable, "-c", "import time; time.sleep(4)"], quiet=True)

    def test_quiet_command_preserves_output_and_error_tail(self):
        logs = []
        pipe = metro_pipeline.Pipeline(metro_pipeline.PipelineOptions(Path("unused")), log=logs.append)
        self.assertEqual(pipe.run_cmd([sys.executable, "-c", "print('ok', end='')"], quiet=True), "ok")
        with self.assertRaisesRegex(metro_pipeline.PipelineError, r"command failed \(7\)"):
            pipe.run_cmd([sys.executable, "-c", "print('failure'); raise SystemExit(7)"], quiet=True)
        self.assertEqual(logs[-1], "failure")

    def test_pipeline_verify_extract_decrypt_recomp_compile_with_mocks(self):
        sfo_raw = build_sfo({"DISC_ID": "ULKS46190", "DISC_VERSION": "1.04", "TITLE": "CE MOCK"})
        iso_raw = build_synthetic_iso(sfo_raw, b"~PSP_ENCRYPTED_STUB")
        raw_elf = _make_synthetic_prx([0x00000000], [0x00000010], 0x00010000, [])
        raw_sha = hashlib.sha256(raw_elf).hexdigest()

        orig = metro_edition.EDITIONS["ce_kr"]
        metro_edition.EDITIONS["ce_kr"] = metro_edition.Edition(
            orig.key, orig.disc_id, orig.disc_version, orig.app_ver, raw_sha, orig.title, orig.supported
        )
        try:
            with tempfile.TemporaryDirectory() as td:
                root = Path(td)
                iso_path = root / "ce_mock.iso"
                iso_path.write_bytes(iso_raw)
                data_dir = root / "data"

                fake_pspdecrypt = root / "pspdecrypt"
                fake_pspdecrypt.write_text("#!/bin/sh\nexit 0\n")
                fake_pspdecrypt.chmod(0o755)
                fake_recomp = root / "allegrexrecomp"
                fake_recomp.write_text("#!/bin/sh\nexit 0\n")
                fake_recomp.chmod(0o755)

                opts = metro_pipeline.PipelineOptions(
                    iso=iso_path,
                    data_dir=data_dir,
                    edition="ce_kr",
                    pspdecrypt=fake_pspdecrypt,
                    allegrexrecomp=fake_recomp,
                )
                progress = []
                old_exe = data_dir / "game" / metro_config.GAME_BIN      # an older build's executable (Windows before the shell)
                old_exe.parent.mkdir(parents=True, exist_ok=True)
                old_exe.write_bytes(b"old")
                pipe = metro_pipeline.Pipeline(opts, log=lambda _m: None, progress=lambda f, _: progress.append(f))
                commands: list[list[str]] = []

                def fake_run_cmd(cmd, cwd=None, env=None, quiet=False):
                    s = [str(c) for c in cmd]
                    commands.append(s)
                    if s[0] == str(fake_pspdecrypt):
                        Path(s[3]).write_bytes(raw_elf)
                    elif s[0] == str(fake_recomp) and s[1] == "emit":
                        out_dir = Path(s[3])
                        (out_dir / "metro_funcs_000.c").write_text("/* 00000000  nop */\nvoid fn(void){}\n")
                        (out_dir / "metro_register.c").write_text("void psp_recomp_register(void){}\n")
                        return "2 files generated."
                    elif s[0] == "cmake" and "--build" in s:
                        built = pipe.game_build / "game" / (pipe.game_exe.name if metro_config.on_shell() else metro_config.GAME_BIN)
                        if metro_config.on_shell():
                            sh = pipe.game_build / "shell" / metro_config.SHELL_BIN
                            sh.parent.mkdir(parents=True, exist_ok=True)
                            sh.write_bytes(b"sh")
                        built.parent.mkdir(parents=True, exist_ok=True)
                        built.write_bytes(b"\x7fELFmockbin")
                        built.chmod(0o755)
                    return ""

                pipe.run_cmd = fake_run_cmd  # type: ignore[method-assign]
                exe = pipe.run()

                self.assertEqual(progress, sorted(progress))
                self.assertTrue(any(5 / 7 < f < 6 / 7 for f in progress), "no progress during recomp")
                self.assertTrue(exe.is_file())
                self.assertEqual(old_exe.exists(), exe.name == metro_config.GAME_BIN)    # replaced by the library, not left beside it
                self.assertTrue((data_dir / "disc" / "PSP_GAME" / "PARAM.SFO").is_file())
                self.assertTrue((data_dir / "disc_lba.txt").is_file())
                self.assertTrue((data_dir / "module" / "eboot.elf").is_file())
                self.assertTrue((data_dir / "gen" / "metro_funcs_000.c").is_file())
                self.assertTrue(pipe.is_prepared())

                meta = json.loads((data_dir / "prepared.json").read_text(encoding="utf-8"))
                self.assertEqual(meta["edition"], "ce_kr")
                self.assertEqual(meta["eboot_sha256"], raw_sha)
        finally:
            metro_edition.EDITIONS["ce_kr"] = orig


if __name__ == "__main__":
    unittest.main()
