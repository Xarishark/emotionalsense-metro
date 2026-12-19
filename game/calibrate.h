/* calibrate.h -- In-engine Audio, Video and Input Calibration Flow (PC & Android). */
#ifndef METRO_CALIBRATE_H
#define METRO_CALIBRATE_H

#include <stdint.h>

/* The beat a tap at `ms` of song time belongs to; `ms - beat * METRO_CALIB_BEAT_MS` is its error. */
int metro_calib_tap_beat(double ms);

/* Register the calibration overlay (call after metro_dialog_init so it draws on top). */
void metro_calibrate_init(const char *root);
/* Reset static state between shell runs. */
void metro_calibrate_reset(void);

/* Open the calibration hub. If from_launcher != 0, Save/Cancel exits with METRO_EXIT_OPEN_LAUNCHER. */
void metro_calibrate_open(int from_launcher);
/* Request opening calibration automatically once the title screen is reached (--calibrate). */
void metro_calibrate_request_auto(void);

/* 0 = inactive, 1 = menu/result (D-pad + Confirm/Cancel),
 * 2 = native 4B test in MainGame (4B gameplay buttons, no Fever),
 * 3 = audio/video tap measurement in MainGame (single TAP button + Pause/Exit). */
int metro_calibrate_active(void);
/* 1 while a native calibration stage is loading or running in MainGame. */
int metro_calibrate_in_stage(void);
/* Optional exit code requested by calibration (0 or METRO_EXIT_OPEN_LAUNCHER). */
int metro_calibrate_exit_code(void);

/* Intercepts pad input from dialog_filter() while calibration is active or auto-starting. */
uint32_t metro_calibrate_filter_pad(uint32_t btns, int esc);

/* Native MainGame hooks (called by av_offset.c, bsplay.c/calibrate.c, tribute.c). */
void metro_calibrate_on_score_start(uint32_t sp, int *effective_audio_offset_ms);
int metro_calibrate_effective_video_offset(void);
int metro_calibrate_event_fetch(uint32_t chart, uint32_t lane, uint32_t tick, uint32_t mode, uint32_t kind, uint32_t buf, uint32_t iter);
int metro_calibrate_event_next(uint32_t chart, uint32_t buf, uint32_t iter);
void metro_calibrate_on_scene_step(void);

/* Pure statistical helper (exposed for unit tests): filters outliers via MAD and computes rounded median.
 * Returns 1 on success (>= 4 valid samples within +-260 ms), 0 otherwise. */
int metro_calib_compute_median_ms(const int *samples, int n, int *out_median_ms, int *out_spread_ms, int *out_used);

#endif
