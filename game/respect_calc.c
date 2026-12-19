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

/* ---- Judgment windows: our "respect" rule ---- */

int32_t metro_judge_respect_max100(int32_t max100, int32_t max90) {
    if (max100 <= 0 || max90 <= max100 || max90 > 1000) return max100;   /* not a loaded Judge */
    const int32_t wide = max90 * 9 / 10;    /* MAX 100% gets 90% of the game's own MAX 90% window */
    return wide > max100 ? wide : max100;
}
