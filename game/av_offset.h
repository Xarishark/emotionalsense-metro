/* av_offset.h -- Optional score delay (--audio-offset, ms) and visual note shift (--video-offset, ms). */
#pragma once

#include <stdint.h>
#include <stdlib.h>

#define METRO_AUDIO_OFFSET_MIN (-200)
#define METRO_AUDIO_OFFSET_MAX 300
#define METRO_VIDEO_OFFSET_MIN (-200)
#define METRO_VIDEO_OFFSET_MAX 200

/* >0 delays notes and Judge against the BGM (use when the sound arrives late), <0 advances them. Default 0. */
extern int metro_audio_offset_ms;

/* >0 draws notes earlier on the lane (compensates display latency) without shifting Judge or audio. Default 0. */
extern int metro_video_offset_ms;

static inline int metro_offset_parse_range(const char *s, int min_ms, int max_ms, int *out) {
    char *end = NULL;
    long v;
    if (!s || !*s) return 0;
    v = strtol(s, &end, 10);
    if (*end != '\0' || v < min_ms || v > max_ms) return 0;
    *out = (int)v;
    return 1;
}

/* Whole milliseconds in -200..300 (optional sign). Returns 1 and sets *out, else 0 and leaves *out alone. */
static inline int metro_audio_offset_parse(const char *s, int *out) {
    return metro_offset_parse_range(s, METRO_AUDIO_OFFSET_MIN, METRO_AUDIO_OFFSET_MAX, out);
}

/* Whole milliseconds in -200..200 (optional sign). Returns 1 and sets *out, else 0 and leaves *out alone. */
static inline int metro_video_offset_parse(const char *s, int *out) {
    return metro_offset_parse_range(s, METRO_VIDEO_OFFSET_MIN, METRO_VIDEO_OFFSET_MAX, out);
}

/* Shifts Panel::cur_tick visually by video_offset_ms at the active BPM (192 ticks/beat), clamped at 0. */
static inline uint32_t metro_video_offset_shift_tick(uint32_t cur_tick, int video_offset_ms, float bpm) {
    if (video_offset_ms == 0 || !(bpm >= 20.0f && bpm <= 1000.0f)) return cur_tick;
    double d = (double)video_offset_ms * (double)bpm * 192.0 / 60000.0;
    int64_t delta = (int64_t)(d >= 0.0 ? d + 0.5 : d - 0.5);
    int64_t shifted = (int64_t)cur_tick + delta;
    return shifted < 0 ? 0u : (uint32_t)shifted;
}
