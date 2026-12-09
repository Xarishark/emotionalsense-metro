"""Function signatures for the Metro study: MIPS (Allegrex) words with relocations masked.

Adapted from EmotionalSense-P3 (scripts/edition_study/sig.py).
"""
from __future__ import annotations

import bisect
import json
import re
import struct
from common import ed_dir, load_elf


def sext(x: int) -> int:
    return x - 0x10000 if x & 0x8000 else x


ITYPE_ARITH = {0x08, 0x09, 0x0C, 0x0D, 0x0E, 0x0A, 0x0B}
MEMOPS = set(range(0x20, 0x30)) | {0x30, 0x31, 0x38, 0x39, 0x36, 0x3E, 0x32, 0x3A, 0x35, 0x3D}
BRANCH = {0x04, 0x05, 0x06, 0x07, 0x14, 0x15, 0x16, 0x17, 0x01}


class Image:
    def __init__(self, ed: str):
        b, segs = load_elf(ed)
        self.ed, self.b, self.segs = ed, b, segs
        d = ed_dir(ed)
        # p3_kr100 uses djmax_funcs.h; metro discs use metro_funcs.h (or djmax_funcs.h)
        h_path = d / "gen" / "metro_funcs.h"
        if not h_path.exists():
            h_path = d / "gen" / "djmax_funcs.h"
        h = h_path.read_text()
        self.starts = sorted(int(x, 16) for x in re.findall(r"psp_func_([0-9A-F]{8})\(void\)", h))
        rj = json.loads((d / "recomp.json").read_text())
        # Parse span and text size from funcs_summary (robust to line order)
        self.base = self.segs[0][0]
        self.code_end = self.segs[0][2]
        self.text_size = self.segs[0][2]
        for ln in rj.get("funcs_summary", []):
            m = re.search(r"0x([0-9A-Fa-f]+)\+(\d+)\s+bytes", ln)
            if m:
                self.base = int(m.group(1), 16)
                self.code_end = int(m.group(2))
            m2 = re.search(r"text\s+\d+\s+insns,\s+(\d+)\s+bytes", ln)
            if m2:
                self.text_size = int(m2.group(1))
        self.text = self.words(self.base, self.code_end)
        allst = self.starts
        ends = allst[1:] + [self.base + self.text_size]
        heads, hends, self.fn_of = [], [], {}
        for a, e in zip(allst, ends):
            if heads and not self._terminated(hends[-1]):
                hends[-1] = e
            else:
                heads.append(a)
                hends.append(e)
            self.fn_of[a] = len(heads) - 1
        self.starts, self.ends = heads, hends

    def _terminated(self, end: int) -> bool:
        idx = (end - self.base) // 4
        for w in self.text[max(0, idx - 2):idx]:
            if w == 0x03E00008 or w >> 26 == 2 or (w >> 26 == 4 and (w >> 21) & 31 == 0 and (w >> 16) & 31 == 0):
                return True
        return False

    def read(self, vaddr: int, n: int) -> bytes | None:
        for va, off, fs, _ms in self.segs:
            if va <= vaddr and vaddr + n <= va + fs:
                return self.b[off + vaddr - va: off + vaddr - va + n]
        return None

    def words(self, vaddr: int, n: int) -> list[int]:
        d = self.read(vaddr, n)
        return list(struct.unpack("<%dI" % (len(d) // 4), d)) if d else []

    def func_words(self, i: int) -> list[int]:
        s, e = self.starts[i], self.ends[i]
        return self.text[(s - self.base) // 4: (e - self.base) // 4]

    def func_containing(self, addr: int) -> int:
        i = bisect.bisect_right(self.starts, addr) - 1
        return i if i >= 0 and addr < self.ends[i] else -1


def analyse(words: list[int], base: int):
    known: dict[int, int] = {}
    strict, loose, refs = [], [], []
    for k, w in enumerate(words):
        op = w >> 26
        rs, rt = (w >> 21) & 31, (w >> 16) & 31
        imm = w & 0xFFFF
        sw, lw = w, w
        if op in (2, 3):
            sw = lw = w & 0xFC000000
        elif op == 0x0F:
            sw = w & 0xFFFF0000
            lw = w & 0xFFFF0000
            known[rt] = imm << 16
        elif op in BRANCH:
            lw = w & 0xFFFF0000
        elif op in ITYPE_ARITH or op in MEMOPS:
            kv = known.get(rs)
            if kv is not None:
                sw = w & 0xFFFF0000
                if op in (0x08, 0x09):
                    val = (kv + sext(imm)) & 0xFFFFFFFF
                elif op == 0x0D:
                    val = kv | imm
                else:
                    val = None
                if op in MEMOPS:
                    refs.append((k, (kv + sext(imm)) & 0xFFFFFFFF))
                elif val is not None:
                    refs.append((k, val))
                    known[rt] = val
                if op in ITYPE_ARITH and val is None:
                    known.pop(rt, None)
            else:
                if op in ITYPE_ARITH or op in (0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x31, 0x35, 0x36):
                    known.pop(rt, None)
            lw = w & 0xFFFF0000
        elif op == 0:
            rd = (w >> 11) & 31
            known.pop(rd, None)
        strict.append(sw)
        loose.append(lw)
    return strict, loose, refs
