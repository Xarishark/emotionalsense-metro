/* av_offset.h -- Optional score delay against the music (--audio-offset, ms). */
#pragma once

#include <stdlib.h>

#define METRO_AUDIO_OFFSET_MAX 200

/* >0 delays notes and Judge against the BGM (use when the sound arrives late), <0 advances them. Default 0. */
extern int metro_audio_offset_ms;

/* Whole milliseconds in -200..200 (optional sign). Returns 1 and sets *out, else 0 and leaves *out alone. */
static inline int metro_audio_offset_parse(const char *s, int *out) {
    char *end = NULL;
    long v;
    if (!s || !*s) return 0;
    v = strtol(s, &end, 10);
    if (*end != '\0' || v < -METRO_AUDIO_OFFSET_MAX || v > METRO_AUDIO_OFFSET_MAX) return 0;
    *out = (int)v;
    return 1;
}
