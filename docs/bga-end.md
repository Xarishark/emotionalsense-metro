# End of the background video (BS-KR): the main loop pace (R50)

**Symptom (user, 2026-12-14):** Son of Sun (full), Shoreline 4B and Yo Max: when the background video (BGA) ends the combo, hold
count, fever and score go wrong.

**Cause (measured):** the BS main loop reads the pad once per frame (`sceCtrlReadBufferPositive`) and has no other wait of its own
on the main thread. While the video plays, `MoviePlayer::Update` (`0x00015E2C`) waits for the video's vblank event flag
(`sceKernelWaitEventFlagCB`, `0x00014CB0`), which paces the frame. When the video has been consumed `sceMpegRingbufferAvailableSize`
returns the whole ring (`0x3C0` packets), `Update` returns early and the wait is gone: `Judge::Update` (`0x00067418`) ran about 600
times per vblank (`sceCtrlReadBufferPositive` 35,000 times per 30 vblanks instead of 30). The hold tick counter is per call, so one
hold gave hundreds of combo points (combo 1053, 2092, ... 6858, hits 349 -> 3750, score x6). On the firmware the pad read waits for the
next vblank sample (the sampling cycle), which is the pace the game relies on.

**Fix:** `psp_ctrl_read_blocks(1)` (psprecomp, opt-in, default off so the P3 is unchanged): a read waits for a new vblank sample when the
previous read already took the current one. It waits on the real vblank timeline (`psp_vblank_index`), not with
`psp_threadman_frame_wait`, which advances the shared frame index (a second caller per frame halved the display rate to 30/s). The host
turns it on for the BS only (`METRO_CTRL_READ_BLOCKS` in `editions/bs_kr.h`; `EMOTIONALSENSE_METRO_CTRL_BLOCK=0` turns it off for a
comparison).

**CE (R71): same cause, other screens.** The CE main loop in `MainGame` has no vblank wait either; only the movie's event flag paces it.
GAME OVER (~vblank 1350 of the first 2B song without hits), the pause menu and its SOUND EQUALIZER row ran at 8,000..27,000 pad reads per
30 vblanks (one RIGHT press on the equalizer cycled through several settings). With `METRO_CTRL_READ_BLOCKS` in `editions/ce_kr.h`:
30 per 30 vblanks on those screens. In gameplay and in the calibration audio stage no read ever waits (measured with a temporary counter:
the sample is already new), so Judge and tap timing are unchanged by construction; on song select every read waits and it stays at one game
frame per vblank (30 per 30). With `--renderer software` the figure reads ~47 per 30 *frames* (slow frames span more real vblanks); measure with `null`.
Routes `ce_gameover_pace` and `ce_pause_eq_pace`.

**Study aids:** `EMOTIONALSENSE_METRO_HLE_THREAD=<uid|1>` (firmware calls of a guest thread, per 30 vblanks, `hlethread:` lines; 262144 =
the main thread, 1 = every thread), `EMOTIONALSENSE_METRO_TRACE_MPEG=1` (`mpeg[...]` edges and `mpegrate[...]` per 60 vblanks),
`EMOTIONALSENSE_METRO_MEMDUMP_EVERY=addr:len:first:last:step:prefix`, `EMOTIONALSENSE_METRO_COUNT_FN` (trace build).

**Regression:** route `bs_bga_end` (`scripts/check_scripts.sh`): the full version with generated hits and the life held by `POKE`;
after the last decoded video frame the main thread must keep 15..60 pad reads per 30 vblanks and the combo must stay below 400.
