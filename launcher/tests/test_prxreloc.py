"""Tests for metro_prxreloc using synthetic 32-bit little-endian MIPS PRX ELFs."""

from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path

LAUNCHER_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(LAUNCHER_DIR))

import metro_prxreloc  # noqa: E402


def _make_synthetic_prx(
    seg0_words: list[int],
    seg1_words: list[int],
    seg1_vaddr: int,
    rels: list[tuple[int, int]],
    reloc_ptype: int = metro_prxreloc.PRXRELOC,
) -> bytes:
    phoff = 52
    phnum = 3
    phentsize = 32
    seg0_off = phoff + phnum * phentsize
    seg0_bytes = struct.pack(f"<{len(seg0_words)}I", *seg0_words)
    seg1_off = seg0_off + len(seg0_bytes)
    seg1_bytes = struct.pack(f"<{len(seg1_words)}I", *seg1_words)
    rel_off = seg1_off + len(seg1_bytes)
    rel_bytes = b"".join(struct.pack("<II", o, info) for o, info in rels)

    ehdr = bytearray(52)
    ehdr[0:4] = b"\x7fELF"
    ehdr[4] = 1  # ELFCLASS32
    ehdr[5] = 1  # ELFDATA2LSB
    struct.pack_into("<I", ehdr, 28, phoff)
    struct.pack_into("<HH", ehdr, 42, phentsize, phnum)

    ph0 = struct.pack("<8I", metro_prxreloc.PT_LOAD, seg0_off, 0, 0, len(seg0_bytes), len(seg0_bytes), 5, 16)
    ph1 = struct.pack(
        "<8I", metro_prxreloc.PT_LOAD, seg1_off, seg1_vaddr, seg1_vaddr, len(seg1_bytes), len(seg1_bytes), 6, 16
    )
    ph2 = struct.pack("<8I", reloc_ptype, rel_off, 0, 0, len(rel_bytes), len(rel_bytes), 0, 4)
    return bytes(ehdr) + ph0 + ph1 + ph2 + seg0_bytes + seg1_bytes + rel_bytes


class TestPrxReloc(unittest.TestCase):
    def test_relocates_mips_32_26_hi16_lo16_and_noop(self):
        seg1_vaddr = 0x00108000
        # seg0 instructions:
        # 0: lui $s0, 0 (HI16 -> seg1, paired with LO16 at offset 4 with imm 0x8010 = signed -0x7FF0)
        # 4: addiu $s0, $s0, 0x8010 (LO16 -> seg1)
        # 8: jal 0x00000004 (R_MIPS_26 -> seg1)
        # 12: nop (R_MIPS_32 -> seg0, no-op because seg0 vaddr == 0)
        seg0 = [0x3C100000, 0x26108010, 0x0C000001, 0x00000000]
        # seg1 data: pointer at offset 0 initially 0x00000020 (R_MIPS_32 -> seg1)
        seg1 = [0x00000020]

        def rinfo(rtype: int, ofs_base: int, addr_base: int) -> int:
            return rtype | (ofs_base << 8) | (addr_base << 16)

        rels = [
            (0, rinfo(metro_prxreloc.R_MIPS_HI16, 0, 1)),
            (4, rinfo(metro_prxreloc.R_MIPS_LO16, 0, 1)),
            (8, rinfo(metro_prxreloc.R_MIPS_26, 0, 1)),
            (12, rinfo(metro_prxreloc.R_MIPS_32, 0, 0)),
            (0, rinfo(metro_prxreloc.R_MIPS_32, 1, 1)),
        ]
        raw = _make_synthetic_prx(seg0, seg1, seg1_vaddr, rels)
        out, st = metro_prxreloc.relocate(raw)
        self.assertEqual(st["total"], 5)
        self.assertEqual(st["applied"], 4)
        self.assertEqual(st["noop"], 1)

        seg0_off = 52 + 3 * 32
        w0, w1, w2, w3, d0 = struct.unpack_from("<5I", out, seg0_off)
        # HI16 + signed LO16(-0x7FF0) + 0x00108000 = 0x00100010 -> hi=0x0010, lo=0x0010
        self.assertEqual(w0, 0x3C100010)
        self.assertEqual(w1, 0x26100010)
        # R_MIPS_26: target (4 + 0x00108000) >> 2 = 0x42001
        self.assertEqual(w2, 0x0C042001)
        self.assertEqual(w3, 0x00000000)
        self.assertEqual(d0, 0x00108020)

    def test_rejects_compressed_relocs_and_non_elf(self):
        raw = _make_synthetic_prx([0], [0], 0x10000, [], reloc_ptype=metro_prxreloc.PRXRELOC2)
        with self.assertRaises(metro_prxreloc.RelocError):
            metro_prxreloc.relocate(raw)
        with self.assertRaises(metro_prxreloc.RelocError):
            metro_prxreloc.relocate(b"not an elf")


if __name__ == "__main__":
    unittest.main()
