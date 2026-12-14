#!/usr/bin/env python3
"""Writes a route script that presses, for the first N taps of the chart running in the Black Square (BS-KR), the WRONG button.

    gen_bs_wrongkeys.py <MainGame dump> <vblank where scene 25 began> <prefix script> <N> > route.script

Same chart reading as gen_bs_hits.py (see there); each tap of lanes 3..6 gets the button of the next column, at the note's time,
so the original judgement counts it (the BS-KR matches any free button) and the strict one does not (BREAK, as in BS-JP).
Nothing from the chart is stored: the script is generated at the time of the test."""
import struct
import sys

MG_SP, CH_EVENTS, CH_COUNT, CH_BPM = 0x2E7B8, 77740, 140, 0x84
dump, start_vb, prefix, want = sys.argv[1], float(sys.argv[2]), sys.argv[3], int(sys.argv[4])
d = open(dump, "rb").read()
chart = struct.unpack_from("<I", d, MG_SP)[0] - 0x080036A8
bpm = struct.unpack_from("<f", d, chart + CH_BPM)[0]
n = struct.unpack_from("<I", d, chart + CH_COUNT)[0]
assert 20 < bpm < 400 and 0 < n < 5000, "not a chart (bpm %r, events %r)" % (bpm, n)
vb_per_tick = 60000.0 / (bpm * 192) * 59.94 / 1000.0
btn = ["0080", "0010", "1000", "2000"]
out, last, got = open(prefix).read().rstrip("\n").split("\n"), -99, 0
for i in range(n):
    r = d[chart + CH_EVENTS + 36 * i: chart + CH_EVENTS + 36 * i + 36]
    if r[4] != 1 or not 3 <= r[5] <= 6 or (r[17] | r[18] << 8) > 6:
        continue
    s = round(start_vb + struct.unpack_from("<I", r, 0)[0] * vb_per_tick) - 1
    if s <= last + 8:
        continue
    out.append("%d:%s:3" % (s, btn[(r[5] - 3 + 1) % 4]))
    last, got = s, got + 1
    if got >= want:
        break
print("\n".join(out))
