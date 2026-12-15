#!/usr/bin/env python3
"""R43 study: compare the BS song packages `sos` and `sosfull` in data.tpa (record names guessed from djb2).
Usage: s9_sosfull.py <bs eboot.elf> <key offset> <bs data.tpa>"""
import struct, sys
import s6_link as s

elf, koff, tpa = sys.argv[1], int(sys.argv[2], 0), sys.argv[3]
key = s.key_from_elf(elf, koff)
tab = {e["hash"]: e for e in s.parse(tpa, key)["entries"]}
modes = ["2k", "3k", "4k", "5k", "6k", "8k", "4kfx", "6kfx"]
difs = ["nm", "hd", "mx", "dp", "rd"]
def names(m):
    yield f"song/{m}/{m}.tpk"
    for md in modes:
        for d in difs:
            for e in ("", "_e"): yield f"song/{m}/{m}_{md}_{d}{e}.pt"
    for x in ("nm", "hd", "mx", "dp", "rd"):
        for k in (1, 2): yield f"song/{m}/{m}_{x}_{k}.gim"
    for x in ("", "_s", "_l"):
        for ext in ("at3", "gim", "pmf", "wav"): yield f"song/{m}/{m}{x}.{ext}"
for m in sys.argv[4:]:
    p = tab[s.djb(f"song/{m}/{m}.tpk")]
    f = open(tpa, "rb")
    f.seek(p["off"]); raw = f.read(p["size"])
    print(m, "pkg size", p["size"], "hdr", raw[:12].hex())
    n = raw[6] | raw[7] << 8; pos = 12; known = {}
    for nm in names(m): known[s.djb(nm)] = nm
    for i in range(n):
        h, cs, off, w3 = struct.unpack_from("<IIII", raw, pos)
        print("  %2d %08x %8d %s" % (i, h, cs, known.get(h, "?"))); pos += 16 + cs
