/* Unit test for the pure Respect formulas (score 64-bit, Auto Velocity target). */
#undef NDEBUG
#include "../game/score.h"
#include "../game/speed.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void) {
    uint64_t sum; uint32_t total;
    uint32_t c[14] = {0};

    c[12] = 1000;                                   /* all MAX 100% */
    assert(metro_score_calc_counts(c, &sum, &total) == 1000000u && sum == 100000u && total == 1000u);

    c[12] = 0; c[1] = 50;                           /* all BREAK */
    assert(metro_score_calc_counts(c, &sum, &total) == 0u);

    c[1] = 0; c[12] = 1; c[1] = 2;                  /* 100 / (100*3) -> 333333.33 -> 333333 */
    assert(metro_score_calc_counts(c, &sum, &total) == 333333u);

    c[1] = 0; c[12] = 1; c[2] = 1;                  /* (100+1)/(200) = 0.505 */
    assert(metro_score_calc_counts(c, &sum, &total) == 505000u);

    c[2] = 0; c[12] = 1; c[3] = 1; c[1] = 1;        /* (100+10+0)/300 -> 366666.67 -> 366667 (rounded, not truncated) */
    assert(metro_score_calc_counts(c, &sum, &total) == 366667u);

    assert(metro_newrecord_hud_record(1, 60402u) == 0x7FFFFFFFu);   /* respect: never */
    assert(metro_newrecord_hud_record(1, 0u) == 0x7FFFFFFFu);
    assert(metro_newrecord_hud_record(0, 0u) == 0x7FFFFFFFu);       /* original, no previous record: never */
    assert(metro_newrecord_hud_record(0, 60402u) == 60402u);        /* original with record: as the game */

    assert(metro_score_calc_weights(0, 0) == 0u);   /* no notes */
    /* 64-bit: 4,000,000 notes at 100% must not overflow 32 bits */
    assert(metro_score_calc_weights(400000000ULL, 4000000u) == 1000000u);

    /* Auto Velocity: same apparent speed regardless of BPM; 2.0 at 100 BPM == 2x base. */
    assert(fabsf(metro_speed_calc_target(20, 100.0f, 1.0f) - 2.0f) < 1e-4f);
    assert(fabsf(metro_speed_calc_target(20, 200.0f, 1.0f) - 1.0f) < 1e-4f);
    assert(fabsf(metro_speed_calc_target(25, 120.0f, 1.0f) - 2.5f * 100.0f / 120.0f) < 1e-4f);
    assert(metro_speed_calc_target(20, 5.0f, 1.0f) == 0.0f);   /* invalid BPM */
    assert(metro_speed_calc_target(1, 100.0f, 1.0f) == 1.0f);  /* clamped to 1.0 */
    puts("respect_calc: ok");
    return 0;
}
