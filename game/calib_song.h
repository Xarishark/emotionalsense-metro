/* calib_song.h -- Original synthesized 4B song and chart exclusively for A/V calibration (zero game assets). */
#ifndef METRO_CALIB_SONG_H
#define METRO_CALIB_SONG_H

#include <stdint.h>

#define METRO_CALIB_SR          44100
#define METRO_CALIB_BPM         120.0f
#define METRO_CALIB_BEAT_MS     500
#define METRO_CALIB_SONG_LEN_MS 34000

typedef struct {
    int time_ms;   /* exact hit time in ms from song start (0..METRO_CALIB_SONG_LEN_MS) */
    int lane;      /* 0..3 (Left, Up, Triangle, Circle) */
    int hold_ms;   /* 0 for tap note, >0 for hold note */
} metro_calib_note;

typedef struct {
    float phase[8];
    float freq[8];
    float env[8];
} metro_calib_keysynth;

/* Returns the sorted 4B calibration chart and writes its note count to *out_count. */
const metro_calib_note *metro_calib_chart(int *out_count);

/* Renders 44.1 kHz stereo metronome clicks at 120 BPM (accent on beat 1 of 4). */
void metro_calib_synth_click(int16_t *out, int frames, uint64_t sample_pos);

/* Resets and triggers short harmonic keysounds for the 4 lanes. */
void metro_calib_keysynth_reset(metro_calib_keysynth *ks);
void metro_calib_keysynth_trigger(metro_calib_keysynth *ks, int lane);

/* Renders the original 4B calibration backing track + active keysounds at 44.1 kHz stereo. */
void metro_calib_song_render(int16_t *out, int frames, uint64_t sample_pos, metro_calib_keysynth *ks);

#endif
