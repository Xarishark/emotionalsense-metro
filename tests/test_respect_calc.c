/* Unit test for the pure Respect formulas (score 64-bit, Auto Velocity target). */
#undef NDEBUG
#include "../game/score.h"
#include "../game/speed.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static void judge_windows(void) {
    assert(metro_judge_p3_max100(15, 26) == 23);      /* 2B/4B/5B */
    assert(metro_judge_p3_max100(15, 24) == 21);      /* 6B and FX: stays below MAX 90% */
    assert(metro_judge_p3_max100(23, 26) == 23);      /* running it again changes nothing */
    assert(metro_judge_p3_max100(25, 26) == 25);      /* never narrows */
    assert(metro_judge_p3_max100(0, 0) == 0);         /* Judge not loaded yet */
    assert(metro_judge_p3_max100(15, 65535) == 15);

    int32_t w[METRO_JUDGE_WINDOWS];
    assert(metro_judge_respect_windows(150.0f, 1.0f, w));
    assert(w[10] == 20 && w[9] == 28 && w[0] == 81);  /* 42, 59 and 170 ms at 150 BPM */
    assert(metro_judge_respect_windows(150.0f, 0.9f, w));
    assert((int)(w[10] * 0.9f) == 20 && (int)((w[10] - 1) * 0.9f) < 20);   /* what the game computes from it */
    assert(metro_judge_respect_windows(60.0f, 1.4f, w));
    assert(w[10] == 12);                              /* the unfactored 12-tick question still answers MAX 100% */
    for (int i = 0; i + 1 < METRO_JUDGE_WINDOWS; i++) assert(w[i] >= w[i + 1]);
    assert(!metro_judge_respect_windows(0.0f, 0.9f, w) && !metro_judge_respect_windows(150.0f, 0.0f, w));
}

int main(void) {
    judge_windows();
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
