/* hfps_calc.c -- Pure (dependency-free) High-FPS parser and lane motion formula for ctest. */
#include "edition.h"
#include "hfps.h"

#include <stdlib.h>
#include <string.h>

int metro_hfps_parse(const char *val, int *out_mode, int *out_rate) {
    if (!val || !*val) return 0;
    if (!strcmp(val, "auto")) { *out_mode = -1; *out_rate = 0; return 1; }
    if (!strcmp(val, "off") || !strcmp(val, "0")) { *out_mode = 0; *out_rate = 0; return 1; }
    if (!strcmp(val, "on")  || !strcmp(val, "1")) { *out_mode = 1; *out_rate = 0; return 1; }
    char *end = NULL;
    long hz = strtol(val, &end, 10);
    if (end && *end == '\0' && hz > 60 && hz <= 1000) {
        *out_mode = 1;
        *out_rate = (int)hz;
        return 1;
    }
    return 0;
}

int metro_hfps_calc_motion(uint32_t scene, uint32_t sp_state, float bpm, float cur_speed,
                           psp_hfps_motion *out) {
    if (out) { out->vy = 0.0f; out->line_y = 0.0f; }
#if METRO_HAS_HFPS_MOTION
    if (scene != METRO_SCENE_MAINGAME || sp_state != 1u) return 0;
    if (!(bpm >= 20.0f && bpm <= 1000.0f) || !(cur_speed > 0.0f && cur_speed < 100.0f)) return 0;
    if (out) {
        out->vy = (bpm / 60.0f) * METRO_LANE_K * cur_speed / 59.94f;
        out->line_y = METRO_LANE_LINE_Y;
    }
    return 1;
#else
    (void)scene; (void)sp_state; (void)bpm; (void)cur_speed;
    return 0;
#endif
}
