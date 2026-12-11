/* tribute_calc.h -- timeline of the Supersonic tribute, a pure function of the time since the ScorePlayer ended (ms).
 * Measured on the Respect clip (docs/tribute.md): black, text fades in, stays, fades out, black, then the result. */
#pragma once

#define METRO_TRIBUTE_DELAY_MS 350   /* black before the text starts to fade in */
#define METRO_TRIBUTE_IN_MS    1300
#define METRO_TRIBUTE_HOLD_MS  2150
#define METRO_TRIBUTE_OUT_MS   900
#define METRO_TRIBUTE_TAIL_MS  500   /* black after the text, before the result */
#define METRO_TRIBUTE_TOTAL_MS (METRO_TRIBUTE_DELAY_MS + METRO_TRIBUTE_IN_MS + METRO_TRIBUTE_HOLD_MS + \
                                METRO_TRIBUTE_OUT_MS + METRO_TRIBUTE_TAIL_MS)

/* Text opacity 0..255 at `t_ms` since the end of the score. */
static inline int metro_tribute_alpha(int t_ms) {
    int t = t_ms - METRO_TRIBUTE_DELAY_MS;
    if (t <= 0) return 0;
    if (t < METRO_TRIBUTE_IN_MS) return t * 255 / METRO_TRIBUTE_IN_MS;
    t -= METRO_TRIBUTE_IN_MS;
    if (t < METRO_TRIBUTE_HOLD_MS) return 255;
    t -= METRO_TRIBUTE_HOLD_MS;
    if (t < METRO_TRIBUTE_OUT_MS) return 255 - t * 255 / METRO_TRIBUTE_OUT_MS;
    return 0;
}
