/* Unit test for --audio-offset parsing (range -200..200, whole ms). */
#undef NDEBUG
#include "../game/av_offset.h"

#include <assert.h>
#include <stdio.h>

int main(void) {
    int v = 77;
    assert(metro_audio_offset_parse("0", &v) == 1 && v == 0);
    assert(metro_audio_offset_parse("50", &v) == 1 && v == 50);
    assert(metro_audio_offset_parse("-50", &v) == 1 && v == -50);
    assert(metro_audio_offset_parse("200", &v) == 1 && v == 200);
    assert(metro_audio_offset_parse("-200", &v) == 1 && v == -200);
    v = 77;
    assert(metro_audio_offset_parse("201", &v) == 0 && v == 77);
    assert(metro_audio_offset_parse("-201", &v) == 0);
    assert(metro_audio_offset_parse("1.5", &v) == 0);
    assert(metro_audio_offset_parse("abc", &v) == 0);
    assert(metro_audio_offset_parse("", &v) == 0);
    assert(metro_audio_offset_parse(NULL, &v) == 0);
    assert(v == 77);
    puts("av_offset: ok");
    return 0;
}
