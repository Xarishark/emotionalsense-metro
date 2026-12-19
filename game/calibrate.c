/* calibrate.c -- In-engine Audio, Video and Input Calibration inside native MainGame (CE & BS). */
#define _POSIX_C_SOURCE 200112L
#include "calibrate.h"
#include "calib_song.h"

#include <math.h>
#include <stdlib.h>

/* Audio stage: the window is one beat wide and lopsided, latency only delays a tap, up to METRO_AUDIO_OFFSET_MAX (300 ms). */
#define CAL_TAP_EARLY_MS 150

int metro_calib_tap_beat(double ms) {
    return (int)floor((ms + CAL_TAP_EARLY_MS) / (double)METRO_CALIB_BEAT_MS);
}

static int cmp_int(const void *a, const void *b) {
    int va = *(const int *)a, vb = *(const int *)b;
    return (va > vb) - (va < vb);
}

static int median_sorted(const int *a, int n) {
    if (n <= 0) return 0;
    if (n & 1) return a[n / 2];
    int s = a[n / 2 - 1] + a[n / 2];
    return s >= 0 ? (s + 1) / 2 : (s - 1) / 2;
}

int metro_calib_compute_median_ms(const int *samples, int n, int *out_median_ms, int *out_spread_ms, int *out_used) {
    int buf[64], dev[64], filt[64];
    int m = 0;
    if (!samples || n <= 0) return 0;
    for (int i = 0; i < n && m < 64; i++) {
        if (samples[i] >= -260 && samples[i] <= 360) buf[m++] = samples[i];
    }
    if (m < 4) return 0;
    qsort(buf, (size_t)m, sizeof(int), cmp_int);
    int med0 = median_sorted(buf, m);
    for (int i = 0; i < m; i++) dev[i] = abs(buf[i] - med0);
    qsort(dev, (size_t)m, sizeof(int), cmp_int);
    int mad = median_sorted(dev, m);
    int thresh = (mad * 5) / 2;
    if (thresh < 45) thresh = 45;

    int k = 0;
    for (int i = 0; i < m; i++) {
        if (abs(buf[i] - med0) <= thresh) filt[k++] = buf[i];
    }
    if (k < 3) {
        for (int i = 0; i < m; i++) filt[i] = buf[i];
        k = m;
    }
    int med = median_sorted(filt, k);
    for (int i = 0; i < k; i++) dev[i] = abs(filt[i] - med);
    qsort(dev, (size_t)k, sizeof(int), cmp_int);
    if (out_median_ms) *out_median_ms = med;
    if (out_spread_ms) *out_spread_ms = median_sorted(dev, k);
    if (out_used) *out_used = k;
    return 1;
}

#ifndef METRO_CALIB_PURE_ONLY

#include "av_offset.h"
#include "calib_song.h"
#include "dialog.h"
#include "edition.h"
#include "mfont.h"
#include "opt_json.h"
#include "overlay.h"

#include <psprecomp/audio_hist.h>
#include <psprecomp/cpu.h>
#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>
#include <psprecomp/window.h>

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#define PAD_START    0x0008u
#define PAD_UP       0x0010u
#define PAD_RIGHT    0x0020u
#define PAD_DOWN     0x0040u
#define PAD_LEFT     0x0080u
#define PAD_LT       0x0100u
#define PAD_RT       0x0200u
#define PAD_TRIANGLE 0x1000u
#define PAD_CIRCLE   0x2000u
#define PAD_CROSS    0x4000u
#define PAD_SQUARE   0x8000u
#define PAD_CONFIRM  (METRO_NATIVE_CONFIRM_CROSS ? PAD_CROSS : PAD_CIRCLE)
#define PAD_CANCEL   (METRO_NATIVE_CONFIRM_CROSS ? PAD_CIRCLE : PAD_CROSS)
#define PAD_ANY_TAP  (PAD_LEFT | PAD_UP | PAD_TRIANGLE | PAD_CIRCLE | PAD_CROSS | PAD_SQUARE | PAD_DOWN | PAD_RIGHT)

#define CAL_WARMUP_BEATS  4
#define CAL_MEASURE_BEATS 16
#define CAL_TOTAL_BEATS   (CAL_WARMUP_BEATS + CAL_MEASURE_BEATS)
#define CAL_AUDIO_CHUNK   256
#define CAL_MAX_NOTES     96

enum {
    CAL_NONE = 0,
    CAL_HUB,
    CAL_AUDIO,
    CAL_VIDEO,
    CAL_TEST,
    CAL_RESULT
};

enum {
    PHASE_NONE = 0,
    PHASE_LOADING,
    PHASE_RUNNING,
    PHASE_LEAVING
};

typedef struct {
    uint32_t tick;
    uint16_t length;
} cal_lane_ev;

static atomic_int g_state = CAL_NONE;
static atomic_int g_phase = PHASE_NONE;
static int g_from_launcher;
static int g_auto_req;
static int g_exit_code;
static char g_root[1100];

static int g_flow_full;
static int g_pending_stage;
static int g_row;
static int g_prev_btns;
static int g_cand_audio_ms;
static int g_cand_video_ms;
static int g_audio_spread, g_audio_used, g_has_audio_res;
static int g_video_spread, g_video_used, g_has_video_res;

static int g_samples[CAL_MEASURE_BEATS];
static int g_sample_n;
static int g_last_beat_recorded = -1;
static int g_last_tap_ms;
static int g_last_tap_valid;
static uint64_t g_pushed_samples;
static uint32_t g_end_tick;

/* Saved guest session bytes restored when returning to Title */
static int g_saved_valid;
static uint8_t g_saved_mode, g_saved_diff, g_saved_pat, g_saved_song, g_saved_stage;

/* Per-lane native calibration chart (lanes 3..6 -> index 0..3) */
static cal_lane_ev g_lane_ev[4][CAL_MAX_NOTES];
static int g_lane_n[4];
static int g_lane_base[4];
static int g_total_notes;
static uint32_t g_chart_seeded;

/* Live 4B test meter state */
static metro_calib_keysynth g_keysynth;
static int g_test_hits, g_test_max100, g_test_breaks, g_test_sum_err, g_test_last_err, g_test_has_err;
static int g_video_diag_frames;
static int g_video_diag_logged;

static int clamp_int(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static double sp_tick_to_ms(uint32_t sp_tick) {
    return (double)sp_tick * (double)METRO_CALIB_BEAT_MS / 192.0;
}

static uint32_t ms_to_tick(int ms) {
    if (ms <= 0) return 0u;
    return (uint32_t)llround((double)ms * 192.0 / (double)METRO_CALIB_BEAT_MS);
}

static void build_stage_chart(int target_stage) {
    memset(g_lane_n, 0, sizeof g_lane_n);
    if (target_stage == CAL_AUDIO) {
        g_end_tick = 0x3FFFFFFFu;
    } else if (target_stage == CAL_VIDEO) {
        for (int b = CAL_WARMUP_BEATS; b < CAL_TOTAL_BEATS; b++) {
            int idx = g_lane_n[1];
            if (idx < CAL_MAX_NOTES) {
                g_lane_ev[1][idx].tick = ms_to_tick(b * METRO_CALIB_BEAT_MS);
                g_lane_ev[1][idx].length = 6u;
                g_lane_n[1]++;
            }
        }
        g_end_tick = ms_to_tick(CAL_TOTAL_BEATS * METRO_CALIB_BEAT_MS + 400);
    } else if (target_stage == CAL_TEST) {
        int count = 0;
        const metro_calib_note *notes = metro_calib_chart(&count);
        for (int i = 0; i < count; i++) {
            int l = notes[i].lane;
            if (l < 0 || l >= 4) continue;
            int idx = g_lane_n[l];
            if (idx < CAL_MAX_NOTES) {
                g_lane_ev[l][idx].tick = ms_to_tick(notes[i].time_ms);
                g_lane_ev[l][idx].length = notes[i].hold_ms > 0 ? (uint16_t)ms_to_tick(notes[i].hold_ms) : 6u;
                g_lane_n[l]++;
            }
        }
        g_end_tick = ms_to_tick(METRO_CALIB_SONG_LEN_MS);
    }
    int base = 0;
    for (int l = 0; l < 4; l++) {
        g_lane_base[l] = base;
        base += g_lane_n[l];
    }
    g_total_notes = base;
    g_chart_seeded = 0;
}

static void save_session_bytes(void) {
    if (g_saved_valid) return;
    g_saved_mode = psp_read8(METRO_GAME_MODE_BYTE);
    g_saved_diff = psp_read8(METRO_GAME_DIFF_BYTE);
    g_saved_pat = psp_read8(METRO_GAME_PATTERN_BYTE);
    g_saved_song = psp_read8(METRO_GAME_SONG_BYTE);
    g_saved_stage = psp_read8(METRO_STAGE_INDEX_BYTE);
    g_saved_valid = 1;
}

static void restore_session_bytes(void) {
    if (!g_saved_valid) return;
    psp_write8(METRO_GAME_MODE_BYTE, g_saved_mode);
    psp_write8(METRO_GAME_DIFF_BYTE, g_saved_diff);
    psp_write8(METRO_GAME_PATTERN_BYTE, g_saved_pat);
    psp_write8(METRO_GAME_SONG_BYTE, g_saved_song);
    psp_write8(METRO_STAGE_INDEX_BYTE, g_saved_stage);
    g_saved_valid = 0;
}

static void pump_audio_stream(int is_song) {
    int16_t pcm[CAL_AUDIO_CHUNK * 2];
    uint32_t want = psp_audio_host_target_frames() + 512u;
    uint32_t queued = psp_audio_host_queued_frames();
    int guard = 0;
    while (queued < want && guard++ < 32) {
        if (is_song) metro_calib_song_render(pcm, CAL_AUDIO_CHUNK, g_pushed_samples, &g_keysynth);
        else metro_calib_synth_click(pcm, CAL_AUDIO_CHUNK, g_pushed_samples);
        psp_audio_host_push(pcm, CAL_AUDIO_CHUNK);
        g_pushed_samples += CAL_AUDIO_CHUNK;
        queued = psp_audio_host_queued_frames();
    }
}

static void pump_silence_stream(void) {
    int16_t zero[CAL_AUDIO_CHUNK * 2];
    memset(zero, 0, sizeof zero);
    uint32_t want = psp_audio_host_target_frames() + 256u;
    if (psp_audio_host_queued_frames() < want) psp_audio_host_push(zero, CAL_AUDIO_CHUNK);
}

static void launch_native_stage(int target_stage, int full_flow) {
    if (psp_read32(METRO_SCENE_WORD) == METRO_SCENE_MAINGAME && atomic_load(&g_phase) == PHASE_RUNNING) {
        uint32_t app = psp_read32(METRO_APP_PTR);
        if (app >= 0x08000000u && app < 0x0A000000u &&
            psp_mem_ptr(app + METRO_MG_OFF_SP + METRO_SP_OFF_STARTED, 4)) {
            g_pending_stage = target_stage;
            g_flow_full = full_flow;
            psp_audio_host_override(1);
            pump_silence_stream();
            atomic_store(&g_phase, PHASE_LEAVING);
            psp_write32(app + METRO_MG_OFF_SP + METRO_SP_OFF_STARTED, 0u);
            return;
        }
    }
    g_pending_stage = 0;
    save_session_bytes();
    g_flow_full = full_flow;
    g_sample_n = 0;
    g_last_beat_recorded = -1;
    g_last_tap_valid = 0;
    g_pushed_samples = 0;
    g_test_has_err = 0;
    g_video_diag_frames = 0;
    g_video_diag_logged = 0;
    if (target_stage == CAL_TEST) g_test_hits = g_test_breaks = g_test_max100 = g_test_sum_err = 0;
    metro_calib_keysynth_reset(&g_keysynth);
    build_stage_chart(target_stage);

    /* Configure native MainGame for 4B Freestyle on unlocked song shell */
    psp_write8(METRO_GAME_MODE_BYTE, 1u);
    psp_write8(METRO_GAME_DIFF_BYTE, 1u);    /* +6: pattern index (1 = 4k) */
    psp_write8(METRO_GAME_PATTERN_BYTE, 0u); /* +7: difficulty index (0 = nm) */
    psp_write8(METRO_GAME_SONG_BYTE, (uint8_t)METRO_CALIB_SONG_ID);
    psp_write8(METRO_STAGE_INDEX_BYTE, 0u);

    psp_log("calibrate: launch stage=%d full=%d end_tick=%u notes=%d,%d,%d,%d\n",
            target_stage, full_flow, g_end_tick,
            g_lane_n[0], g_lane_n[1], g_lane_n[2], g_lane_n[3]);
    psp_audio_host_override(1);
    pump_silence_stream();
    atomic_store(&g_state, target_stage);
    atomic_store(&g_phase, PHASE_LOADING);
    psp_write32(METRO_SCENE_NEXT_WORD, METRO_SCENE_MAINGAME);
    psp_write8(METRO_SCENE_REQUEST_BYTE, 1u);
}

static void return_to_result(void) {
    g_pending_stage = 0;
    psp_audio_host_override(0);
    uint32_t scene = psp_read32(METRO_SCENE_WORD);
    psp_log("calibrate: back to result stage=%d phase=%d scene=%u\n", atomic_load(&g_state), atomic_load(&g_phase), scene);
    if (scene == METRO_SCENE_TITLE) {
        /* still loading: withdraw the MainGame request, or the stage opens under the result menu */
        if (atomic_load(&g_phase) == PHASE_LOADING) psp_write8(METRO_SCENE_REQUEST_BYTE, 0u);
        restore_session_bytes();
        atomic_store(&g_phase, PHASE_NONE);
        g_row = 4;
        atomic_store(&g_state, CAL_RESULT);
    } else {
        uint32_t app = psp_read32(METRO_APP_PTR);
        int ph = atomic_load(&g_phase);
        atomic_store(&g_phase, PHASE_LEAVING);
        atomic_store(&g_state, CAL_RESULT);
        if (ph == PHASE_RUNNING && scene == METRO_SCENE_MAINGAME &&
            app >= 0x08000000u && app < 0x0A000000u &&
            psp_mem_ptr(app + METRO_MG_OFF_SP + METRO_SP_OFF_STARTED, 4)) {
            /* Let native MainGame::Update see ScorePlayer::IsFinished()==1 and run its clean EndStage teardown */
            psp_write32(app + METRO_MG_OFF_SP + METRO_SP_OFF_STARTED, 0u);
        } else {
            psp_write32(METRO_SCENE_NEXT_WORD, METRO_SCENE_TITLE);
            psp_write8(METRO_SCENE_REQUEST_BYTE, 1u);
        }
    }
}

static void leave_calibration(int exit_to_launcher) {
    g_pending_stage = 0;
    psp_audio_host_override(0);
    restore_session_bytes();
    atomic_store(&g_phase, PHASE_NONE);
    atomic_store(&g_state, CAL_NONE);
    if (exit_to_launcher && g_from_launcher) {
        g_exit_code = METRO_EXIT_OPEN_LAUNCHER;
        psp_window_request_close();
    }
}

void metro_calibrate_init(const char *root) {
    if (root && *root) snprintf(g_root, sizeof g_root, "%s", root);
    else g_root[0] = 0;
    extern int metro_calibrate_draw(uint32_t *px, int w, int h);
    extern uint64_t metro_calibrate_gen(void);
    metro_overlay_add(metro_calibrate_draw, metro_calibrate_gen);
}

void metro_calibrate_reset(void) {
    g_pending_stage = 0;
    psp_audio_host_override(0);
    restore_session_bytes();
    atomic_store(&g_phase, PHASE_NONE);
    atomic_store(&g_state, CAL_NONE);
    g_chart_seeded = 0;
    g_total_notes = 0;
    g_video_diag_frames = 0;
    g_video_diag_logged = 0;
    g_from_launcher = 0;
    g_auto_req = 0;
    g_exit_code = 0;
    g_prev_btns = 0;
}

void metro_calibrate_open(int from_launcher) {
    g_pending_stage = 0;
    g_from_launcher = from_launcher;
    g_exit_code = 0;
    g_cand_audio_ms = metro_audio_offset_ms;
    g_cand_video_ms = metro_video_offset_ms;
    g_has_audio_res = g_has_video_res = 0;
    g_test_hits = g_test_breaks = g_test_max100 = g_test_sum_err = 0;
    g_row = 0;
    atomic_store(&g_phase, PHASE_NONE);
    atomic_store(&g_state, CAL_HUB);
}

void metro_calibrate_request_auto(void) { g_auto_req = 1; }

int metro_calibrate_active(void) {
    int st = atomic_load(&g_state);
    if (st == CAL_NONE) return 0;
    if (st == CAL_AUDIO || st == CAL_VIDEO) return 3;
    if (st == CAL_TEST) return 2;
    return 1;
}

int metro_calibrate_in_stage(void) {
    int st = atomic_load(&g_state);
    return (st == CAL_AUDIO || st == CAL_VIDEO || st == CAL_TEST) ? 1 : 0;
}

int metro_calibrate_exit_code(void) { return g_exit_code; }

/* ---- Native MainGame hooks ---- */

static void ensure_panel_visible(uint32_t app) {
    if (app < 0x08000000u || app >= 0x0A000000u) return;
    uint32_t panel = app + METRO_MG_OFF_PANEL;
    if (psp_mem_ptr(panel + METRO_PANEL_OFF_FADE_ALPHA, 4)) {
        psp_write8(panel + METRO_PANEL_OFF_FADE_OUT - 1u, 0u); /* fade_in = 0 */
        psp_write8(panel + METRO_PANEL_OFF_FADE_OUT, 0u);      /* fade_out = 0 */
        psp_write32(panel + METRO_PANEL_OFF_FADE_ALPHA, 255u); /* full visibility */
    }
}

static void seed_chart_notes(uint32_t chart);

void metro_calibrate_on_score_start(uint32_t sp, int *effective_audio_offset_ms) {
    int st = atomic_load(&g_state);
    if (st != CAL_AUDIO && st != CAL_VIDEO && st != CAL_TEST) return;

    if (st == CAL_TEST) *effective_audio_offset_ms = g_cand_audio_ms;
    else *effective_audio_offset_ms = 0;

    /* Lock BPM = 120.0f and strip disc chart events so original music/BPM shifts never fire */
    uint32_t bpm_bits;
    float bpm = METRO_CALIB_BPM;
    memcpy(&bpm_bits, &bpm, sizeof bpm_bits);

    uint32_t app = psp_read32(METRO_APP_PTR);
    if (app >= 0x08000000u && app < 0x0A000000u && psp_mem_ptr(app + METRO_MG_OFF_BPM_CUR, 4)) {
        psp_write32(app + METRO_MG_OFF_BPM_BASE, bpm_bits);
        psp_write32(app + METRO_MG_OFF_BPM_CUR, bpm_bits);
    }
    if (st == CAL_VIDEO || st == CAL_TEST) ensure_panel_visible(app);
    if (psp_mem_ptr(sp + METRO_SP_OFF_CHART, 4)) {
        uint32_t chart = psp_read32(sp + METRO_SP_OFF_CHART);
        if (chart >= 0x08000000u && chart < 0x0A000000u && psp_mem_ptr(chart + METRO_CHART_OFF_COUNT, 4)) {
            seed_chart_notes(chart);
            psp_write32(chart + METRO_CHART_OFF_BPM, bpm_bits);
            /* Keep 1 harmless sentinel event past g_end_tick so ScorePlayer::Step advances sp_tick at 120 BPM */
            if (psp_mem_ptr(chart + METRO_CHART_OFF_EVENTS, 36)) {
                uint32_t ev = chart + METRO_CHART_OFF_EVENTS;
                for (uint32_t i = 0; i < 36u; i++) psp_write8(ev + i, 0u);
                uint32_t sentinel = g_end_tick + 10000u;
                psp_write8(ev + 0u, (uint8_t)(sentinel & 0xFFu));
                psp_write8(ev + 1u, (uint8_t)((sentinel >> 8) & 0xFFu));
                psp_write8(ev + 2u, (uint8_t)((sentinel >> 16) & 0xFFu));
                psp_write8(ev + 3u, (uint8_t)((sentinel >> 24) & 0xFFu));
                psp_write32(chart + METRO_CHART_OFF_COUNT, 1u);
            }
        }
    }
    psp_log("calibrate: score_start stage=%d eff_audio=%d end_tick=%u\n",
            st, *effective_audio_offset_ms, g_end_tick);

    g_pushed_samples = 0;
    psp_audio_host_override(1);
    if (st == CAL_AUDIO) pump_audio_stream(0);
    else if (st == CAL_TEST) pump_audio_stream(1);
    else pump_silence_stream();
    atomic_store(&g_phase, PHASE_RUNNING);
}

int metro_calibrate_effective_video_offset(void) {
    int st = atomic_load(&g_state);
    if (st == CAL_AUDIO || st == CAL_VIDEO) return 0;
    if (st == CAL_TEST) return g_cand_video_ms;
    return metro_video_offset_ms;
}

static void write_native_event(uint32_t buf, uint32_t tick, uint8_t lane, uint16_t length) {
    uint8_t ev[36];
    memset(ev, 0, sizeof ev);
    ev[0] = (uint8_t)(tick & 0xFFu);
    ev[1] = (uint8_t)((tick >> 8) & 0xFFu);
    ev[2] = (uint8_t)((tick >> 16) & 0xFFu);
    ev[3] = (uint8_t)((tick >> 24) & 0xFFu);
    ev[4] = 1u; /* kind = note */
    ev[5] = lane;
    ev[15] = 0u; /* type = 0 (ordinary note, never green/analog) */
    ev[16] = 0u;
    ev[17] = (uint8_t)(length & 0xFFu);
    ev[18] = (uint8_t)((length >> 8) & 0xFFu);
    for (uint32_t i = 0; i < 36u; i++) psp_write8(buf + i, ev[i]);
}

static void copy_guest_event(uint32_t dst, uint32_t src) {
    for (uint32_t i = 0; i < 36u; i++) psp_write8(dst + i, psp_read8(src + i));
}

static void seed_chart_notes(uint32_t chart) {
    if (chart == g_chart_seeded || chart < 0x08000000u || chart >= 0x0A000000u) return;
    if (g_total_notes > 0) {
        if (!psp_mem_ptr(chart + METRO_CHART_OFF_NOTES, (uint32_t)g_total_notes * 36u)) return;
        for (int l = 0; l < 4; l++) {
            for (int i = 0; i < g_lane_n[l]; i++) {
                uint32_t addr = chart + METRO_CHART_OFF_NOTES + (uint32_t)(g_lane_base[l] + i) * 36u;
                write_native_event(addr, g_lane_ev[l][i].tick, (uint8_t)(l + 3), g_lane_ev[l][i].length);
            }
        }
    }
    g_chart_seeded = chart;
}

int metro_calibrate_event_fetch(uint32_t chart, uint32_t lane, uint32_t tick, uint32_t mode, uint32_t kind, uint32_t buf, uint32_t iter) {
    if (!metro_calibrate_in_stage()) return -1;
    if (kind != 1u || lane < 3u || lane > 6u) {
        if (iter && psp_mem_ptr(iter, 8)) {
            psp_write32(iter + 0u, lane);
            psp_write32(iter + 4u, 0xFFFFFFFFu);
        }
        return 0;
    }
    seed_chart_notes(chart);
    int l = (int)(lane - 3u);
    int n = g_lane_n[l];
    int base = g_lane_base[l];
    int use_guest = (g_chart_seeded == chart && n > 0 &&
                     psp_mem_ptr(chart + METRO_CHART_OFF_NOTES + (uint32_t)base * 36u, (uint32_t)n * 36u));
    int found = -1;
    if (mode == 0u || mode == 1u) {
        for (int i = 0; i < n; i++) {
            uint32_t t = use_guest ? psp_read32(chart + METRO_CHART_OFF_NOTES + (uint32_t)(base + i) * 36u)
                                   : g_lane_ev[l][i].tick;
            if ((mode == 0u && t >= tick) || (mode == 1u && t > tick)) { found = i; break; }
        }
    } else {
        for (int i = n - 1; i >= 0; i--) {
            uint32_t t = use_guest ? psp_read32(chart + METRO_CHART_OFF_NOTES + (uint32_t)(base + i) * 36u)
                                   : g_lane_ev[l][i].tick;
            if ((mode == 2u && t <= tick) || (mode == 3u && t < tick)) { found = i; break; }
        }
    }
    if (found < 0) {
        if (iter && psp_mem_ptr(iter, 8)) {
            psp_write32(iter + 0u, lane);
            psp_write32(iter + 4u, 0xFFFFFFFFu);
        }
        return 0;
    }
    uint32_t flat_idx = (uint32_t)(base + found);
    if (buf && psp_mem_ptr(buf, 36)) {
        if (use_guest) copy_guest_event(buf, chart + METRO_CHART_OFF_NOTES + flat_idx * 36u);
        else write_native_event(buf, g_lane_ev[l][found].tick, (uint8_t)lane, g_lane_ev[l][found].length);
    }
    if (iter && psp_mem_ptr(iter, 8)) {
        psp_write32(iter + 0u, lane);
        psp_write32(iter + 4u, flat_idx);
    }
    return 1;
}

int metro_calibrate_event_next(uint32_t chart, uint32_t buf, uint32_t iter) {
    if (!metro_calibrate_in_stage()) return -1;
    if (!iter || !psp_mem_ptr(iter, 8)) return 0;
    uint32_t lane = psp_read32(iter + 0u);
    int32_t prev = (int32_t)psp_read32(iter + 4u);
    if (lane < 3u || lane > 6u || prev < 0) return 0;
    int l = (int)(lane - 3u);
    int base = g_lane_base[l];
    int next = (int)prev + 1;
    if (next < base || next >= base + g_lane_n[l]) {
        psp_write32(iter + 4u, 0xFFFFFFFFu);
        return 0;
    }
    seed_chart_notes(chart);
    psp_write32(iter + 4u, (uint32_t)next);
    if (buf && psp_mem_ptr(buf, 36)) {
        if (g_chart_seeded == chart && psp_mem_ptr(chart + METRO_CHART_OFF_NOTES + (uint32_t)next * 36u, 36))
            copy_guest_event(buf, chart + METRO_CHART_OFF_NOTES + (uint32_t)next * 36u);
        else
            write_native_event(buf, g_lane_ev[l][next - base].tick, (uint8_t)lane, g_lane_ev[l][next - base].length);
    }
    return 1;
}

void metro_calibrate_on_scene_step(void) {
    if (atomic_load(&g_state) == CAL_NONE) return;
    if (psp_read8(METRO_SCENE_REQUEST_BYTE)) {
        uint32_t nxt = psp_read32(METRO_SCENE_NEXT_WORD);
        if ((atomic_load(&g_phase) == PHASE_LEAVING && nxt != METRO_SCENE_TITLE) ||
            nxt == METRO_SCENE_RESULT
#ifdef METRO_SCENE_TOTAL_RESULT
            || nxt == METRO_SCENE_TOTAL_RESULT
#endif
        ) {
            psp_write32(METRO_SCENE_NEXT_WORD, METRO_SCENE_TITLE);
        }
    }
}

#if !METRO_HAS_BSPLAY && defined(METRO_FN_EVENT_FETCH) && defined(METRO_FN_EVENT_NEXT)
void METRO_REAL(METRO_FN_EVENT_FETCH)(void);
void METRO_WRAP(METRO_FN_EVENT_FETCH)(void) {
    const int cal = metro_calibrate_event_fetch(
        psp_cpu.r[PSP_REG_A0], psp_cpu.r[PSP_REG_A1], psp_cpu.r[PSP_REG_A2], psp_cpu.r[PSP_REG_A3],
        psp_cpu.r[PSP_REG_T0] & 0xFFu, psp_cpu.r[PSP_REG_T1], psp_cpu.r[PSP_REG_T2]);
    if (cal >= 0) { psp_cpu.r[PSP_REG_V0] = (uint32_t)cal; return; }
    METRO_REAL(METRO_FN_EVENT_FETCH)();
}

void METRO_REAL(METRO_FN_EVENT_NEXT)(void);
void METRO_WRAP(METRO_FN_EVENT_NEXT)(void) {
    const int cal = metro_calibrate_event_next(psp_cpu.r[PSP_REG_A0], psp_cpu.r[PSP_REG_A2], psp_cpu.r[PSP_REG_A3]);
    if (cal >= 0) { psp_cpu.r[PSP_REG_V0] = (uint32_t)cal; return; }
    METRO_REAL(METRO_FN_EVENT_NEXT)();
}
#endif

/* ---- Stage timing & input handling ---- */

static void record_tap(int err_ms) {
    g_last_tap_ms = err_ms;
    g_last_tap_valid = 1;
    if (g_sample_n < CAL_MEASURE_BEATS) g_samples[g_sample_n++] = err_ms;
}

static void finish_audio(void) {
    int med = g_cand_audio_ms, sp = 0, used = 0;
    if (metro_calib_compute_median_ms(g_samples, g_sample_n, &med, &sp, &used)) {
        g_cand_audio_ms = clamp_int(med, METRO_AUDIO_OFFSET_MIN, METRO_AUDIO_OFFSET_MAX);
        g_audio_spread = sp;
        g_audio_used = used;
        g_has_audio_res = 1;
    }
    psp_log("calibrate: finish audio samples=%d used=%d audio_ms=%d spread=%d\n",
            g_sample_n, used, g_cand_audio_ms, sp);
    if (g_flow_full) launch_native_stage(CAL_VIDEO, 1);
    else return_to_result();
}

static void finish_video(void) {
    int med = g_cand_video_ms, sp = 0, used = 0;
    if (metro_calib_compute_median_ms(g_samples, g_sample_n, &med, &sp, &used)) {
        g_cand_video_ms = clamp_int(med, METRO_VIDEO_OFFSET_MIN, METRO_VIDEO_OFFSET_MAX);
        g_video_spread = sp;
        g_video_used = used;
        g_has_video_res = 1;
    }
    psp_log("calibrate: finish video samples=%d used=%d video_ms=%d spread=%d\n",
            g_sample_n, used, g_cand_video_ms, sp);
    if (g_flow_full) launch_native_stage(CAL_TEST, 1);
    else return_to_result();
}

static void finish_test(uint32_t app) {
    uint32_t sp_tick = 0;
    if (app >= 0x08000000u && app < 0x0A000000u && psp_mem_ptr(app + METRO_MG_OFF_SP + METRO_SP_OFF_TICK, 4))
        sp_tick = psp_read32(app + METRO_MG_OFF_SP + METRO_SP_OFF_TICK);
    if (app >= 0x08000000u && app < 0x0A000000u && psp_mem_ptr(app + METRO_MG_OFF_JUDGE + METRO_JUDGE_OFF_COUNTS, 56)) {
        uint32_t j = app + METRO_MG_OFF_JUDGE;
        g_test_breaks = (int)psp_read32(j + METRO_JUDGE_OFF_COUNTS + 1u * 4u);
        g_test_max100 = (int)psp_read32(j + METRO_JUDGE_OFF_COUNTS + 12u * 4u);
        int hits = 0;
        for (int b = 2; b <= 12; b++) hits += (int)psp_read32(j + METRO_JUDGE_OFF_COUNTS + (uint32_t)b * 4u);
        g_test_hits = hits;
    }
    psp_log("calibrate: finish test hits=%d max100=%d breaks=%d sp_tick=%u\n",
            g_test_hits, g_test_max100, g_test_breaks, sp_tick);
    return_to_result();
}

static void update_test_meter(uint32_t rising, double judge_ms) {
    static const uint32_t k_lane_btn[4] = { PAD_LEFT, PAD_UP, PAD_TRIANGLE, PAD_CIRCLE };
    int count = 0;
    const metro_calib_note *notes = metro_calib_chart(&count);
    for (int lane = 0; lane < 4; lane++) {
        if (!(rising & k_lane_btn[lane])) continue;
        metro_calib_keysynth_trigger(&g_keysynth, lane);
        double best_abs = 140.0, best_signed = 0.0;
        int found = 0;
        for (int i = 0; i < count; i++) {
            if (notes[i].lane != lane) continue;
            double diff = judge_ms - (double)notes[i].time_ms;
            double ad = fabs(diff);
            if (ad <= best_abs) {
                best_abs = ad;
                best_signed = diff;
                found = 1;
            }
        }
        if (found) {
            int e = (int)llround(best_signed);
            g_test_last_err = e;
            g_test_has_err = 1;
            g_test_sum_err += e;
        }
    }
}

uint32_t metro_calibrate_filter_pad(uint32_t btns, int esc) {
    if (g_auto_req && atomic_load(&g_state) == CAL_NONE) {
        if (psp_read32(METRO_SCENE_WORD) == METRO_SCENE_TITLE) {
            g_auto_req = 0;
            metro_calibrate_open(1);
        }
    }

    const int st = atomic_load(&g_state);
    if (st == CAL_NONE) {
        g_prev_btns = (int)btns;
        return btns;
    }

    const int ph = atomic_load(&g_phase);
    uint32_t rising = btns & ~(uint32_t)g_prev_btns;
    g_prev_btns = (int)btns;

    if (ph == PHASE_LEAVING) {
        if (psp_read32(METRO_SCENE_WORD) == METRO_SCENE_TITLE && !psp_read8(METRO_SCENE_REQUEST_BYTE)) {
            restore_session_bytes();
            if (g_pending_stage != 0) {
                int next = g_pending_stage;
                g_pending_stage = 0;
                launch_native_stage(next, g_flow_full);
            } else {
                atomic_store(&g_phase, PHASE_NONE);
                g_row = 4;
            }
        }
        return 0;
    }

    if (st == CAL_HUB) {
        const int n = 7;
        if (rising & PAD_UP) g_row = (g_row + n - 1) % n;
        if (rising & PAD_DOWN) g_row = (g_row + 1) % n;
        if (esc || (rising & PAD_CANCEL)) {
            leave_calibration(1);
        } else if (rising & PAD_CONFIRM) {
            if (g_row == 0) launch_native_stage(CAL_AUDIO, 1);
            else if (g_row == 1) launch_native_stage(CAL_AUDIO, 0);
            else if (g_row == 2) launch_native_stage(CAL_VIDEO, 0);
            else if (g_row == 3) launch_native_stage(CAL_TEST, 0);
            else if (g_row == 4) { g_row = 4; atomic_store(&g_state, CAL_RESULT); }
            else if (g_row == 5) {
                g_cand_audio_ms = 0;
                g_cand_video_ms = 0;
                g_has_audio_res = g_has_video_res = 0;
                g_row = 4;   /* to the result screen on "Save & apply": zeroing alone writes nothing */
                atomic_store(&g_state, CAL_RESULT);
            } else if (g_row == 6) {
                leave_calibration(1);
            }
        }
        return 0;
    }

    if (st == CAL_RESULT) {
        const int n = 6;
        if (rising & PAD_UP) g_row = (g_row + n - 1) % n;
        if (rising & PAD_DOWN) g_row = (g_row + 1) % n;
        int step = 0;
        if (rising & PAD_LEFT) step = -5;
        if (rising & PAD_RIGHT) step = 5;
        if (rising & PAD_LT) step = -1;
        if (rising & PAD_RT) step = 1;
        if (step != 0) {
            if (g_row == 0) g_cand_audio_ms = clamp_int(g_cand_audio_ms + step, METRO_AUDIO_OFFSET_MIN, METRO_AUDIO_OFFSET_MAX);
            if (g_row == 1) g_cand_video_ms = clamp_int(g_cand_video_ms + step, METRO_VIDEO_OFFSET_MIN, METRO_VIDEO_OFFSET_MAX);
        }
        if (esc || (rising & PAD_CANCEL)) {
            leave_calibration(1);
        } else if (rising & PAD_CONFIRM) {
            if (g_row == 2) launch_native_stage(CAL_TEST, 0);
            else if (g_row == 3) {
                g_row = 0;
                atomic_store(&g_state, CAL_HUB);
            } else if (g_row == 4) {
                metro_audio_offset_ms = g_cand_audio_ms;
                metro_video_offset_ms = g_cand_video_ms;
                int failed = !g_root[0];
                if (!failed) {
                    failed |= es_json_set_int(g_root, "audio_offset", metro_audio_offset_ms) != 0;
                    failed |= es_json_set_int(g_root, "video_offset", metro_video_offset_ms) != 0;
                }
                psp_log("calibrate: %s audio_offset=%d video_offset=%d\n", failed ? "SAVE FAILED" : "saved",
                        metro_audio_offset_ms, metro_video_offset_ms);
                leave_calibration(1);
            } else if (g_row == 5) {
                leave_calibration(1);
            }
        }
        return 0;
    }

    /* Native MainGame stage (CAL_AUDIO / CAL_VIDEO / CAL_TEST) */
    if (ph == PHASE_LOADING) {
        if (esc || (rising & PAD_START)) return_to_result();
        return 0;
    }

    if (psp_read32(METRO_SCENE_WORD) != METRO_SCENE_MAINGAME) return 0;
    const uint32_t app = psp_read32(METRO_APP_PTR);
    if (app < 0x08000000u || app >= 0x0A000000u) return 0;

    /* Keep HP full so BREAKs never trigger Game Over */
    if (psp_mem_ptr(app + METRO_MG_OFF_JUDGE + METRO_JUDGE_OFF_HP, 4)) {
        float full_hp = 100.0f;
        uint32_t hp_bits;
        memcpy(&hp_bits, &full_hp, sizeof hp_bits);
        psp_write32(app + METRO_MG_OFF_JUDGE + METRO_JUDGE_OFF_HP, hp_bits);
    }
    if (st == CAL_VIDEO || st == CAL_TEST) ensure_panel_visible(app);

    const uint32_t sp_tick = psp_read32(app + METRO_MG_OFF_SP + METRO_SP_OFF_TICK);
    const double sp_ms = sp_tick_to_ms(sp_tick);
    /* ending MainGame on its first frames skips the scene request the redirect hooks and lands on the Result scene */
    if (sp_ms < 500.0) { esc = 0; rising &= ~PAD_START; }

    if (st == CAL_AUDIO) {
        pump_audio_stream(0);
        int beat = metro_calib_tap_beat(sp_ms);
        if (esc) {
            return_to_result();
            return 0;
        }
        if (rising & PAD_START) {   /* "Finish early": keep what was tapped, if it is enough for a median */
            if (g_sample_n >= 4) finish_audio();
            else return_to_result();
            return 0;
        }
        if (rising & PAD_ANY_TAP) {
            double nearest_ms = (double)beat * (double)METRO_CALIB_BEAT_MS;
            if (beat >= CAL_WARMUP_BEATS && beat != g_last_beat_recorded) {
                g_last_beat_recorded = beat;
                record_tap((int)llround(sp_ms - nearest_ms));
            }
        }
        if (g_sample_n >= CAL_MEASURE_BEATS) finish_audio();
        return 0;
    }

    if (st == CAL_VIDEO) {
        pump_silence_stream();
        g_video_diag_frames++;
        if (!g_video_diag_logged && (sp_ms >= 2000.0 || g_video_diag_frames >= 120)) {
            g_video_diag_logged = 1;
            uint32_t sp_st = psp_mem_ptr(app + METRO_MG_OFF_SP_STATE, 4) ? psp_read32(app + METRO_MG_OFF_SP_STATE) : 0xFFFFFFFFu;
            uint32_t pa = psp_mem_ptr(app + METRO_MG_OFF_PANEL + METRO_PANEL_OFF_FADE_ALPHA, 4) ? psp_read32(app + METRO_MG_OFF_PANEL + METRO_PANEL_OFF_FADE_ALPHA) : 0xFFFFFFFFu;
            uint32_t sf = psp_mem_ptr(METRO_SCENE_FADE_ALPHA, 4) ? psp_read32(METRO_SCENE_FADE_ALPHA) : 0xFFFFFFFFu;
            uint32_t sr = psp_read8(METRO_SCENE_REQUEST_BYTE);
            psp_log("calibrate: video_diag frames=%d sp_state=%u sp_tick=%u panel_alpha=%u scene_req=%u scene_fade=%u from_launcher=%d\n",
                    g_video_diag_frames, sp_st, sp_tick, pa, sr, sf, g_from_launcher);
        }
        int beat = (int)floor((sp_ms + 250.0) / 500.0);   /* the video range is +-200 ms: the window stays centred */
        if (esc) {
            return_to_result();
            return 0;
        }
        if (rising & PAD_START) {
            if (g_sample_n >= 4) finish_video();
            else return_to_result();
            return 0;
        }
        if (rising & PAD_ANY_TAP) {
            int nearest_ms = beat * METRO_CALIB_BEAT_MS;
            if (beat >= CAL_WARMUP_BEATS && beat < CAL_TOTAL_BEATS && beat != g_last_beat_recorded) {
                g_last_beat_recorded = beat;
                record_tap((int)llround(sp_ms - (double)nearest_ms));
            }
        }
        if (sp_tick >= g_end_tick || g_sample_n >= CAL_MEASURE_BEATS) {
            finish_video();
            return 0;
        }
        /* Pulse lane 1 (UP) in native MainGame on tap for visual feedback without pause/SFX */
        return (btns & PAD_ANY_TAP) ? PAD_UP : 0u;
    }

    if (st == CAL_TEST) {
        pump_audio_stream(1);
        if (esc || (rising & PAD_START)) {
            finish_test(app);
            return 0;
        }
        update_test_meter(rising, sp_ms);
        if (sp_tick >= g_end_tick) {
            finish_test(app);
            return 0;
        }
        /* Pass all 4 gameplay buttons (including Circle!) directly to native Judge & Panel */
        return btns & (PAD_LEFT | PAD_UP | PAD_TRIANGLE | PAD_CIRCLE);
    }

    return 0;
}

/* ---- Software overlay renderer (480x272 virtual coordinates scaled to px wxh) ---- */

static uint32_t rgba_abgr(uint32_t rgb, uint8_t a) {
    uint32_t r = (rgb >> 16) & 0xFFu, g = (rgb >> 8) & 0xFFu, b = rgb & 0xFFu;
    return ((uint32_t)a << 24) | (b << 16) | (g << 8) | r;
}

static void fill_rect(uint32_t *px, int w, int h, float x0, float y0, float x1, float y1, uint32_t rgb, float alpha) {
    float sx = (float)w / 480.0f, sy = (float)h / 272.0f;
    int ix0 = clamp_int((int)floorf(x0 * sx), 0, w);
    int iy0 = clamp_int((int)floorf(y0 * sy), 0, h);
    int ix1 = clamp_int((int)ceilf(x1 * sx), 0, w);
    int iy1 = clamp_int((int)ceilf(y1 * sy), 0, h);
    if (ix0 >= ix1 || iy0 >= iy1 || alpha <= 0.0f) return;
    if (alpha >= 0.999f) {
        uint32_t c = rgba_abgr(rgb, 255);
        for (int y = iy0; y < iy1; y++) {
            uint32_t *row = px + (size_t)y * (size_t)w;
            for (int x = ix0; x < ix1; x++) row[x] = c;
        }
        return;
    }
    int a = (int)(alpha * 255.0f + 0.5f), ia = 255 - a;
    uint32_t sr = (rgb >> 16) & 0xFFu, sg = (rgb >> 8) & 0xFFu, sb = rgb & 0xFFu;
    for (int y = iy0; y < iy1; y++) {
        uint32_t *row = px + (size_t)y * (size_t)w;
        for (int x = ix0; x < ix1; x++) {
            uint32_t d = row[x];
            uint32_t dr = d & 0xFFu, dg = (d >> 8) & 0xFFu, db = (d >> 16) & 0xFFu;
            uint32_t r = (sr * (uint32_t)a + dr * (uint32_t)ia) / 255u;
            uint32_t g = (sg * (uint32_t)a + dg * (uint32_t)ia) / 255u;
            uint32_t b = (sb * (uint32_t)a + db * (uint32_t)ia) / 255u;
            row[x] = 0xFF000000u | (b << 16) | (g << 8) | r;
        }
    }
}

static void draw_box(uint32_t *px, int w, int h, float x0, float y0, float x1, float y1, uint32_t bg, uint32_t border) {
    fill_rect(px, w, h, x0, y0, x1, y1, bg, 0.96f);
    fill_rect(px, w, h, x0, y0, x1, y0 + 1.5f, border, 1.0f);
    fill_rect(px, w, h, x0, y1 - 1.5f, x1, y1, border, 1.0f);
    fill_rect(px, w, h, x0, y0, x0 + 1.5f, y1, border, 1.0f);
    fill_rect(px, w, h, x1 - 1.5f, y0, x1, y1, border, 1.0f);
}

static void draw_text(uint32_t *px, int w, int h, const char *s, int bold, float em480, float x480, float y480, uint32_t rgb) {
    float sc = (float)h / 272.0f;
    mfont_draw(px, w, h, s, bold, em480 * sc, x480 * ((float)w / 480.0f), y480 * sc, rgb, 1.0f);
}

static void draw_text_center(uint32_t *px, int w, int h, const char *s, int bold, float em480, float cx480, float y480, uint32_t rgb) {
    float sc = (float)h / 272.0f;
    float tw = mfont_width(s, bold, em480 * sc) / ((float)w / 480.0f);
    draw_text(px, w, h, s, bold, em480, cx480 - tw * 0.5f, y480, rgb);
}

static uint64_t fnv_mix(uint64_t h, uint64_t v) {
    return (h ^ v) * 1099511628211ull;
}

uint64_t metro_calibrate_gen(void) {
    const int st = atomic_load(&g_state);
    if (st == CAL_NONE) return 0;
    const int ph = atomic_load(&g_phase);
    uint64_t h = 14695981039346656037ull;
    h = fnv_mix(h, (uint64_t)(uint32_t)st);
    h = fnv_mix(h, (uint64_t)(uint32_t)ph);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_row);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_sample_n);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_last_tap_valid);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_last_tap_ms);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_cand_audio_ms);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_cand_video_ms);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_has_audio_res);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_has_video_res);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_audio_spread);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_audio_used);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_video_spread);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_video_used);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_test_hits);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_test_max100);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_test_breaks);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_test_sum_err);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_test_has_err);
    h = fnv_mix(h, (uint64_t)(uint32_t)g_test_last_err);
    if (st == CAL_AUDIO && ph == PHASE_RUNNING) {
        uint32_t sp_tick = 0;
        uint32_t app = psp_read32(METRO_APP_PTR);
        if (app >= 0x08000000u && app < 0x0A000000u)
            sp_tick = psp_read32(app + METRO_MG_OFF_SP + METRO_SP_OFF_TICK);
        int beat = (int)floor((sp_tick_to_ms(sp_tick) + 250.0) / 500.0);
        if (beat < 0) beat = 0;
        if (beat > CAL_WARMUP_BEATS) beat = CAL_WARMUP_BEATS;
        h = fnv_mix(h, (uint64_t)(uint32_t)beat);
    }
    return h | 1ull;
}

int metro_calibrate_draw(uint32_t *px, int w, int h) {
    const int st = atomic_load(&g_state);
    if (st == CAL_NONE) return 0;
    const int ph = atomic_load(&g_phase);

#ifdef METRO_DIALOG_BS
    const uint32_t bg = 0x101116u, panel = 0x171820u, border = 0xFF0033u, sel_bg = 0xC8102Eu;
    const uint32_t txt = 0xF4F4F6u, dim = 0x9FA3B0u, accent = 0xFF3355u, sel_txt = 0xFFFFFFu;
#else
    const uint32_t bg = 0x181B24u, panel = 0xECEAE4u, border = 0xC89B2Bu, sel_bg = 0xC8102Eu;
    const uint32_t txt = 0x1A1B1Fu, dim = 0x5A5D66u, accent = 0xC89B2Bu, sel_txt = 0xFFFFFFu;
#endif

    if (ph == PHASE_LOADING || ph == PHASE_LEAVING) {
        fill_rect(px, w, h, 0, 0, 480, 272, 0x08090Eu, 0.96f);
        draw_text_center(px, w, h, ph == PHASE_LEAVING ? "Returning..." : "Loading calibration stage...", 1, 12.0f, 240, 140, 0xFFFFFFu);
        return 1;
    }

    if (st == CAL_HUB) {
        fill_rect(px, w, h, 0, 0, 480, 272, bg, 0.96f);
        static const char *const k_items[7] = {
            "Start full calibration (Audio + Video + 4B Test)",
            "Audio calibration only",
            "Video calibration only",
            "Test current offsets on 4B song",
            "Manual offset adjustment",
            "Reset offsets to 0 ms",
            "Exit"
        };
        draw_box(px, w, h, 46, 20, 434, 252, panel, border);
        draw_text_center(px, w, h, "AUDIO / VIDEO CALIBRATION", 1, 13.0f, 240, 44, txt);
        char info[96];
        snprintf(info, sizeof info, "Current:  Audio %+d ms   |   Video %+d ms", g_cand_audio_ms, g_cand_video_ms);
        draw_text_center(px, w, h, info, 0, 10.0f, 240, 62, dim);
        for (int i = 0; i < 7; i++) {
            float ry = 76.0f + (float)i * 22.0f;
            if (i == g_row) fill_rect(px, w, h, 62, ry, 418, ry + 19, sel_bg, 1.0f);
            draw_text(px, w, h, k_items[i], i == g_row, 10.0f, 72, ry + 13.5f, i == g_row ? sel_txt : txt);
        }
        draw_text_center(px, w, h, "D-Pad: Move   |   Confirm: Select   |   Cancel/Esc: Back", 0, 8.5f, 240, 242, dim);
        return 1;
    }

    if (st == CAL_AUDIO) {
        uint32_t sp_tick = 0;
        uint32_t app = psp_read32(METRO_APP_PTR);
        if (app >= 0x08000000u && app < 0x0A000000u) sp_tick = psp_read32(app + METRO_MG_OFF_SP + METRO_SP_OFF_TICK);
        double song_ms = sp_tick_to_ms(sp_tick);
        int beat = (int)floor((song_ms + 250.0) / 500.0);

        fill_rect(px, w, h, 0, 0, 480, 272, bg, 0.96f);
        draw_box(px, w, h, 56, 34, 424, 238, panel, border);
        draw_text_center(px, w, h, "STEP 1: AUDIO LATENCY", 1, 13.5f, 240, 60, txt);
        draw_text_center(px, w, h, "Listen closely and tap on the beat.", 0, 10.0f, 240, 84, dim);
        char stline[64];
        if (beat < CAL_WARMUP_BEATS) snprintf(stline, sizeof stline, "Count-in: %d / 4", beat + 1);
        else snprintf(stline, sizeof stline, "Measured taps: %d / %d", g_sample_n, CAL_MEASURE_BEATS);
        draw_text_center(px, w, h, stline, 1, 16.0f, 240, 134, accent);
        if (g_last_tap_valid) {
            char last[48];
            snprintf(last, sizeof last, "Last tap: %+d ms", g_last_tap_ms);
            draw_text_center(px, w, h, last, 0, 10.5f, 240, 164, txt);
        }
        draw_text_center(px, w, h, "No moving visuals here so only your ears guide the beat.", 0, 8.5f, 240, 204, dim);
        draw_text_center(px, w, h, "Start: Finish early   |   Esc: Cancel", 0, 8.5f, 240, 224, dim);
        return 1;
    }

    if (st == CAL_VIDEO) {
        /* Leave native MainGame & Panel 100% unobstructed; show compact status box on the right */
        draw_box(px, w, h, 342, 46, 472, 118, 0x0B0C12u, border);
        draw_text_center(px, w, h, "STEP 2: VIDEO", 1, 9.0f, 407, 60, 0xFFFFFFu);
        draw_text_center(px, w, h, "(MUTED)", 0, 8.0f, 407, 74, 0xA8D4FFu);
        char taps[32];
        snprintf(taps, sizeof taps, "Taps: %d / %d", g_sample_n, CAL_MEASURE_BEATS);
        draw_text_center(px, w, h, taps, 1, 9.0f, 407, 92, 0xFFFFFFu);
        if (g_last_tap_valid) {
            char last[32];
            snprintf(last, sizeof last, "Last: %+d ms", g_last_tap_ms);
            draw_text_center(px, w, h, last, 0, 8.5f, 407, 108, 0x38D978u);
        } else {
            draw_text_center(px, w, h, "Tap on the line", 0, 8.0f, 407, 108, 0xB8C0D0u);
        }
        return 1;
    }

    if (st == CAL_TEST) {
        /* Leave native MainGame, Panel, Holds, Judge & Combo 100% visible; show compact EARLY/LATE meter */
        draw_box(px, w, h, 342, 46, 472, 126, 0x0B0C12u, border);
        draw_text_center(px, w, h, "4B CALIB TEST", 1, 9.0f, 407, 60, 0xFFFFFFu);
        char cfg[48];
        snprintf(cfg, sizeof cfg, "A:%+d  V:%+d ms", g_cand_audio_ms, g_cand_video_ms);
        draw_text_center(px, w, h, cfg, 0, 8.0f, 407, 73, 0xA8D4FFu);
        draw_text_center(px, w, h, "EARLY  |  LATE", 0, 7.5f, 407, 88, 0xB8C0D0u);
        fill_rect(px, w, h, 354, 92, 460, 100, 0x222634u, 1.0f);
        fill_rect(px, w, h, 406, 90, 408, 102, 0xFFFFFFu, 0.85f);
        if (g_test_has_err) {
            float pos = 407.0f + clamp_int(g_test_last_err, -100, 100) * 0.50f;
            uint32_t mc = abs(g_test_last_err) <= 35 ? 0x38D978u : 0xFFAA33u;
            fill_rect(px, w, h, pos - 2.5f, 90, pos + 2.5f, 102, mc, 1.0f);
            char ems[24];
            snprintf(ems, sizeof ems, "%+d ms", g_test_last_err);
            draw_text_center(px, w, h, ems, 1, 9.0f, 407, 118, mc);
        }
        return 1;
    }

    if (st == CAL_RESULT) {
        fill_rect(px, w, h, 0, 0, 480, 272, bg, 0.96f);
        draw_box(px, w, h, 46, 20, 434, 252, panel, border);
        draw_text_center(px, w, h, "CALIBRATION RESULT", 1, 13.0f, 240, 44, txt);

        char stats[110];
        if (g_test_hits > 0 || g_test_breaks > 0) {
            int mean = g_test_hits > 0
                ? ((g_test_sum_err >= 0) ? (g_test_sum_err + g_test_hits / 2) / g_test_hits
                                         : (g_test_sum_err - g_test_hits / 2) / g_test_hits)
                : 0;
            snprintf(stats, sizeof stats, "4B Test: %d hits (%d MAX100%%, %d BREAK) | Avg %+d ms",
                     g_test_hits, g_test_max100, g_test_breaks, mean);
        } else if (g_has_audio_res || g_has_video_res) {
            snprintf(stats, sizeof stats, "Spread  Audio: %s%d ms   Video: %s%d ms",
                     g_has_audio_res ? "+-" : "-", g_has_audio_res ? g_audio_spread : 0,
                     g_has_video_res ? "+-" : "-", g_has_video_res ? g_video_spread : 0);
        } else {
            snprintf(stats, sizeof stats, "Left/Right: +-5 ms   |   L/R: +-1 ms");
        }
        draw_text_center(px, w, h, stats, 0, 9.0f, 240, 62, dim);

        for (int i = 0; i < 6; i++) {
            float ry = 78.0f + (float)i * 23.0f;
            if (i == g_row) fill_rect(px, w, h, 62, ry, 418, ry + 20, sel_bg, 1.0f);
            char lbl[64], val[32] = "";
            if (i == 0) {
                snprintf(lbl, sizeof lbl, "Audio offset (notes & Judge vs BGM)");
                snprintf(val, sizeof val, "< %+d ms >", g_cand_audio_ms);
            } else if (i == 1) {
                snprintf(lbl, sizeof lbl, "Video offset (visual note position)");
                snprintf(val, sizeof val, "< %+d ms >", g_cand_video_ms);
            } else if (i == 2) snprintf(lbl, sizeof lbl, "Test on 4B song");
            else if (i == 3) snprintf(lbl, sizeof lbl, "Redo calibration");
            else if (i == 4) snprintf(lbl, sizeof lbl, "Save & apply");
            else snprintf(lbl, sizeof lbl, "Cancel (discard changes)");

            uint32_t tc = (i == g_row) ? sel_txt : txt;
            draw_text(px, w, h, lbl, i == g_row, 10.0f, 72, ry + 14.0f, tc);
            if (val[0]) {
                float vw = mfont_width(val, 1, 10.0f * ((float)h / 272.0f)) / ((float)w / 480.0f);
                draw_text(px, w, h, val, 1, 10.0f, 408.0f - vw, ry + 14.0f, tc);
            }
        }
        draw_text_center(px, w, h, "Confirm: Select   |   Left/Right: +-5 ms   |   L/R: +-1 ms", 0, 8.5f, 240, 242, dim);
        return 1;
    }

    return 0;
}

#endif /* METRO_CALIB_PURE_ONLY */
