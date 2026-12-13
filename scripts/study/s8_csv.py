#!/usr/bin/env python3
"""R40 prototype (study, never shipped): copy of the CE common_script.tpk whose music list (record 0xA7ED97D2) is the Link Disc's
(DATA06.TPK). Usage: s8_csv.py <eboot.elf> <common_script.tpk> <DATA06.TPK> <out.tpk>. Records are rewritten as literal-only LZO1X."""
import struct, sys
import s6_link as s

MUSICLIST = 0xA7ED97D2

if __name__ == "__main__":
    elf, src, link, out = sys.argv[1:5]
    key = s.key_from_elf(elf)
    new = next(e["data"] for e in s.tpk_entries(link, key) if e["hash"] == MUSICLIST) if any(
        e["hash"] == MUSICLIST for e in s.tpk_entries(link, key)) else None
    if new is None:  # the Link Disc's list has another hash if the file names differ: take its only CSV with the 'no,name' header
        new = next(e["data"] for e in s.tpk_entries(link, key) if e["data"][:8] == b"no,name,")
    raw = open(src, "rb").read(); hdr = bytearray(raw[:12])
    recs = [(e["hash"], e["data"]) for e in s.tpk_entries(src, key)]
    body = bytearray(); off = 0
    for h, d in recs:
        c = s.lzo1x_store(new if h == MUSICLIST else d)
        body += struct.pack("<IIII", h, len(c), off, 0) + c; off += len(c)
    struct.pack_into("<I", hdr, 8, len(body))
    open(out, "wb").write(bytes(hdr) + (s.aes_ecb_enc(key, bytes(body)) if hdr[5] == 1 else bytes(body)))
    print(f"music list replaced ({len(new)} B); {len(recs)} records, {12 + len(body)} B")
