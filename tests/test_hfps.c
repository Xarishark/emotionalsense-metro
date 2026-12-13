/* Unit test for High-FPS option parsing and CE-KR lane motion formula. */
#undef NDEBUG
#include "../game/edition.h"
#include "../game/hfps.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void) {
    int mode = -99, rate = -99;
    assert(metro_hfps_parse("auto", &mode, &rate) == 1 && mode == -1 && rate == 0);
    assert(metro_hfps_parse("off", &mode, &rate)  == 1 && mode == 0  && rate == 0);
    assert(metro_hfps_parse("on", &mode, &rate)   == 1 && mode == 1  && rate == 0);
    assert(metro_hfps_parse("120", &mode, &rate)  == 1 && mode == 1  && rate == 120);
    assert(metro_hfps_parse("144", &mode, &rate)  == 1 && mode == 1  && rate == 144);
    assert(metro_hfps_parse("60", &mode, &rate)   == 0);
    assert(metro_hfps_parse("bogus", &mode, &rate)== 0);

    psp_hfps_motion mo;
#if !METRO_HAS_HFPS_MOTION
    assert(metro_hfps_calc_motion(0u, 1u, 120.0f, 1.0f, &mo) == 0); /* an edition without the lane motion never reports any */
    puts("hfps: ok (parse only)");
    return 0;
#else
    /* Inactive outside MainGame or when paused/stopped */
    assert(metro_hfps_calc_motion(METRO_SCENE_TITLE, 1u, 120.0f, 1.0f, &mo) == 0);
    assert(metro_hfps_calc_motion(METRO_SCENE_MAINGAME, 0u, 120.0f, 1.0f, &mo) == 0);
    assert(metro_hfps_calc_motion(METRO_SCENE_MAINGAME, 2u, 120.0f, 1.0f, &mo) == 0);
    assert(metro_hfps_calc_motion(METRO_SCENE_MAINGAME, 1u, 0.0f, 1.0f, &mo) == 0);

    /* 120 BPM @ 1.0x -> 120/60 * 48 * 1.0 / 59.94 = 1.6016 px/vb */
    assert(metro_hfps_calc_motion(METRO_SCENE_MAINGAME, 1u, 120.0f, 1.0f, &mo) == 1);
    assert(fabsf(mo.vy - (2.0f * METRO_LANE_K / 59.94f)) < 1e-4f);
    assert(fabsf(mo.line_y - METRO_LANE_LINE_Y) < 1e-4f);

    /* 150 BPM @ 2.0x -> 150/60 * 48 * 2.0 / 59.94 = 4.0040 px/vb */
    assert(metro_hfps_calc_motion(METRO_SCENE_MAINGAME, 1u, 150.0f, 2.0f, &mo) == 1);
    assert(fabsf(mo.vy - (2.5f * METRO_LANE_K * 2.0f / 59.94f)) < 1e-4f);
    assert(fabsf(mo.line_y - METRO_LANE_LINE_Y) < 1e-4f);

    puts("hfps: ok");
    return 0;
#endif
}
