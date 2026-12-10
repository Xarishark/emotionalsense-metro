/* hfps.h -- High-FPS lane extrapolation (75, 90, 120, 144+ Hz) for EmotionalSense-Metro. */
#pragma once

#include <psprecomp/render.h>
#include <stdint.h>

/* Parse "auto" (-1,0), "off"|"0" (0,0), "on"|"1" (1,0), or rate > 60 (1, rate). Returns 1 if valid. */
int metro_hfps_parse(const char *val, int *out_mode, int *out_rate);

/* Pure lane motion calculation (exposed for unit tests in tests/test_hfps.c).
 * Returns 1 only when in MainGame with ScorePlayer playing (sp_state == 1) and valid BPM/speed. */
int metro_hfps_calc_motion(uint32_t scene, uint32_t sp_state, float bpm, float cur_speed,
                           psp_hfps_motion *out);

/* Apply high-FPS mode/rate before window/renderer init and register the motion callback. */
void metro_hfps_apply(int mode, int rate);
