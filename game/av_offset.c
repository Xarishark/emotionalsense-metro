/* av_offset.c -- --audio-offset: delays (or advances) the ScorePlayer against the BGM, once per song start.
 * The score timer integrates clock deltas, so a constant clock shift cancels out; the shift is instead written into the
 * timer state right after Start resets it: ms-left-to-next-tick = +offset (delay) or last-clock -= |offset| (advance). */
#include "edition.h"
#include "av_offset.h"
#include "bsplay.h"

#include <psprecomp/cpu.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>

#include <string.h>

int metro_audio_offset_ms = 0;

#if METRO_HAS_AUDIO_OFFSET
void METRO_REAL(METRO_FN_SCORE_START)(void);
void METRO_WRAP(METRO_FN_SCORE_START)(void) {
    uint32_t sp = psp_cpu.r[PSP_REG_A0];
    const int first_start = psp_read32(sp + METRO_SP_OFF_STARTED) == 0; /* not a pause/resume */
    int fresh = metro_audio_offset_ms != 0 && first_start;
    if (first_start) metro_bsplay_on_start(sp);
    METRO_REAL(METRO_FN_SCORE_START)();
    if (!fresh) return;
    uint32_t t = sp + METRO_SP_OFF_TIMER;
    if (metro_audio_offset_ms > 0) {
        float left = (float)metro_audio_offset_ms;
        uint32_t bits;
        memcpy(&bits, &left, sizeof bits);
        psp_write32(t + METRO_TIMER_OFF_LEFT, bits);
    } else {
        psp_write32(t + METRO_TIMER_OFF_LAST_MS, psp_read32(t + METRO_TIMER_OFF_LAST_MS) + (uint32_t)metro_audio_offset_ms);
    }
    psp_log("av_offset: score %s %d ms at song start\n", metro_audio_offset_ms > 0 ? "delayed" : "advanced",
            metro_audio_offset_ms < 0 ? -metro_audio_offset_ms : metro_audio_offset_ms);
}
#endif
