"""Shared helpers for the EmotionalSense-Metro initial study (round 1).

Reads the player's discs and save_data read-only; writes only under ~/metro-study/.
Nothing derived from any game is ever written inside the repository.
"""
from __future__ import annotations

import os
import struct
from dataclasses import dataclass
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
OUT = Path(os.environ.get("METRO_STUDY", Path.home() / "metro-study"))
PSP_FILES = Path(os.environ.get("METRO_PSP_FILES", REPO / "psp-files"))
PSPDECRYPT = Path(os.environ.get("METRO_PSPDECRYPT", REPO / "work/tools/pspdecrypt/pspdecrypt"))
RECOMP = Path(os.environ.get("METRO_RECOMP", REPO / "build/psprecomp/tools/allegrexrecomp/allegrexrecomp"))
P3_REPO = Path(os.environ.get("P3_REPO", Path.home() / "Projects/Recomp/EmotionalSense"))
P3_KR100 = Path(os.environ.get("P3_KR100", Path.home() / "es-v0/kr100"))

SECTOR = 2048

DISCS = {
    "ce_kr": "DJ Max Portable - Clazziquai Edition (Korea) (En,Ja,Ko).iso",
    "bs_kr": "DJ Max Portable - Black Square (Korea) (En,Ja,Ko).iso",
    "bs_jp": "DJ Max Portable - Black Square (Japan).iso",
}


def ed_dir(ed: str) -> Path:
    if ed == "p3_kr100":
        return P3_KR100
    d = OUT / ed
    d.mkdir(parents=True, exist_ok=True)
    return d


def elf_segments(b: bytes) -> list[tuple[int, int, int, int]]:
    """PT_LOAD list of (vaddr, offset, filesz, memsz) of an ELF."""
    phoff = struct.unpack_from("<I", b, 28)[0]
    phentsize, phnum = struct.unpack_from("<HH", b, 42)
    out = []
    for i in range(phnum):
        t, o, va, _pa, fs, ms = struct.unpack_from("<6I", b, phoff + i * phentsize)
        if t == 1:
            out.append((va, o, fs, ms))
    return out


def load_elf(ed: str) -> tuple[bytes, list[tuple[int, int, int, int]]]:
    """(bytes, segments) of the relocated ELF of a disc (or p3_kr100)."""
    b = (ed_dir(ed) / "eboot.elf").read_bytes()
    return b, elf_segments(b)


@dataclass
class IsoEntry:
    path: str
    lba: int
    size: int
    is_dir: bool


class Iso9660:
    def __init__(self, path: Path):
        self.path = Path(path)
        self.f = open(self.path, "rb")
        pvd = self._read(16 * SECTOR, SECTOR)
        if pvd[1:6] != b"CD001" or pvd[0] != 1:
            self.f.close()
            raise RuntimeError(f"{self.path} is not an ISO9660 image")
        root = pvd[156:156 + 34]
        self.root_lba = struct.unpack_from("<I", root, 2)[0]
        self.root_size = struct.unpack_from("<I", root, 10)[0]

    def close(self) -> None:
        self.f.close()

    def _read(self, off: int, n: int) -> bytes:
        self.f.seek(off)
        return self.f.read(n)

    def walk(self) -> list[IsoEntry]:
        out: list[IsoEntry] = []
        seen: set[int] = set()

        def rec(lba: int, size: int, prefix: str) -> None:
            if lba in seen:
                return
            seen.add(lba)
            data = self._read(lba * SECTOR, size)
            pos = 0
            while pos < len(data):
                ln = data[pos]
                if ln == 0:
                    pos = (pos // SECTOR + 1) * SECTOR
                    continue
                r = data[pos:pos + ln]
                pos += ln
                e_lba = struct.unpack_from("<I", r, 2)[0]
                e_size = struct.unpack_from("<I", r, 10)[0]
                flags = r[25]
                nlen = r[32]
                name = r[33:33 + nlen]
                if name in (b"\x00", b"\x01"):
                    continue
                name_s = name.decode("ascii", "replace").split(";")[0]
                path = f"{prefix}{name_s}"
                is_dir = bool(flags & 2)
                out.append(IsoEntry(path, e_lba, e_size, is_dir))
                if is_dir:
                    rec(e_lba, e_size, path + "/")

        rec(self.root_lba, self.root_size, "")
        return out

    def read_file(self, e: IsoEntry) -> bytes:
        return self._read(e.lba * SECTOR, e.size)


def parse_sfo(b: bytes) -> dict:
    if b[:4] != b"\x00PSF":
        return {}
    key_tab, data_tab, n = struct.unpack_from("<III", b, 8)
    out = {}
    for i in range(n):
        ko, fmt, ln, _mx, do = struct.unpack_from("<HHIII", b, 20 + i * 16)
        k = b[key_tab + ko:b.index(b"\0", key_tab + ko)].decode()
        v = b[data_tab + do:data_tab + do + ln]
        out[k] = struct.unpack("<I", v[:4])[0] if fmt == 0x0404 else v.rstrip(b"\0").decode("utf-8", "replace")
    return out
