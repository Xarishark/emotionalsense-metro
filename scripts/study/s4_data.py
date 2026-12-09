#!/usr/bin/env python3
"""Step 4: inspect disc data containers, save_data/ TPK/TPA files, and ELF strings
(ms0:/PSP/..., SAVEDATA, LINK, Season 2, save format, PSN/other edition mentions in code)."""
from __future__ import annotations

import json
import re
import struct
from pathlib import Path
from common import DISCS, OUT, PSP_FILES, Iso9660, ed_dir, load_elf, parse_sfo

STR_RE = re.compile(rb"[ -~]{4,120}")
INTERESTING = re.compile(
    r"(ms0:|disc0:|umd0:|SAVEDATA|ULKS|ULJM|ULUS|ULES|NP[A-Z]{2}|SD\.BIN|DATA\d*\.TP[AK]|LINK|SEASON|"
    r"\.TPA|\.TPK|\.PAK|\.PT|\.BGA|\.PMF|\.AT3|STREAM|PSN|STORE|UPDATE|PATCH|DLC|GAME/|SYSDIR|USRDIR|INSDIR|"
    r"CLAZZIQUAI|BLACK\s*SQUARE|METRO|DMP|DJMAX|savedata|SaveData|LINK\s*DISC|CE\s|BS\s)",
    re.IGNORECASE,
)


def inspect_tpa_header(data: bytes, total_size: int) -> dict:
    if len(data) < 12:
        return {"raw_head": data.hex(), "size": total_size}
    magic, w2, body_len = struct.unpack_from("<III", data, 0)
    # P3 TPA magic is 0x0004C0DA (bytes DA C0 04 00)
    res = {
        "magic": hex(magic),
        "ascii4": data[:4].decode("ascii", "replace"),
        "w2": hex(w2),
        "w2_hi16": w2 >> 16,
        "w2_lo16": w2 & 0xFFFF,
        "w3": body_len,
        "w3_plus_12_eq_size": (body_len + 12 == total_size),
        "size": total_size,
        "head32": data[:32].hex(),
    }
    return res


def scan_disc_containers(ed: str) -> dict:
    iso = Iso9660(PSP_FILES / DISCS[ed])
    ents = {e.path: e for e in iso.walk() if not e.is_dir}
    out = {}
    for k, e in sorted(ents.items()):
        head = iso._read(e.lba * 2048, min(64, e.size))
        info = inspect_tpa_header(head, e.size)
        info["lba"] = e.lba
        out[k] = info
    iso.close()
    return out


def scan_save_data() -> dict:
    root = PSP_FILES / "save_data"
    out = {}
    if not root.exists():
        return out
    for p in sorted(root.rglob("*")):
        if not p.is_file():
            continue
        rel = str(p.relative_to(root))
        sz = p.stat().st_size
        with open(p, "rb") as f:
            head = f.read(min(64, sz))
        entry: dict = {"size": sz, "head16": head[:16].hex()}
        if p.name == "PARAM.SFO":
            entry["sfo"] = parse_sfo(p.read_bytes())
        elif p.suffix.upper() in (".TPA", ".TPK"):
            entry["container"] = inspect_tpa_header(head, sz)
        out[rel] = entry
    return out


def scan_elf_strings(ed: str) -> dict:
    b, segs = load_elf(ed)
    found = []
    seen = set()
    for va, off, fs, _ms in segs:
        chunk = b[off:off + fs]
        for m in STR_RE.finditer(chunk):
            s = m.group(0).decode("ascii")
            if INTERESTING.search(s):
                addr = va + m.start()
                if (s, addr) not in seen:
                    seen.add((s, addr))
                    found.append({"addr": hex(addr), "str": s})
    return {"count": len(found), "strings": found}


def main() -> None:
    res: dict = {"discs": {}, "save_data": scan_save_data(), "elf_strings": {}}
    for ed in DISCS:
        res["discs"][ed] = scan_disc_containers(ed)
        res["elf_strings"][ed] = scan_elf_strings(ed)
        print(f"=== {ed}: {len(res['discs'][ed])} files, {res['elf_strings'][ed]['count']} matching strings ===")
        for k, v in res["discs"][ed].items():
            if v["size"] > 100000 or k.upper().endswith((".TPA", ".TPK", ".PAK", ".DAT")):
                print(f"  {k:40} size={v['size']:11d} lba={v['lba']:6d} magic={v['magic']} w2_hi={v['w2_hi16']} +12={v['w3_plus_12_eq_size']}")

    print("=== save_data summary ===")
    by_dir: dict[str, list] = {}
    for rel, v in res["save_data"].items():
        top = str(Path(rel).parent)
        by_dir.setdefault(top, []).append((Path(rel).name, v))
    for d, items in by_dir.items():
        tpk = [x for x in items if x[0].upper().endswith((".TPA", ".TPK"))]
        sfo = [x[1]["sfo"] for x in items if "sfo" in x[1]]
        print(f"  {d}: {len(items)} files ({len(tpk)} TPA/TPK)")
        if sfo:
            print(f"    PARAM.SFO: TITLE={sfo[0].get('TITLE')} SAVEDATA_DIRECTORY={sfo[0].get('SAVEDATA_DIRECTORY')} "
                  f"SAVEDATA_TITLE={sfo[0].get('SAVEDATA_TITLE')}")
        for name, v in tpk[:3]:
            c = v["container"]
            print(f"    sample {name}: size={c['size']} magic={c['magic']} w2_hi={c['w2_hi16']} +12={c['w3_plus_12_eq_size']}")

    (OUT / "data_study.json").write_text(json.dumps(res, indent=2, ensure_ascii=False))
    print("Wrote", OUT / "data_study.json")


if __name__ == "__main__":
    main()
