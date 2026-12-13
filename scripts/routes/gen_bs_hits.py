#!/usr/bin/env python3
"""Writes a route script that plays the chart of the song running in the Black Square (BS-KR) with the player's own data.

    gen_bs_hits.py <MainGame dump> <vblank where scene 25 began> <prefix script> > route.script

The dump is the MainGame object (EMOTIONALSENSE_METRO_MEMDUMP=80036A8:38000:<vb>:<file>) of a song that is already playing; the
chart is read from it (ScorePlayer + 0 -> chart; events of 36 bytes from chart + 77740: u32 tick, u8 kind at +4, u8 lane code at
+5, u16 length in ticks at +17: 6 = a tap, more = a hold). The BS judges any of the four buttons against the next note, so the
script presses LEFT, UP, TRIANGLE and CIRCLE in turn (a hold keeps its button down). Nothing from the chart is stored: the
script is generated at the time of the test, in a temporary folder. Ticks run 192 per beat at the chart's BPM (f32 at +0x84)."""
import struct
import sys

MG_SP, CH_EVENTS, CH_COUNT, CH_BPM = 0x2E7B8, 77740, 140, 0x84
dump, start_vb, prefix = sys.argv[1], float(sys.argv[2]), sys.argv[3]
d = open(dump, "rb").read()
chart = struct.unpack_from("<I", d, MG_SP)[0] - 0x080036A8
bpm = struct.unpack_from("<f", d, chart + CH_BPM)[0]
n = struct.unpack_from("<I", d, chart + CH_COUNT)[0]
assert 20 < bpm < 400 and 0 < n < 5000, "not a chart (bpm %r, events %r)" % (bpm, n)
vb_per_tick = 60000.0 / (bpm * 192) * 59.94 / 1000.0
btn, busy = ["0080", "0010", "1000", "2000"], [0] * 4
out = open(prefix).read().rstrip("\n").split("\n")
for i in range(n):
    r = d[chart + CH_EVENTS + 36 * i: chart + CH_EVENTS + 36 * i + 36]
    if r[4] != 1 or not 3 <= r[5] <= 6:
        continue
    tick, length = struct.unpack_from("<I", r, 0)[0], r[17] | r[18] << 8
    s = round(start_vb + tick * vb_per_tick) - 1
    ln = 3 if length <= 6 else int(length * vb_per_tick) + 3
    for k in range(4):
        if busy[k] < s:
            out.append("%d:%s:%d" % (s, btn[k], ln))
            busy[k] = s + ln + 1
            break
print("\n".join(out))
