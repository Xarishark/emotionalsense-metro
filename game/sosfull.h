/* Son of Sun (full version): puts the Black Square's mission-only full-length "Son of Sun" in the Arcade stage lists, right after the
 * original. The song is already in the player's own disc (music list and data.tpa); only the stage lists of common_script.tpk (read at
 * run time, nothing stored) lacked it. See docs/son-of-sun-full.md. */
#pragma once

/* After psp_io_set_root. Always on where the edition has it (METRO_HAS_SOS_FULL); off with a logged reason if the disc lacks a file. */
void metro_sos_full_init(void);

/* Library mode: free the virtual data.tpa buffers/files before the module is unloaded. Safe to call repeatedly. */
void metro_sos_full_shutdown(void);

/* The disc is about to change (Link Disc): stop serving and editing Black Square lists. */
void metro_sos_full_suspend(void);

/* Every vblank: Freestyle list (see sosfull.c). */
void metro_sos_full_tick(void);
