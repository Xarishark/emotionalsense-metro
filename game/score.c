/* score.c -- Optional Respect scoring (1,000,000 scale) for EmotionalSense-Metro (CE-KR / ULKS-46190).
 *
 * Formula (64-bit integer arithmetic, never via rounded accuracy percentage):
 *   weights: MAX 100% = 100, MAX 90% = 90 .. MAX 10% = 10, MAX 1% = 1, BREAK = 0
 *   score  = round(1,000,000 * weighted_sum / (100 * total_notes))
 *          = (weighted_sum * 10000ULL + total_notes / 2ULL) / total_notes
 *
 * Behavior in Respect mode (opt-in via --score respect / EMOTIONALSENSE_METRO_SCORE=respect):
 *   - Samples Judge+0x128 (counts[14]) during MainGame and updates Judge+0x11C for live HUD display.
 *   - On Judge::CalcResult (0x00050890), computes final Respect score from Judge counts and persists
 *     best records in <data>/metro_scores.json (atomic tmp+rename).
 *   - On Result screen render (0x00063ED4), temporarily supplies the Respect score at
 *     METRO_STAGE_RESULT_BASE + stage*100 + 0x14 (7-digit field) and restores the original value
 *     immediately after rendering so SD.BIN is never corrupted.
 *   - Club Tour always plays Original and never writes to metro_scores.json. */

#include "edition.h"
#include "calibrate.h"
#include "score.h"

#if METRO_HAS_RESPECT
#include "speed.h"

#include <psprecomp/cpu.h>
#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int metro_score_respect = 0; /* default: original */
int metro_judgment = 0;

static uint32_t g_live_counts[14];
static uint32_t g_live_total = 0;
static uint32_t g_live_score = 0;

static int ram_ptr(uint32_t a) {
    return a >= 0x08000000u && a < 0x0A000000u;
}

static int score_active(void) {
    return metro_score_respect && !metro_club_tour_active();
}

/* ---- Persistence: <data>/metro_scores.json ---- */

#define MAXREC 4096
typedef struct { uint32_t mode, song, diff, score; } metro_rec_t;

static metro_rec_t g_rec[MAXREC];
static int         g_nrec = 0;
static int         g_loaded = 0;
static char        g_path[1300];

void metro_score_set_dir(const char *dir) {
    if (!dir || !*dir) {
        g_path[0] = '\0';
        g_loaded = 0;
        g_nrec = 0;
        return;
    }
    snprintf(g_path, sizeof g_path, "%s/metro_scores.json", dir);
    g_loaded = 0;
    g_nrec = 0;
}

static void load_records(void) {
    if (g_loaded || !g_path[0]) return;
    g_loaded = 1;
    g_nrec = 0;
    FILE *f = fopen(g_path, "rb");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f) && g_nrec < MAXREC) {
        unsigned mo, so, di, sc;
        const char *q = strchr(line, '"');
        if (q && sscanf(q, "\"%u:%u:%u\": %u", &mo, &so, &di, &sc) == 4) {
            g_rec[g_nrec++] = (metro_rec_t){ mo, so, di, sc };
        }
    }
    fclose(f);
}

static int save_records(void) {
    if (!g_path[0]) return -1;
    char tmp[1320];
    snprintf(tmp, sizeof tmp, "%s.tmp", g_path);
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        psp_log("score: cannot write %s\n", tmp);
        return -1;
    }
    fprintf(f, "{\n \"version\": 1,\n \"note\": \"Respect scores by mode:song:diff\",\n \"scores\": {\n");
    for (int i = 0; i < g_nrec; i++) {
        fprintf(f, "  \"%u:%u:%u\": %u%s\n",
                g_rec[i].mode, g_rec[i].song, g_rec[i].diff, g_rec[i].score,
                i + 1 < g_nrec ? "," : "");
    }
    fprintf(f, " }\n}\n");
    int bad = fflush(f) != 0;
    bad |= fclose(f) != 0;
    if (bad) {
        remove(tmp);
        return -1;
    }
#ifdef _WIN32
    remove(g_path);
#endif
    if (rename(tmp, g_path) != 0) {
        psp_log("score: cannot replace %s\n", g_path);
        remove(tmp);
        return -1;
    }
    return 0;
}

static metro_rec_t *find_record(uint32_t mode, uint32_t song, uint32_t diff) {
    for (int i = 0; i < g_nrec; i++) {
        if (g_rec[i].mode == mode && g_rec[i].song == song && g_rec[i].diff == diff) {
            return &g_rec[i];
        }
    }
    return NULL;
}

int metro_score_record_update(uint32_t mode, uint32_t song, uint32_t diff, uint32_t score) {
    if (!g_path[0]) return 0;
    load_records();
    metro_rec_t *r = find_record(mode, song, diff);
    if (r) {
        if (score <= r->score) return 0;
        r->score = score;
    } else {
        if (g_nrec >= MAXREC) return -1;
        g_rec[g_nrec++] = (metro_rec_t){ mode, song, diff, score };
    }
    return save_records() == 0 ? 1 : -1;
}

uint32_t metro_score_record_get(uint32_t mode, uint32_t song, uint32_t diff) {
    load_records();
    metro_rec_t *r = find_record(mode, song, diff);
    return r ? r->score : 0u;
}

/* ---- Live sampling in MainGame ---- */

static int read_judge_counts(uint32_t judge_addr, uint32_t out[14]) {
    if (!ram_ptr(judge_addr) || !psp_mem_ptr(judge_addr + METRO_JUDGE_OFF_COUNTS + 14u * 4u, 4)) {
        return 0;
    }
    for (int i = 0; i < 14; i++) {
        out[i] = psp_read32(judge_addr + METRO_JUDGE_OFF_COUNTS + (uint32_t)(i * 4));
    }
    return 1;
}

/* The Judge keeps one window per judgment, in ticks: 1% at +0x08 up to MAX 90% at +0x2C and MAX 100% at +0x30 (both editions). The game
 * loads them with each song, so "original" needs no restore (the option only changes on the title). Both rules give the same result however
 * often they run; "respect" follows the current BPM, so tempo changes inside a song keep the same milliseconds. */
void metro_judge_tick(void) {
    if (!metro_judgment || psp_read32(METRO_SCENE_WORD) != METRO_SCENE_MAINGAME) return;
    if (metro_club_tour_active() || metro_calibrate_active()) return;
    uint32_t app = psp_read32(METRO_APP_PTR);
    if (app < 0x08000000u || app >= 0x0A000000u) return;
    const uint32_t judge = app + METRO_MG_OFF_JUDGE;
    const int32_t max100 = (int32_t)psp_read32(judge + 0x30u);
    if (max100 <= 0 || max100 > 1000) return;   /* table not loaded yet */

    if (metro_judgment == METRO_JUDGMENT_PORTABLE3) {
        const int32_t wide = metro_judge_p3_max100(max100, (int32_t)psp_read32(judge + 0x2Cu));
        if (wide == max100) return;
        psp_write32(judge + 0x30u, (uint32_t)wide);
        psp_log("judgment: portable3, MAX 100%% window %d -> %d ticks\n", (int)max100, (int)wide);
        return;
    }

    float bpm = psp_read_f32(app + METRO_MG_OFF_BPM_CUR);
    if (!(bpm >= 20.0f && bpm <= 1000.0f)) bpm = psp_read_f32(app + METRO_MG_OFF_BPM_BASE);
    const float factor = psp_read_f32(judge + METRO_JUDGE_OFF_WINDOW_MULT);
    int32_t w[METRO_JUDGE_WINDOWS];
    if (!metro_judge_respect_windows(bpm, factor, w)) return;
    int changed = 0;
    for (int i = 0; i < METRO_JUDGE_WINDOWS; i++) {
        const uint32_t at = judge + 0x08u + 4u * (uint32_t)i;
        if ((int32_t)psp_read32(at) != w[i]) { psp_write32(at, (uint32_t)w[i]); changed = 1; }
    }
    if (changed) psp_log("judgment: respect at %.1f bpm x%.2f, MAX 100%% %d, MAX 90%% %d, MAX 1%% %d ticks\n",
                         (double)bpm, (double)factor, (int)w[10], (int)w[9], (int)w[0]);
}

void metro_score_tick(void) {
    if (!score_active() || metro_calibrate_active()) return;

    uint32_t scene = psp_read32(METRO_SCENE_WORD);
    if (scene != METRO_SCENE_MAINGAME) return;

    uint32_t app = psp_read32(METRO_APP_PTR);
    if (!ram_ptr(app)) return;

    uint32_t judge = app + METRO_MG_OFF_JUDGE;
    uint32_t counts[14];
    if (!read_judge_counts(judge, counts)) return;

    uint64_t sum = 0;
    uint32_t total = 0;
    uint32_t score = metro_score_calc_counts(counts, &sum, &total);

    /* Guard against teardown garbage: total notes in a song never exceed 50,000. */
    if (total > 50000u) return;

    memcpy(g_live_counts, counts, sizeof g_live_counts);
    g_live_total = total;
    g_live_score = score;

    if (total > 0u) {
        psp_write32(judge + METRO_JUDGE_OFF_SCORE, score);
    }
}

/* ---- Linker --wrap hooks ---- */

void METRO_REAL(METRO_FN_JUDGE_CALC_RESULT)(void);
void METRO_WRAP(METRO_FN_JUDGE_CALC_RESULT)(void) {
    uint32_t judge = psp_cpu.r[PSP_REG_A0];
    METRO_REAL(METRO_FN_JUDGE_CALC_RESULT)();

    if (!score_active() || metro_calibrate_active()) return;

    uint32_t counts[14];
    memset(counts, 0, sizeof counts);
    uint64_t sum = 0;
    uint32_t total = 0;
    uint32_t score = 0;

    if (read_judge_counts(judge, counts)) {
        score = metro_score_calc_counts(counts, &sum, &total);
    }
    if (total == 0u && g_live_total > 0u) {
        score = metro_score_calc_counts(g_live_counts, &sum, &total);
    }
    if (total == 0u) return;

    uint32_t mode = psp_read8(METRO_GAME_MODE_BYTE);
    uint32_t song = psp_read8(METRO_GAME_SONG_BYTE);
    uint32_t diff = psp_read8(METRO_GAME_DIFF_BYTE);
    int updated = metro_score_record_update(mode, song, diff, score);

    psp_log("score: respect result mode=%u song=%u diff=%u score=%u (sum=%llu total=%u saved=%d)\n",
            mode, song, diff, score, (unsigned long long)sum, total, updated);
}

void METRO_REAL(METRO_FN_RESULT_RENDER)(void);
void METRO_WRAP(METRO_FN_RESULT_RENDER)(void) {
    if (!score_active()) {
        METRO_REAL(METRO_FN_RESULT_RENDER)();
        return;
    }

    uint32_t stage = psp_read8(METRO_STAGE_INDEX_BYTE);
    uint32_t entry = METRO_STAGE_RESULT_BASE + stage * METRO_RESULT_STRIDE;
    if (!psp_mem_ptr(entry + METRO_RESULT_OFF_COUNTS + 13u * 4u, 4)) {
        METRO_REAL(METRO_FN_RESULT_RENDER)();
        return;
    }

    uint32_t counts[14];
    memset(counts, 0, sizeof counts);
    for (int i = 0; i < 13; i++) {
        counts[i] = psp_read32(entry + METRO_RESULT_OFF_COUNTS + (uint32_t)(i * 4));
    }
    uint64_t sum = 0;
    uint32_t total = 0;
    uint32_t respect = metro_score_calc_counts(counts, &sum, &total);
    if (total == 0u && g_live_total > 0u) {
        respect = g_live_score;
        total = g_live_total;
    }

    if (total == 0u) {
        METRO_REAL(METRO_FN_RESULT_RENDER)();
        return;
    }

    uint32_t orig_score = psp_read32(entry + METRO_RESULT_OFF_SCORE);
    psp_write32(entry + METRO_RESULT_OFF_SCORE, respect);
    METRO_REAL(METRO_FN_RESULT_RENDER)();
    psp_write32(entry + METRO_RESULT_OFF_SCORE, orig_score);
}

/* "NEW RECORD" in the MainGame HUD: the game reads the song record once at the start (getter 0x000B9F8C from 0x00041380) and hands it to
 * the HUD (this setter); the label shows when the live score passes it. Only the HUD copy is changed, never the profile, the
 * Result screen or the saves. */
void METRO_REAL(METRO_FN_HUD_SET_RECORD)(void);
void METRO_WRAP(METRO_FN_HUD_SET_RECORD)(void) {
    uint32_t rec = psp_cpu.r[PSP_REG_A1];
    uint32_t hud = metro_newrecord_hud_record(score_active(), rec);
    psp_log("newrecord: respect=%d record=%u -> hud record %u (%s)\n", score_active(), rec, hud, hud == rec ? "label as the game" : "label off");
    psp_cpu.r[PSP_REG_A1] = hud;
    METRO_REAL(METRO_FN_HUD_SET_RECORD)();
}
#else /* edition without this feature: the options stay accepted and have no effect */
int metro_score_respect = 0;
int metro_judgment = 0;
void metro_judge_tick(void) {}
void metro_score_set_dir(const char *dir) { (void)dir; }
void metro_score_tick(void) {}
int metro_score_record_update(uint32_t mode, uint32_t song, uint32_t diff, uint32_t score) { (void)mode; (void)song; (void)diff; (void)score; return 0; }
uint32_t metro_score_record_get(uint32_t mode, uint32_t song, uint32_t diff) { (void)mode; (void)song; (void)diff; return 0; }
#endif
