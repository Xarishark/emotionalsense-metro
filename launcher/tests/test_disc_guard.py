"""The disc image is checked before anything is written: names, size and SHA-256, and the marker of what was
extracted. Synthetic images only; the reference table is injected here (the launchers have no switch for it)."""

from __future__ import annotations

import dataclasses
import hashlib
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import metro_config  # noqa: E402
import metro_edition  # noqa: E402
import metro_pipeline  # noqa: E402
from test_cso_iso import build_cso, build_sfo, build_synthetic_iso  # noqa: E402
from test_prxreloc import _make_synthetic_prx  # noqa: E402

SFO = build_sfo({"DISC_ID": "ULKS46190", "DISC_VERSION": "1.04", "TITLE": "CE MOCK"})
ISO = build_synthetic_iso(SFO, b"eboot one")


def reference(iso: bytes, **over):
    ref = dataclasses.replace(metro_edition.EDITIONS["ce_kr"], iso_size=len(iso),
                              iso_sha256=hashlib.sha256(iso).hexdigest(), **over)
    return mock.patch.dict(metro_edition.EDITIONS, {"ce_kr": ref})


def snapshot(root: Path) -> dict:
    return {str(p.relative_to(root)): p.read_bytes() if p.is_file() else None for p in sorted(root.rglob("*"))}


class DiscGuard(unittest.TestCase):
    def setUp(self):
        td = tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        self.root = Path(td.name)
        self.data = self.root / "data"

    def pipeline(self, image: bytes, name: str = "disc.iso", **over) -> metro_pipeline.Pipeline:
        path = self.root / name
        path.write_bytes(image)
        opts = metro_pipeline.PipelineOptions(iso=path, data_dir=self.data, edition="ce_kr", **over)
        return metro_pipeline.Pipeline(opts, log=lambda _m: None)

    def test_retail_editions_have_a_reference(self):
        for e in metro_edition.EDITIONS.values():
            self.assertGreater(e.iso_size, 0, e.key)
            self.assertRegex(e.iso_sha256, "^[0-9a-f]{64}$", e.key)

    def test_iso_and_cso_hash_the_same_stream(self):
        with reference(ISO):
            for name, image in (("disc.iso", ISO), ("disc.cso", build_cso(ISO))):
                p = self.pipeline(image, name)
                p.step_verify()
                self.assertEqual(p.iso_sha256, hashlib.sha256(ISO).hexdigest(), name)

    def test_a_refused_image_leaves_the_data_folder_as_it_was(self):
        with reference(ISO):
            self.pipeline(ISO).step_extract()
            (self.data / "prepared.json").write_text("{}")
            metro_config.mark_prepared(self.data, "ce_kr")
            before = snapshot(self.data)
            same_size = build_synthetic_iso(SFO, b"eboot two")
            for bad in (same_size, ISO + bytes(2048), ISO[:-2048]):
                for force in (False, True):
                    pipe = self.pipeline(bad, force=force)
                    pipe.step_check = lambda: None      # the build tools are not what is tested
                    with self.assertRaisesRegex(metro_pipeline.PipelineError, "SHA-256"):
                        pipe.run()
                    self.assertEqual(snapshot(self.data), before)

    def test_cancel_while_hashing(self):
        pipe = self.pipeline(ISO)
        pipe.cancelled = lambda: True
        with reference(ISO), self.assertRaisesRegex(metro_pipeline.PipelineError, "cancelled"):
            pipe.step_extract()
        self.assertFalse(self.data.exists())

    def test_another_image_replaces_the_disc_without_following_links(self):
        other = build_synthetic_iso(SFO, b"eboot two")     # same size as ISO
        eboot = self.data / "disc/PSP_GAME/SYSDIR/EBOOT.BIN"
        with reference(ISO):
            self.pipeline(ISO).step_extract()
        outside = self.root / "outside"
        outside.mkdir()
        (outside / "keep").write_text("keep")
        (self.data / "disc/link").symlink_to(outside, target_is_directory=True)
        (self.data / "disc/stale").write_text("from a bad dump")
        (self.data / "ms/save").write_text("save")
        with reference(other):
            self.pipeline(other).step_extract()
        self.assertEqual(eboot.read_bytes(), b"eboot two")
        self.assertFalse((self.data / "disc/stale").exists())
        self.assertFalse((self.data / "disc/link").is_symlink())
        self.assertEqual((outside / "keep").read_text(), "keep")
        self.assertEqual((self.data / "ms/save").read_text(), "save")

    def test_a_linked_disc_folder_is_unlinked_not_emptied(self):
        elsewhere = self.root / "elsewhere"
        elsewhere.mkdir()
        (elsewhere / "keep").write_text("keep")
        self.data.mkdir()
        (self.data / "disc").symlink_to(elsewhere, target_is_directory=True)
        with reference(ISO):
            self.pipeline(ISO).step_extract()
        self.assertFalse((self.data / "disc").is_symlink())
        self.assertEqual(sorted(p.name for p in elsewhere.iterdir()), ["keep"])

    def test_names_that_leave_the_disc_folder_are_refused(self):
        for name in (b"..", b".", b";1", b"...", b"../x", b"..\\x", b"/etc", b"C:x", b"a\nb"):
            image = bytearray(ISO)
            # the record of PARAM.SFO's neighbour: rename EBOOT.BIN in SYSDIR
            sysdir = 20 * 2048
            first = image[sysdir]
            rec = sysdir + first
            image[rec + 32] = len(name)
            image[rec + 33:rec + 33 + len(name)] = name
            image[rec] = max(image[rec], 33 + len(name))
            path = self.root / "bad.iso"
            path.write_bytes(bytes(image))
            with metro_pipeline.Iso9660(path) as iso:
                with self.assertRaisesRegex(metro_pipeline.PipelineError, "unsafe", msg=repr(name)):
                    iso.walk()

    def test_a_truncated_module_is_rebuilt(self):
        raw = _make_synthetic_prx([0x00000000], [0x00000010], 0x00010000, [])
        ref = dataclasses.replace(metro_edition.EDITIONS["ce_kr"], sha256=hashlib.sha256(raw).hexdigest())
        eboot = self.data / "disc/PSP_GAME/SYSDIR/EBOOT.BIN"
        eboot.parent.mkdir(parents=True)
        eboot.write_bytes(b"~PSP")
        tool = self.root / "pspdecrypt"
        tool.write_text("")
        pipe = self.pipeline(ISO, pspdecrypt=tool)
        calls = []
        pipe.run_cmd = lambda cmd, **_kw: (calls.append(cmd), Path(cmd[3]).write_bytes(raw))
        with mock.patch.dict(metro_edition.EDITIONS, {"ce_kr": ref}):
            pipe.step_decrypt()
            good = pipe.elf.read_bytes()
            pipe.elf.write_bytes(good[:10])         # truncated by an older version
            pipe.step_decrypt()
            self.assertEqual((pipe.elf.read_bytes(), len(calls)), (good, 1))
            pipe.raw_elf.write_bytes(raw[:10])      # the decrypted file itself
            pipe.step_decrypt()
        self.assertEqual((pipe.raw_elf.read_bytes(), pipe.elf.read_bytes(), len(calls)), (raw, good, 2))

    def test_config_is_replaced_whole(self):
        metro_config.save_config(self.data, dict(metro_config.CONFIG_DEFAULTS))
        with mock.patch("os.replace", side_effect=OSError("killed")):
            with self.assertRaises(OSError):
                metro_config.save_config(self.data, dict(metro_config.CONFIG_DEFAULTS, verbose=True))
        self.assertFalse(metro_config.load_config(self.data)["verbose"])
        self.assertEqual([p.name for p in self.data.iterdir()], ["launcher.json"])


if __name__ == "__main__":
    unittest.main()
