#!/usr/bin/env python3
"""Step 5: anti-copy and UMD raw-read / ioctl analysis per Metro disc."""
from __future__ import annotations

import json
import struct
import zlib
from common import DISCS, OUT, PSP_FILES, Iso9660, ed_dir
import sig


def find_umd_ioctls(im: sig.Image) -> list[dict]:
    """Find lui 0x01F0..0x01F3 (PSP UMD/ISO raw ioctl command prefixes) in .text."""
    hits = []
    n = im.text_size // 4
    for k in range(n):
        w = im.text[k]
        if (w >> 26) == 0x0F and (w & 0xFFFF) in (0x01F0, 0x01F1, 0x01F2, 0x01F3):
            hi = w & 0xFFFF
            rt = (w >> 16) & 31
            full = None
            for d in range(1, 8):
                if k + d >= n:
                    break
                w2 = im.text[k + d]
                op2 = w2 >> 26
                if op2 in (0x09, 0x0D) and ((w2 >> 21) & 31) == rt:
                    lo = w2 & 0xFFFF
                    full = ((hi << 16) + sig.sext(lo)) & 0xFFFFFFFF if op2 == 0x09 else ((hi << 16) | lo)
                    break
            fn_idx = im.func_containing(im.base + k * 4)
            fn_addr = im.starts[fn_idx] if fn_idx >= 0 else None
            hits.append({
                "addr": hex(im.base + k * 4),
                "func": hex(fn_addr) if fn_addr is not None else None,
                "hi": hex(hi),
                "cmd": hex(full) if full is not None else None,
            })
    return hits


def find_crc_consts_near(im: sig.Image, ioctl_hits: list[dict]) -> list[dict]:
    """Look for 32-bit constants (lui+addiu/ori) in functions that do 0x01F3/0x01F2 ioctls."""
    out = []
    seen_fn = set()
    for h in ioctl_hits:
        if not h["func"]:
            continue
        fa = int(h["func"], 16)
        if fa in seen_fn:
            continue
        seen_fn.add(fa)
        fi = im.func_containing(fa)
        words = im.func_words(fi)
        consts = []
        known = {}
        for k, w in enumerate(words):
            op = w >> 26
            rs, rt = (w >> 21) & 31, (w >> 16) & 31
            imm = w & 0xFFFF
            if op == 0x0F:
                known[rt] = imm << 16
            elif op in (0x09, 0x0D) and rs in known:
                val = ((known[rs] + sig.sext(imm)) & 0xFFFFFFFF) if op == 0x09 else (known[rs] | imm)
                consts.append({"insn": hex(fa + 4 * k), "val": hex(val)})
                known[rt] = val
        out.append({"func": h["func"], "n_words": len(words), "consts": consts})
    return out


def disc_sector_crcs(ed: str) -> dict:
    iso = Iso9660(PSP_FILES / DISCS[ed])
    ents = {e.path: e for e in iso.walk() if not e.is_dir}
    out = {}
    for k, e in sorted(ents.items()):
        if e.size >= 512 and (k.upper().endswith((".TPA", ".TPK", ".DAT", ".PAK")) or "USRDIR" in k or "INSDIR" in k):
            s512 = iso._read(e.lba * 2048, 512)
            s2048 = iso._read(e.lba * 2048, min(2048, e.size))
            out[k] = {
                "lba": e.lba,
                "size": e.size,
                "crc512": hex(zlib.crc32(s512) & 0xFFFFFFFF),
                "crc2048": hex(zlib.crc32(s2048) & 0xFFFFFFFF),
            }
    iso.close()
    return out


def find_umd_imports(ed: str) -> list[str]:
    info_txt = (ed_dir(ed) / "recomp_info.txt").read_text()
    return [l.strip() for l in info_txt.splitlines() if any(k in l for k in ("Umd", "Io", "Ioctl", "Getstat", "Devctl", "Open", "Read", "Rtc"))]


def main() -> None:
    res = {}
    for ed in DISCS:
        im = sig.Image(ed)
        ioctls = find_umd_ioctls(im)
        near = find_crc_consts_near(im, ioctls)
        crcs = disc_sector_crcs(ed)
        # Check if any const in ioctl functions matches any file's crc512 or crc2048
        crc_map = {}
        for fn, info in crcs.items():
            crc_map[info["crc512"]] = f"{fn} (first 512B)"
            crc_map[info["crc2048"]] = f"{fn} (first 2048B)"
        matches = []
        for fn_info in near:
            for c in fn_info["consts"]:
                if c["val"] in crc_map:
                    matches.append({"func": fn_info["func"], "val": c["val"], "file": crc_map[c["val"]]})
        res[ed] = {
            "ioctl_hits": ioctls,
            "ioctl_funcs": near,
            "crc_matches": matches,
            "disc_files": crcs,
            "imports": find_umd_imports(ed),
        }
        print(f"=== {ed}: {len(ioctls)} UMD ioctl hits, {len(matches)} CRC matches ===")
        for h in ioctls:
            print("  ioctl:", h)
        for m in matches:
            print("  CRC match:", m)
    (OUT / "anticopy_study.json").write_text(json.dumps(res, indent=2))
    print("Wrote", OUT / "anticopy_study.json")


if __name__ == "__main__":
    main()
