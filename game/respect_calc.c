/* respect_calc.c -- pure (dependency-free) Respect formulas, unit-tested by tests/test_respect_calc.c. */
#include "score.h"
#include "speed.h"

#include <stdint.h>

/* ---- Pure 64-bit Respect score calculation ---- */

uint32_t metro_score_calc_weights(uint64_t weighted_sum, uint32_t total_notes) {
    if (total_notes == 0u) return 0u;
    uint64_t num = weighted_sum * 10000ULL + (uint64_t)(total_notes / 2u);
    uint64_t val = num / (uint64_t)total_notes;
    return val > 1000000ULL ? 1000000u : (uint32_t)val;
}

uint32_t metro_score_calc_counts(const uint32_t counts[14], uint64_t *out_sum, uint32_t *out_total) {
    static const uint32_t weights[14] = {
        0u,   /* [0] unused */
        0u,   /* [1] BREAK */
        1u,   /* [2] MAX 1% */
        10u,  /* [3] MAX 10% */
        20u,  /* [4] MAX 20% */
        30u,  /* [5] MAX 30% */
        40u,  /* [6] MAX 40% */
        50u,  /* [7] MAX 50% */
        60u,  /* [8] MAX 60% */
        70u,  /* [9] MAX 70% */
        80u,  /* [10] MAX 80% */
        90u,  /* [11] MAX 90% */
        100u, /* [12] MAX 100% */
        0u    /* [13] unused */
    };
    uint64_t sum = 0;
    uint32_t total = 0;
    for (int i = 1; i <= 12; i++) {
        sum += (uint64_t)counts[i] * (uint64_t)weights[i];
        total += counts[i];
    }
    if (out_sum) *out_sum = sum;
    if (out_total) *out_total = total;
    return metro_score_calc_weights(sum, total);
}

/* ---- Auto Velocity target ---- */

float metro_speed_calc_target(int tenths, float bpm, float base_scale) {
    if (tenths < 10) tenths = 10;
    if (tenths > 80) tenths = 80;
    if (bpm < 20.0f || bpm > 1000.0f) return 0.0f;
    if (base_scale < 0.05f || base_scale > 10.0f) base_scale = 1.0f;
    float t = base_scale * ((float)tenths / 10.0f) * (100.0f / bpm);
    if (t < 0.05f) t = 0.05f;
    if (t > 60.0f) t = 60.0f;
    return t;
}


uint32_t metro_newrecord_hud_record(int respect_active, uint32_t record) {
    return (respect_active || record == 0u) ? 0x7FFFFFFFu : record;
}

/* ---- Judgment windows ---- */

/* portable3: our own rule, inspired by DJMAX Portable 3 */
int32_t metro_judge_p3_max100(int32_t max100, int32_t max90) {
    if (max100 <= 0 || max90 <= max100 || max90 > 1000) return max100;   /* not a loaded Judge */
    const int32_t wide = max90 * 9 / 10;    /* MAX 100% gets 90% of the game's own MAX 90% window */
    return wide > max100 ? wide : max100;
}

/* respect: DJMAX Respect V's Normal windows in ms, 1% first, MAX 100% last (fan reverse engineering, ccccclovemiku.xyz/zh/note-4).
 * The game multiplies its table by the difficulty factor and truncates: each entry is the smallest value that comes out as the wanted
 * ticks (192 a beat). The game also asks this table about 12 unfactored ticks and expects MAX 100%. */
int metro_judge_respect_windows(float bpm, float factor, int32_t out[METRO_JUDGE_WINDOWS]) {
    static const int ms[METRO_JUDGE_WINDOWS] = { 170, 160, 150, 140, 130, 120, 110, 93, 76, 59, 42 };
    if (!(bpm >= 20.0f && bpm <= 1000.0f) || !(factor > 0.2f && factor < 3.0f)) return 0;
    for (int i = METRO_JUDGE_WINDOWS - 1; i >= 0; i--) {
        const int32_t ticks = (int32_t)((float)ms[i] * bpm * 0.0032f + 0.001f);
        int32_t v = (int32_t)((float)ticks / factor);
        while ((int32_t)((float)v * factor) < ticks) v++;
        const int32_t least = i == METRO_JUDGE_WINDOWS - 1 ? 12 : out[i + 1];
        out[i] = v > least ? v : least;
    }
    return 1;
}
