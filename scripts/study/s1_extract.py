#!/usr/bin/env python3
"""Step 1: per disc, inspect ISO9660 file table, PARAM.SFO, UMD_DATA.BIN, decrypt EBOOT.BIN via pspdecrypt
(separate process), relocate PRX if needed, and save outputs exclusively to ~/metro-study/<disc>/."""
from __future__ import annotations

import hashlib
import json
import struct
import subprocess
import sys
from common import DISCS, PSPDECRYPT, PSP_FILES, Iso9660, ed_dir, elf_segments, parse_sfo
import prxreloc


def decrypt(src, d, tag: str) -> dict:
    raw = d / (tag + ".raw.elf")
    r = subprocess.run([str(PSPDECRYPT), str(src), "-o", str(raw)], capture_output=True, text=True)
    log = r.stdout + r.stderr
    (d / (tag + ".pspdecrypt.log")).write_text(log)
    data = raw.read_bytes() if raw.exists() else b""
    if data[:4] != b"\x7fELF":
        return {"ok": False, "rc": r.returncode, "log": log[-400:]}
    try:
        out, st = prxreloc.relocate(data)
    except prxreloc.RelocError as ex:
        return {"ok": False, "decrypted": True, "reloc_error": str(ex), "segs": elf_segments(data)}
    (d / (tag + ".elf")).write_bytes(out)
    return {
        "ok": True,
        "relocs": st,
        "segs": elf_segments(out),
        "elf_sha256": hashlib.sha256(out).hexdigest(),
        "elf_size": len(out),
    }


def do(ed: str) -> None:
    iso_path = PSP_FILES / DISCS[ed]
    d = ed_dir(ed)
    info: dict = {"disc": ed, "iso_name": DISCS[ed]}
    iso = Iso9660(iso_path)
    ents = {e.path: e for e in iso.walk()}
    info["files"] = {k: {"lba": e.lba, "size": e.size} for k, e in ents.items() if not e.is_dir}
    if "UMD_DATA.BIN" in ents:
        info["umd_data"] = iso.read_file(ents["UMD_DATA.BIN"]).decode("ascii", "replace").strip()
    if "PSP_GAME/PARAM.SFO" in ents:
        info["sfo"] = parse_sfo(iso.read_file(ents["PSP_GAME/PARAM.SFO"]))

    eb = iso.read_file(ents["PSP_GAME/SYSDIR/EBOOT.BIN"])
    (d / "EBOOT.BIN").write_bytes(eb)
    info["eboot_magic"] = eb[:4].hex()
    info["eboot_size"] = len(eb)
    info["eboot_sha256"] = hashlib.sha256(eb).hexdigest()
    if eb[:4] == b"~PSP":
        info["psp_key_tag"] = hex(struct.unpack_from("<I", eb, 0xD0)[0])
        info["psp_mod_name"] = eb[0x0A:0x26].split(b"\x00", 1)[0].decode("ascii", "replace")
        info["psp_comp_size"] = struct.unpack_from("<I", eb, 0x2C)[0]
        info["psp_elf_size"] = struct.unpack_from("<I", eb, 0x28)[0]

    # Check BOOT.BIN magic (often unencrypted ELF or zeroed)
    if "PSP_GAME/SYSDIR/BOOT.BIN" in ents:
        bb_head = iso._read(ents["PSP_GAME/SYSDIR/BOOT.BIN"].lba * 2048, 16)
        info["boot_bin_magic"] = bb_head[:4].hex()

    # Record first 32 bytes of all data containers (.TPA, .TPK, .PAK, .DAT, .BIN in USRDIR/INSDIR)
    containers = {}
    for k, e in ents.items():
        if e.is_dir:
            continue
        if any(k.upper().endswith(ext) for ext in (".TPA", ".TPK", ".PAK", ".DAT")) or "/USRDIR/" in k or "/INSDIR/" in k:
            head = iso._read(e.lba * 2048, min(32, e.size))
            containers[k] = {"lba": e.lba, "size": e.size, "head32": head.hex()}
    info["containers"] = containers
    iso.close()

    info["decrypt"] = decrypt(d / "EBOOT.BIN", d, "eboot")
    if not info["decrypt"]["ok"] and eb[:4] == b"\x7fELF":
        out, st = prxreloc.relocate(eb)
        (d / "eboot.elf").write_bytes(out)
        (d / "eboot.raw.elf").write_bytes(eb)
        info["decrypt"] = {"ok": True, "plain": True, "relocs": st, "segs": elf_segments(out)}

    (d / "info.json").write_text(json.dumps(info, indent=2, default=str))
    print(ed, info.get("sfo", {}).get("DISC_ID", "-"), info.get("sfo", {}).get("DISC_VERSION", "-"),
          "tag=", info.get("psp_key_tag", "-"), "decrypt=", info["decrypt"].get("ok"),
          "relocs=", info["decrypt"].get("relocs"))


if __name__ == "__main__":
    for ed in (sys.argv[1:] or list(DISCS)):
        do(ed)
