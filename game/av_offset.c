/* av_offset.c -- --audio-offset (ScorePlayer against BGM) and --video-offset (visual note position only). */
#include "edition.h"
#include "av_offset.h"
#include "bsplay.h"
#include "calibrate.h"

#include <psprecomp/cpu.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>

#include <string.h>

int metro_audio_offset_ms = 0;
int metro_video_offset_ms = 0;

#if METRO_HAS_AUDIO_OFFSET
void METRO_REAL(METRO_FN_SCORE_START)(void);
void METRO_WRAP(METRO_FN_SCORE_START)(void) {
    uint32_t sp = psp_cpu.r[PSP_REG_A0];
    const int first_start = psp_read32(sp + METRO_SP_OFF_STARTED) == 0; /* not a pause/resume */
    int eff_offset = metro_audio_offset_ms;
    if (first_start) {
        if (!metro_calibrate_in_stage()) metro_bsplay_on_start(sp);
        metro_calibrate_on_score_start(sp, &eff_offset);
    }
    int fresh = eff_offset != 0 && first_start;
    METRO_REAL(METRO_FN_SCORE_START)();
    if (!fresh) return;
    uint32_t t = sp + METRO_SP_OFF_TIMER;
    if (eff_offset > 0) {
        float left = (float)eff_offset;
        uint32_t bits;
        memcpy(&bits, &left, sizeof bits);
        psp_write32(t + METRO_TIMER_OFF_LEFT, bits);
    } else {
        psp_write32(t + METRO_TIMER_OFF_LAST_MS, psp_read32(t + METRO_TIMER_OFF_LAST_MS) + (uint32_t)eff_offset);
    }
    psp_log("av_offset: score %s %d ms at song start\n", eff_offset > 0 ? "delayed" : "advanced",
            eff_offset < 0 ? -eff_offset : eff_offset);
}
#endif

#if defined(METRO_FN_PANEL_RENDER) && defined(METRO_PANEL_OFF_CUR_TICK)
static float read_f32(uint32_t addr) {
    uint32_t bits = psp_read32(addr);
    float f;
    memcpy(&f, &bits, sizeof f);
    return f;
}

void METRO_REAL(METRO_FN_PANEL_RENDER)(void);
void METRO_WRAP(METRO_FN_PANEL_RENDER)(void) {
    const int off = metro_calibrate_effective_video_offset();
    const uint32_t panel = psp_cpu.r[PSP_REG_A0];
    if (off == 0 || psp_read32(METRO_SCENE_WORD) != METRO_SCENE_MAINGAME ||
        panel < 0x08000000u || panel >= 0x0A000000u ||
        !psp_mem_ptr(panel + METRO_PANEL_OFF_CUR_TICK, 4)) {
        METRO_REAL(METRO_FN_PANEL_RENDER)();
        return;
    }
    const uint32_t app = psp_read32(METRO_APP_PTR);
    float bpm = 0.0f;
    if (app >= 0x08000000u && app < 0x0A000000u && psp_mem_ptr(app + METRO_MG_OFF_BPM_CUR, 4)) {
        bpm = read_f32(app + METRO_MG_OFF_BPM_CUR);
        if (!(bpm >= 20.0f && bpm <= 1000.0f)) bpm = read_f32(app + METRO_MG_OFF_BPM_BASE);
    }
    const uint32_t saved = psp_read32(panel + METRO_PANEL_OFF_CUR_TICK);
    const uint32_t shifted = metro_video_offset_shift_tick(saved, off, bpm);
    if (shifted != saved) psp_write32(panel + METRO_PANEL_OFF_CUR_TICK, shifted);
    METRO_REAL(METRO_FN_PANEL_RENDER)();
    if (shifted != saved) psp_write32(panel + METRO_PANEL_OFF_CUR_TICK, saved);
}
#endif
