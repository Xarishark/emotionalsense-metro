#!/usr/bin/env python3
"""Fail if the repository or a release artefact contains anything derived from the games.

    release_guard.py                     check tracked git files in this repository
    release_guard.py <artefact> [...]    check directories, .zip, .apk, .tar.*, .AppImage

An artefact is checked against names and directories that only exist because of the
games: generated C (`metro_*.c`, `djmax_*.c`), ELF/PRX dumps, game data (TPA, TPK, PBP,
ISO, CSO, ZSO, CHD, EBOOT, ICON0.PNG, PARAM.SFO, UMD_DATA.BIN), texture key lists and
packs, `disc_lba.txt`, saves (`SD.BIN`), prepared game binaries, data folders (`disc/`,
`module/`, `ms/`, `gen/`, `psp-files/`), and DISC_ID folders (`ULKS46190`, `ULKS46189`,
`ULJM06034`, `ULKS46190DAT`, `ULKS46189DAT`, `ULKS46189LINK`).

Exit status 1 on any violation.
"""

from __future__ import annotations

import fnmatch
import os
import re
import struct
import subprocess
import sys
import tarfile
import zipfile
from pathlib import Path

FORBIDDEN_NAMES = [
    "metro_*.c", "metro_*.h", "djmax_*.c", "djmax_*.h",
    "*.elf", "*.prx", "*.tpa", "*.tpk", "*.pbp",
    "*.iso", "*.cso", "*.zso", "*.chd",
    "eboot.bin", "eboot.pbp", "boot.bin",
    "icon0.png", "icon1.pmf", "pic0.png", "pic1.png",
    "param.sfo", "umd_data.bin", "sd.bin", "data.tpa", "stream.tpa", "snd0.at3",
    "emotionalsense-metro-game", "emotionalsense-metro-game.exe",
    "libmetro_game_*.so", "metro_game_*.dll", "libemotionalsense_metro_game*.so", "libpsprecomp.a",
    "prepared.json", "disc_lba.txt",
    "tex_classes.txt", "tex_class_overrides.txt", "glyph_keys.txt", "*.estx",
]

FORBIDDEN_DIRS = [
    "disc", "module", "ms", "gen", "savedata", "psp_game", "psp-files",
    "textures", "textures-dump", "texqueue", "texdump", "texpack",
    "save-backup", "emotionalsense-metro-data", "recompdata",
    "ulks46190", "ulks46189", "uljm06034",
    "ulks46190dat", "ulks46189dat", "ulks46189link",
]

PRODUCT_PREFIX = "EmotionalSense-Metro-"
PACKAGE_NAME = re.compile(
    r"^EmotionalSense-Metro-\d+\.\d+\.\d+(?:-rc\d+)?-("
    r"(windows|linux)-(x86_64|arm64|aarch64)\.(AppImage|zip|tar\.gz)"
    r"|android-(arm64|x86_64)\.apk"
    r")$"
)


def appimage_offset(path: Path) -> int:
    with open(path, "rb") as f:
        hdr = f.read(64)
        if len(hdr) < 64 or hdr[:4] != b"\x7fELF" or hdr[4] != 2 or hdr[5] != 1:
            raise RuntimeError(f"{path}: not a 64-bit little-endian ELF AppImage runtime")
        shoff, = struct.unpack_from("<Q", hdr, 0x28)
        shentsize, shnum = struct.unpack_from("<HH", hdr, 0x3A)
        off = shoff + shentsize * shnum
        f.seek(off)
        if f.read(4) != b"hsqs":
            raise RuntimeError(f"{path}: no squashfs magic at offset {off}")
    return off


def appimage_listing(path: Path):
    off = appimage_offset(path)
    r = subprocess.run(
        ["unsquashfs", "-o", str(off), "-l", str(path)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
    )
    if r.returncode != 0:
        raise RuntimeError(f"unsquashfs failed on {path} (rc={r.returncode}): {r.stderr.strip()}")
    names = []
    for line in r.stdout.splitlines():
        if line == "squashfs-root" or not line.startswith("squashfs-root/"):
            continue
        names.append(line[len("squashfs-root/"):])
    if not names:
        raise RuntimeError(f"unsquashfs listed nothing for {path}")
    yield from names


def listing(path: Path):
    p = str(path)
    if path.is_dir():
        for r, _ds, fs in os.walk(path):
            for n in fs:
                yield str((Path(r) / n).relative_to(path)).replace(os.sep, "/")
    elif p.endswith((".zip", ".apk")):
        with zipfile.ZipFile(path) as z:
            yield from (n for n in z.namelist() if not n.endswith("/"))
    elif re.search(r"\.(tar|tar\.gz|tgz|tar\.xz|tar\.bz2)$", p):
        with tarfile.open(path) as t:
            yield from (m.name for m in t.getmembers() if not m.isdir())
    elif p.endswith(".AppImage"):
        yield from appimage_listing(path)
    else:
        yield path.name


def git_tracked_files(repo: Path) -> list[str]:
    r = subprocess.run(
        ["git", "-C", str(repo), "ls-files"],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, check=True,
    )
    return [ln for ln in r.stdout.splitlines() if ln]


def violations(names) -> list[tuple[str, str]]:
    bad: list[tuple[str, str]] = []
    for n in names:
        parts = n.strip("/").split("/")
        base = parts[-1].lower()
        for pat in FORBIDDEN_NAMES:
            if fnmatch.fnmatchcase(base, pat):
                bad.append((n, f"name matches {pat}"))
                break
        else:
            for d in parts[:-1]:
                dl = d.lower()
                if dl in FORBIDDEN_DIRS or dl.startswith(("textures-dump-", "texpack-")):
                    bad.append((n, f"inside a '{d}' folder"))
                    break
    return bad


def name_problem(path: Path) -> str | None:
    n = path.name
    if n.endswith((".AppImage", ".zip", ".apk")) and not n.startswith(PRODUCT_PREFIX):
        return f"artefact name must start with {PRODUCT_PREFIX}"
    if (
        n.startswith(PRODUCT_PREFIX)
        and n.endswith((".AppImage", ".zip", ".tar.gz", ".apk"))
        and not n.endswith("-source.tar.gz")
        and not PACKAGE_NAME.match(n)
    ):
        return (
            "package name must be EmotionalSense-Metro-<version>-<windows|linux>-<x86_64|arm64|aarch64>."
            "<AppImage|zip|tar.gz> or EmotionalSense-Metro-<version>-android-<arm64|x86_64>.apk"
        )
    return None


def main(argv: list[str]) -> int:
    if argv and argv[0] in ("-h", "--help"):
        print(__doc__)
        return 0
    if not argv:
        repo = Path(__file__).resolve().parent.parent
        names = git_tracked_files(repo)
        print(f"git ls-files ({repo.name}): {len(names)} entries")
        bad = violations(names)
        for n, why in bad[:50]:
            print(f"  FORBIDDEN {n}  ({why})")
        if bad:
            print(f"repo: FAILED, {len(bad)} forbidden entries")
            return 1
        print("repo: clean")
        return 0

    rc = 0
    for a in argv:
        path = Path(a)
        bad_name = name_problem(path)
        if bad_name:
            print(f"{a}: FAILED, {bad_name}")
            rc = 1
            continue
        names = list(listing(path))
        print(f"{a}: {len(names)} entries")
        bad = violations(names)
        for n, why in bad[:50]:
            print(f"  FORBIDDEN {n}  ({why})")
        if bad:
            print(f"{a}: FAILED, {len(bad)} forbidden entries")
            rc = 1
        else:
            print(f"{a}: clean")
    return rc


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
