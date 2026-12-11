/* Unit test for the tribute timeline (alpha by time). */
#undef NDEBUG
#include "../game/tribute_calc.h"

#include <assert.h>
#include <stdio.h>

int main(void) {
    int prev, t;
    assert(metro_tribute_alpha(-5) == 0 && metro_tribute_alpha(0) == 0 && metro_tribute_alpha(METRO_TRIBUTE_DELAY_MS) == 0);
    assert(metro_tribute_alpha(METRO_TRIBUTE_DELAY_MS + METRO_TRIBUTE_IN_MS / 2) == 127);
    assert(metro_tribute_alpha(METRO_TRIBUTE_DELAY_MS + METRO_TRIBUTE_IN_MS) == 255);
    assert(metro_tribute_alpha(METRO_TRIBUTE_DELAY_MS + METRO_TRIBUTE_IN_MS + METRO_TRIBUTE_HOLD_MS - 1) == 255);
    assert(metro_tribute_alpha(METRO_TRIBUTE_DELAY_MS + METRO_TRIBUTE_IN_MS + METRO_TRIBUTE_HOLD_MS) == 255);
    assert(metro_tribute_alpha(METRO_TRIBUTE_DELAY_MS + METRO_TRIBUTE_IN_MS + METRO_TRIBUTE_HOLD_MS + METRO_TRIBUTE_OUT_MS) == 0);
    assert(metro_tribute_alpha(METRO_TRIBUTE_TOTAL_MS - 1) == 0 && metro_tribute_alpha(100000) == 0);
    /* rises, then falls, never leaves 0..255 */
    prev = 0;
    for (t = 0; t < METRO_TRIBUTE_DELAY_MS + METRO_TRIBUTE_IN_MS; t++) { int a = metro_tribute_alpha(t); assert(a >= prev && a <= 255); prev = a; }
    for (; t < METRO_TRIBUTE_TOTAL_MS; t++) { int a = metro_tribute_alpha(t); assert(a >= 0 && a <= 255); if (t > METRO_TRIBUTE_TOTAL_MS - METRO_TRIBUTE_TAIL_MS) assert(a == 0); }
    puts("tribute: ok");
    return 0;
}
