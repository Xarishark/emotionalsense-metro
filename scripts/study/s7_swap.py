#!/usr/bin/env python3
"""R40 prototype (study, never shipped): write a copy of the CE's data.tpa where one song chart is replaced by a Link Disc
chart (both read from the user's own files). Usage:
  s7_swap.py <eboot.elf> <data.tpa> <out.tpa> <song> <DATAnn.TPK> <ce_slot:link_slot>... (e.g. 6k_nm:6kfx_nm; a slot the CE lacks, e.g. 4k_mx:4k_mx, is added)
Replaces <song>_<ce_slot>.pt and the matching _e.pt in song/<song>/<song>.tpk (rebuilt), appends it to the new .tpa and updates
the table entry. Nothing is written next to the inputs; keep the output outside the repo."""
import shutil, struct, sys
import s6_link as s

n_added = [0]

def rebuild(tpk, repl):
    hdr = bytearray(tpk[:12]); body = tpk[12:]; p = 0; recs = []
    for _ in range(struct.unpack_from("<H", hdr, 6)[0]):
        h, cs = struct.unpack_from("<II", body, p)
        recs.append([h, body[p + 16:p + 16 + cs]]); p += 16 + cs
    out = bytearray(); off = 0
    for h, d in recs:
        d = repl.get(h, d); out += struct.pack("<IIII", h, len(d), off, 0) + d; off += len(d)
    for h, d in repl.items():  # charts the CE does not have yet are appended
        if h not in {r[0] for r in recs}:
            out += struct.pack("<IIII", h, len(d), off, 0) + d; off += len(d); n_added[0] += 1
    struct.pack_into("<H", hdr, 6, len(recs) + n_added[0])
    struct.pack_into("<I", hdr, 8, len(out))
    return bytes(hdr) + bytes(out)

if __name__ == "__main__":
    elf, tpa, out, song, link_tpk = sys.argv[1:6]
    key = s.key_from_elf(elf)
    ln = {e["hash"]: e["data"] for e in s.tpk_entries(link_tpk, key)}
    repl = {}
    for pair in sys.argv[6:]:
        ce_slot, link_slot = pair.split(":")
        for suf in ("", "_e"):
            src = s.djb(f"song/{song}/{song}_{link_slot}{suf}.pt")
            if src not in ln: sys.exit(f"link chart {link_slot}{suf} not in {link_tpk}")
            repl[s.djb(f"song/{song}/{song}_{ce_slot}{suf}.pt")] = ln[src]
    info = s.parse(tpa, key)
    want = s.djb(f"song/{song}/{song}.tpk")
    idx = next(i for i, e in enumerate(info["entries"]) if e["hash"] == want)
    e = info["entries"][idx]
    with open(tpa, "rb") as f: f.seek(e["off"]); tpk = f.read(e["size"])
    new = rebuild(tpk, repl)
    shutil.copyfile(tpa, out)
    with open(out, "r+b") as f:
        f.seek(0, 2); noff = f.tell(); f.write(new)
        ent = bytearray(16 * info["count"]); f.seek(12); raw = f.read(16 * info["count"])
        tb = bytearray(s.aes_ecb_dec(key, raw))
        struct.pack_into("<II", tb, 16 * idx + 4, len(new), noff)
        f.seek(12); f.write(s.aes_ecb_enc(key, bytes(tb)))
        f.seek(8); f.write(struct.pack("<I", noff + len(new) - 12))
    print(f"{song}: {sys.argv[6:]} ({len(repl)} charts, {n_added[0]} added), song tpk {len(tpk)} -> {len(new)} B at {noff}")
