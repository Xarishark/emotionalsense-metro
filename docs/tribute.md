# Supersonic tribute (CE-KR)

After the last note of **Supersonic** the game fades its interface out, the screen goes black, and two lines are shown, as in
DJMAX Respect: "In memory of our friends" (Lato Light) and "Panamaman" (Lato Bold). Always on, English only, no option. It works on
any difficulty and mode (Supersonic is a 5B song on this disc). The song ID is per edition (`METRO_TRIBUTE_SONG_ID` in
`game/editions/<key>.h`), so Black Square reuses the code with its own table.

## What happens (measured on ULKS-46190 1.04)
1. **Fixed tick.** When the ScorePlayer tick (`sp+9580`, 192 per beat, 156 BPM fixed in Supersonic) reaches `METRO_TRIBUTE_FADE_TICK`
   (51168 = 102.5 s; the last chart note is tick 50973 = 102.1 s, judged ~tick 50967), `game/tribute.c` starts the **game's own Panel
   fade-out**: `Panel+0x3665 = 1`, `Panel+0x3668 = 255` (the same two writes the score event `0xF1` does at `0x0005EAF4`; alpha falls 5
   per frame, 51 frames, so it ends ~103.35 s). The tick freezes on pause. (A judged-count trigger was tried first and dropped: it
   fired as soon as the last note was judged and, in a human play, too early.) Fallback: if the tick is never reached, the fade starts
   when the score ends.
2. **The change to Result is held.** When the stage ends, `EndStage` (`0x00041904`) picks the result scene (`0x1A` at `0x00134244`),
   sets the request byte (`0x001342CC`) and the scene manager's step (`0x00017FD4`, once per frame) ramps a black overlay
   (`0x001342D0`, +10 per frame) and changes the scene at 255. `--wrap` of `0x00017FD4`, only in Supersonic with Result requested,
   keeps that alpha at 240 for `METRO_TRIBUTE_TOTAL_MS` (5200 ms, counted in vblanks). Judge, score, records and `metro_scores.json`
   are done at the stage end, as in a normal play. (Wrapping `IsFinished` `0x0005DF78`, return `0x000416BC`, also holds, but the scene
   manager is the one place that keeps the Result's own end handling untouched.) The BGA video ends ~1 s after the last note and the
   screen is black until the score ends (+2.5 s): the text is drawn from the stage end, not from the last note.
3. **The text** is drawn by a host overlay (`metro_overlay_add`, `game/overlay.c`: the one overlay shared with the dialogs of `docs/options-dialog.md`) over the black the game shows (the BGA video ends before the
   score does). `alpha(t)` (`game/tribute_calc.h`, tested in `ctest`) is a function of the time since the score ended:
   350 ms black, 1300 ms fade in, 2150 ms still, 900 ms fade out, 500 ms black. Layout from the Respect clip (1280x800): both lines
   4.3% of the height in em (3.7% in Round 20, raised by user request; centres unchanged, the lines stay about 2% of the height apart), ink centred at 45.8% and 51.5% of the height, white. The glyphs are rasterised with `stb_truetype`
   (anti-aliased, sub-pixel placement) at the frame height of the overlay, so `--internal-scale` sharpens them; the fonts are embedded
   at configure time (`game/CMakeLists.txt`). Outside the tribute the overlay returns 0 and the frame is not read back.

A pause during the tribute stands still: the tribute clock only advances while the game keeps updating.

**Fade time (2026-12-13, user request: as in DJMAX Respect):** the UI fade starts 0.7 s after the end of the last playable note of the
chart actually loaded (Respect clip: ~0.7 s; black ~2 s after the last note). When the score starts, `game/tribute.c` reads the chart
(ScorePlayer + 0; events from +77740, 36 bytes; kind 1 = note, lane at +5, hold length at +17) and takes the end of its last playable note
(lanes 0..11; 12 and up are background sounds that run to the end of the score). Fade tick = `last + 349` (0.7 s at 156 BPM); if the chart
cannot be read, `METRO_TRIBUTE_FADE_TICK - 195 + 349`. BS 4B: the last note is a hold ending at tick 51792, so the fade starts at 52141
(the score ends at 52992). CE: last note measured at 50973, fade at 51322.

## Addresses (`ce_kr.h`)
| What | Address |
|---|---|
| Song ID (`METRO_GAME_SONG_BYTE` `0x0019D069`) | `28` |
| ScorePlayer in MainGame | `MG + 0x2E7A8` (`sp+0` chart, `sp+9580` tick, `sp+9600` started) |
| Panel fade (in/out flags, alpha) | `Panel + 0x3664 / 0x3665 / 0x3668`, Panel = `MG + 0x30D3C` |
| Chart event count / events (study only) | `chart + 140` / `chart + 77740`, stride 36 |
| `IsFinished` / its call in the update (not used) | `0x0005DF78` / return `0x000416BC` |
| Scene step / black alpha / request byte / next scene | `0x00017FD4` / `0x001342D0` / `0x001342CC` / `0x00134244` |
| Stage end (result scene `0x1A`) | `0x00041904` |

## Black Square (Round 33)
Supersonic is in the BS 4B list (song byte 27; the CE has it as 28, 5B only). Its 4B chart: 156 BPM, last note at tick 51168 (102.5 s), score end at tick 52992. `METRO_TRIBUTE_FADE_TICK` is 51363 (the CE's 195 ticks after the last note). The Panel fade is the game's own, at `Panel + 0x3679` / `+0x367C` (event `0xF1` at `0x00077C68`; the CE has `+0x3665` / `+0x3668`), which takes the alpha down 8 per frame here (CE 5). Scene manager: step `0x0002CCB0`, request byte `0x00140464`, black alpha `0x00140468`, next scene `0x001403DC`. Table in `bs_kr.h` ("Supersonic tribute").
In Link Disc mode the song list is the Clazziquai disc's, so Supersonic is 28 there (`METRO_TRIBUTE_SONG_ID_LINK`, used once the disc is swapped).
Measured with the route `bs_supersonic` (the chart is read from the running game and played, `scripts/routes/gen_bs_hits.py`, nothing stored): `tribute: UI fade started (fixed tick) vb=6857` (tick 51363 at 689 + 51363/8.328), `stage ended, holding 5200 ms vb=7051` (tick 52992), `hold over vb=7363`, the Result scene at vb 7366, then the normal Result. Captures (Vulkan, in `~/.cache/metro-study/r33/`, not in the repository): the interface fading, the black held, the two lines of text fading in and out. In Honeymoon (`bs_arcade_2b_play`) there is no `tribute:` line.
