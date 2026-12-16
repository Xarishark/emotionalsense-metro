/* Son of Sun (full version): puts the Black Square's mission-only full-length "Son of Sun" in the Arcade stage lists, right after the
 * original. The song is already in the player's own disc (music list and data.tpa); only the stage lists of common_script.tpk (read at
 * run time, nothing stored) lacked it. See docs/son-of-sun-full.md. */
#pragma once

/* After psp_io_set_root. On only with EMOTIONALSENSE_METRO_SON_OF_SUN_FULL=1 (off by default until its play is fixed); off in an edition without METRO_SOS_KEY_ADDR, or when anything
 * does not check out (one log line says why). */
void metro_sos_full_init(void);

/* Library mode: free the virtual data.tpa buffers/files before the module is unloaded. Safe to call repeatedly. */
void metro_sos_full_shutdown(void);

/* Every vblank: Freestyle list (see sosfull.c). */
void metro_sos_full_tick(void);
