/* Unit tests for calibration statistics (median + MAD outlier rejection) and 4B calibration song. */
#undef NDEBUG
#include "../game/av_offset.h"
#include "../game/calibrate.h"
#include "../game/calib_song.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    /* 1. Pure median + outlier rejection */
    {
        const int samples[] = { 42, 46, 44, 240, 45, 43, -180, 47, 45, 44 };
        int med = 0, spread = 0, used = 0;
        assert(metro_calib_compute_median_ms(samples, 10, &med, &spread, &used) == 1);
        assert(med >= 44 && med <= 45);
        assert(used == 8);
        assert(spread <= 3);
    }
    {
        const int too_few[] = { 10, 20, 30 };
        int med = 99;
        assert(metro_calib_compute_median_ms(too_few, 3, &med, NULL, NULL) == 0);
        assert(med == 99);
    }

    /* A late tap keeps its sign up to the largest configurable audio offset (Bluetooth: 280 ms must not read as -220) */
    for (int lat = -100; lat <= METRO_AUDIO_OFFSET_MAX; lat += 20) {
        int s[8], med = 0;
        for (int i = 0; i < 8; i++) {
            const double t = (4 + i) * (double)METRO_CALIB_BEAT_MS + lat + (i % 3 - 1) * 15;
            s[i] = (int)(t - metro_calib_tap_beat(t) * (double)METRO_CALIB_BEAT_MS);
        }
        assert(metro_calib_compute_median_ms(s, 8, &med, NULL, NULL) == 1);
        if (abs(med - lat) > 15) fprintf(stderr, "latency %d ms read as %d ms\n", lat, med);
        assert(abs(med - lat) <= 15);
    }

    /* 2. 4B calibration chart validity & non-silent audio synthesis */
    {
        int n = 0;
        const metro_calib_note *notes = metro_calib_chart(&n);
        assert(notes != NULL && n >= 40);
        for (int i = 0; i < n; i++) {
            assert(notes[i].lane >= 0 && notes[i].lane < 4);
            assert(notes[i].time_ms >= 2000 && notes[i].time_ms <= METRO_CALIB_SONG_LEN_MS);
            if (i > 0) assert(notes[i].time_ms >= notes[i - 1].time_ms);
        }

        int16_t pcm[512 * 2];
        metro_calib_synth_click(pcm, 512, 0);
        int click_nz = 0;
        for (int i = 0; i < 512 * 2; i++) if (pcm[i] != 0) click_nz++;
        assert(click_nz > 50);

        metro_calib_keysynth ks;
        metro_calib_keysynth_reset(&ks);
        metro_calib_keysynth_trigger(&ks, 1);
        metro_calib_song_render(pcm, 512, (uint64_t)METRO_CALIB_SR * 2u, &ks);
        int song_nz = 0;
        for (int i = 0; i < 512 * 2; i++) if (pcm[i] != 0) song_nz++;
        assert(song_nz > 200);
    }

    /* 3. A/V sync invariant: audio_offset = L_audio + L_input, video_offset = L_video + L_input
     * aligns visual note arrival (t_see) with heard audio (t_hear = B + L_audio) within 1 tick. */
    {
        const double bpm = METRO_CALIB_BPM;
        const int L_audio = 80, L_video = 30, L_input = 15;
        const int audio_offset = L_audio + L_input;
        const int video_offset = L_video + L_input;
        const double beat_ms = 2000.0;
        const uint32_t note_tick = (uint32_t)llround(beat_ms * bpm * 192.0 / 60000.0);
        const double t_hear = beat_ms + (double)L_audio;
        /* The frame seen on the display at t_hear was rendered L_video ms earlier, when ScorePlayer had been delayed by audio_offset ms */
        const double sp_ms = (t_hear - (double)L_video) - (double)audio_offset;
        const uint32_t cur_tick = (uint32_t)llround(sp_ms * bpm * 192.0 / 60000.0);
        /* Panel::Render shifts cur_tick by video_offset; note appears on the judgment line at t_hear when vis_tick == note_tick */
        const uint32_t vis_at_hear = metro_video_offset_shift_tick(cur_tick, video_offset, (float)bpm);
        const int64_t tick_err = (int64_t)vis_at_hear - (int64_t)note_tick;
        assert(tick_err >= -1 && tick_err <= 1);
    }

    puts("calibrate: ok");
    return 0;
}
