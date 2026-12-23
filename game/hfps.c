/* hfps.c -- High-FPS lane motion callback and setup for CE-KR (ULKS-46190). */
#define _POSIX_C_SOURCE 200112L
#include "edition.h"
#include "hfps.h"

#include <psprecomp/log.h>
#include <psprecomp/mem.h>
#include <psprecomp/render.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if METRO_HAS_HFPS_MOTION
static int ram_ptr(uint32_t a) {
    return a >= 0x08000000u && a < 0x0A000000u;
}

static float read_f32(uint32_t addr) {
    uint32_t bits = psp_read32(addr);
    float f;
    memcpy(&f, &bits, sizeof f);
    return f;
}

static int motion_cb(psp_hfps_motion *out) {
    uint32_t scene = psp_read32(METRO_SCENE_WORD);
    if (scene != METRO_SCENE_MAINGAME) return 0;
    uint32_t app = psp_read32(METRO_APP_PTR);
    if (!ram_ptr(app) || !psp_mem_ptr(app + METRO_MG_OFF_SP_STATE, 4)) return 0;

    uint32_t sp_state = psp_read32(app + METRO_MG_OFF_SP_STATE);
    if (sp_state != 1u) return 0;

    uint32_t panel = app + METRO_MG_OFF_PANEL;
    if (!psp_mem_ptr(panel + METRO_PANEL_OFF_CUR_SPEED, 4)) return 0;

    float bpm = read_f32(app + METRO_MG_OFF_BPM_CUR);
    if (!(bpm >= 20.0f && bpm <= 1000.0f)) {
        bpm = read_f32(app + METRO_MG_OFF_BPM_BASE);
    }
    float cur_speed = read_f32(panel + METRO_PANEL_OFF_CUR_SPEED);

    if (!metro_hfps_calc_motion(scene, sp_state, bpm, cur_speed, out)) return 0;

    static float lb = 0.0f, ls = 0.0f;
    static int trace = -1;
    if (trace < 0) {
        const char *e = getenv("EMOTIONALSENSE_METRO_HFPS_LOG");
        trace = (e && *e && strcmp(e, "0") != 0) ? 1 : 0;
    }
    if (trace && (bpm != lb || cur_speed != ls)) {
        lb = bpm;
        ls = cur_speed;
        psp_log("hfps: bpm=%.3f speed=%.4f vy=%.4f line_y=%.1f\n",
                (double)bpm, (double)cur_speed, (double)out->vy, (double)out->line_y);
    }
    return 1;
}

#endif

void metro_hfps_apply(int mode, int rate) {
    psp_render_high_fps = mode;
    if (rate > 60) {
        const char *cur = getenv("EMOTIONALSENSE_HIGH_FPS_RATE");
        if (!cur || !*cur) {
            char buf[16];
            snprintf(buf, sizeof buf, "%d", rate);
#ifdef _WIN32
            _putenv_s("EMOTIONALSENSE_HIGH_FPS_RATE", buf);
#else
            setenv("EMOTIONALSENSE_HIGH_FPS_RATE", buf, 1);
#endif
        }
    }
#ifndef __ANDROID__
    psp_render_high_fps_60 = 1;    /* note motion is smoother on a 60 Hz screen too; not measured on Android */
#endif
#if METRO_HAS_HFPS_MOTION
    psp_render_set_hfps_motion(motion_cb);
#endif
}
