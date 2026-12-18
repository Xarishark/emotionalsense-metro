/* Unit test for --audio-offset (-200..300), --video-offset (-200..200), and visual tick shift. */
#undef NDEBUG
#include "../game/av_offset.h"

#include <assert.h>
#include <stdio.h>

int main(void) {
    int v = 77;
    assert(metro_audio_offset_parse("0", &v) == 1 && v == 0);
    assert(metro_audio_offset_parse("50", &v) == 1 && v == 50);
    assert(metro_audio_offset_parse("-50", &v) == 1 && v == -50);
    assert(metro_audio_offset_parse("300", &v) == 1 && v == 300);
    assert(metro_audio_offset_parse("-200", &v) == 1 && v == -200);
    v = 77;
    assert(metro_audio_offset_parse("301", &v) == 0 && v == 77);
    assert(metro_audio_offset_parse("-201", &v) == 0);
    assert(metro_audio_offset_parse("1.5", &v) == 0);
    assert(metro_audio_offset_parse("abc", &v) == 0);
    assert(metro_audio_offset_parse("", &v) == 0);
    assert(metro_audio_offset_parse(NULL, &v) == 0);
    assert(v == 77);

    assert(metro_video_offset_parse("0", &v) == 1 && v == 0);
    assert(metro_video_offset_parse("200", &v) == 1 && v == 200);
    assert(metro_video_offset_parse("-200", &v) == 1 && v == -200);
    v = 55;
    assert(metro_video_offset_parse("201", &v) == 0 && v == 55);
    assert(metro_video_offset_parse("-201", &v) == 0 && v == 55);

    /* At 120 BPM, 1 beat = 500 ms = 192 ticks, so +125 ms = +48 ticks, -125 ms = -48 ticks. */
    assert(metro_video_offset_shift_tick(1000u, 0, 120.0f) == 1000u);
    assert(metro_video_offset_shift_tick(1000u, 125, 120.0f) == 1048u);
    assert(metro_video_offset_shift_tick(1000u, -125, 120.0f) == 952u);
    assert(metro_video_offset_shift_tick(20u, -125, 120.0f) == 0u);
    assert(metro_video_offset_shift_tick(1000u, 50, 0.0f) == 1000u);
    puts("av_offset: ok");
    return 0;
}
