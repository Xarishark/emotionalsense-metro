"""Tests for ISO9660 reader, PARAM.SFO parser, CSO (deflate) and ZSO (LZ4)."""

from __future__ import annotations

import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

LAUNCHER_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(LAUNCHER_DIR))

import metro_cso  # noqa: E402
import metro_pipeline  # noqa: E402

SECTOR = 2048


def build_sfo(entries: dict[str, str | int]) -> bytes:
    keys = sorted(entries.keys())
    key_blob = bytearray()
    data_blob = bytearray()
    index = bytearray()
    for k in keys:
        ko = len(key_blob)
        key_blob += k.encode("utf-8") + b"\0"
        v = entries[k]
        do = len(data_blob)
        if isinstance(v, int):
            fmt = 0x0404
            raw = struct.pack("<I", v)
            ln = mx = 4
        else:
            fmt = 0x0204
            raw = v.encode("utf-8") + b"\0"
            ln = len(raw)
            mx = (ln + 3) & ~3
            raw = raw.ljust(mx, b"\0")
        data_blob += raw
        index += struct.pack("<HHIII", ko, fmt, ln, mx, do)
    key_off = 20 + len(index)
    while len(key_blob) % 4:
        key_blob.append(0)
    data_off = key_off + len(key_blob)
    hdr = struct.pack("<4sIIII", b"\x00PSF", 0x00000101, key_off, data_off, len(keys))
    return hdr + bytes(index) + bytes(key_blob) + bytes(data_blob)


def _dir_rec(name: bytes, lba: int, size: int, is_dir: bool) -> bytes:
    rec = bytearray(33 + len(name))
    if len(rec) % 2:
        rec.append(0)
    rec[0] = len(rec)
    struct.pack_into("<I", rec, 2, lba)
    struct.pack_into(">I", rec, 6, lba)
    struct.pack_into("<I", rec, 10, size)
    struct.pack_into(">I", rec, 14, size)
    rec[25] = 2 if is_dir else 0
    rec[32] = len(name)
    rec[33:33 + len(name)] = name
    return bytes(rec)


def build_synthetic_iso(sfo_bytes: bytes, eboot_bytes: bytes) -> bytes:
    # Sector layout:
    # 16: PVD
    # 18: root dir -> PSP_GAME (lba 19)
    # 19: PSP_GAME dir -> PARAM.SFO (lba 21), SYSDIR (lba 20)
    # 20: SYSDIR dir -> EBOOT.BIN (lba 22)
    # 21: PARAM.SFO
    # 22: EBOOT.BIN
    img = bytearray(24 * SECTOR)
    pvd = bytearray(SECTOR)
    pvd[0] = 1
    pvd[1:6] = b"CD001"
    root_rec = _dir_rec(b"\x00", 18, SECTOR, True)
    pvd[156:156 + len(root_rec)] = root_rec
    img[16 * SECTOR:17 * SECTOR] = pvd

    root_dir = _dir_rec(b"\x00", 18, SECTOR, True) + _dir_rec(b"PSP_GAME", 19, SECTOR, True)
    img[18 * SECTOR:18 * SECTOR + len(root_dir)] = root_dir

    psp_game = (
        _dir_rec(b"\x00", 19, SECTOR, True)
        + _dir_rec(b"PARAM.SFO;1", 21, len(sfo_bytes), False)
        + _dir_rec(b"SYSDIR", 20, SECTOR, True)
    )
    img[19 * SECTOR:19 * SECTOR + len(psp_game)] = psp_game

    sysdir = _dir_rec(b"\x00", 20, SECTOR, True) + _dir_rec(b"EBOOT.BIN;1", 22, len(eboot_bytes), False)
    img[20 * SECTOR:20 * SECTOR + len(sysdir)] = sysdir

    img[21 * SECTOR:21 * SECTOR + len(sfo_bytes)] = sfo_bytes
    img[22 * SECTOR:22 * SECTOR + len(eboot_bytes)] = eboot_bytes
    return bytes(img)


def build_cso(iso_bytes: bytes, bsize: int = 2048) -> bytes:
    nblocks = (len(iso_bytes) + bsize - 1) // bsize
    index_off = 24
    data_off = index_off + 4 * (nblocks + 1)
    offsets = []
    chunks = bytearray()
    for i in range(nblocks):
        blk = iso_bytes[i * bsize:(i + 1) * bsize]
        pos = data_off + len(chunks)
        if i % 2 == 0:
            comp = zlib.compressobj(level=6, wbits=-15)
            payload = comp.compress(blk) + comp.flush()
            offsets.append(pos)
            chunks += payload
        else:
            offsets.append(pos | 0x80000000)
            chunks += blk
    offsets.append(data_off + len(chunks))
    hdr = struct.pack("<4sIQIBB2x", b"CISO", 24, len(iso_bytes), bsize, 1, 0)
    idx = struct.pack(f"<{len(offsets)}I", *offsets)
    return hdr + idx + bytes(chunks)


class TestIsoCsoZso(unittest.TestCase):
    def test_parse_sfo_and_iso_inspect(self):
        sfo_raw = build_sfo({"DISC_ID": "ULKS46190", "DISC_VERSION": "1.04", "TITLE": "CE TEST", "BOOTABLE": 1})
        iso_raw = build_synthetic_iso(sfo_raw, b"FAKE_EBOOT")
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "test.iso"
            p.write_bytes(iso_raw)
            sfo, ed = metro_pipeline.inspect_image(p)
            self.assertEqual(sfo["DISC_ID"], "ULKS46190")
            self.assertEqual(sfo["BOOTABLE"], 1)
            self.assertIsNotNone(ed)
            self.assertEqual(ed.key, "ce_kr")

    def test_cso_transparent_read(self):
        sfo_raw = build_sfo({"DISC_ID": "ULKS46190", "DISC_VERSION": "1.04", "TITLE": "CSO TEST"})
        iso_raw = build_synthetic_iso(sfo_raw, b"FAKE_CSO_EBOOT")
        cso_raw = build_cso(iso_raw)
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "test.cso"
            p.write_bytes(cso_raw)
            self.assertTrue(metro_cso.is_cso(p))
            sfo, ed = metro_pipeline.inspect_image(p)
            self.assertEqual(sfo["TITLE"], "CSO TEST")
            self.assertEqual(ed.key, "ce_kr")

    def test_lz4_block_literals_and_match(self):
        # 4 literals "ABCD" + match offset=4, len=8 (4 + 4) -> "ABCDABCDABCD"
        encoded = bytes([0x44]) + b"ABCD" + struct.pack("<H", 4)
        self.assertEqual(metro_cso.lz4_block(encoded, 12), b"ABCDABCDABCD")


if __name__ == "__main__":
    unittest.main()
