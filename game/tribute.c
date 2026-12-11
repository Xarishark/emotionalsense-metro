/* tribute.c -- Supersonic tribute (Round 20, docs/tribute.md).
 *
 * On the last note of Supersonic the game's own Panel fade-out is started (the same two writes a chart event 0xF1 does). When
 * the stage then ends, the change to the Result scene is held (the scene manager's black overlay is kept below 255) while a
 * host overlay draws two lines of text over the black the game leaves. Nothing else is touched: judge, score and records run as in a normal end. */
#include "edition.h"
#include "tribute.h"
#include "tribute_calc.h"

#include <psprecomp/cpu.h>
#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>
#include <psprecomp/window.h>

#include "stb_truetype.h"

#include <stdlib.h>
#include <string.h>

static const unsigned char k_light[] = {
#include "lato_light.inc"
};
static const unsigned char k_bold[] = {
#include "lato_bold.inc"
};

/* ---- state ---- */
static uint32_t g_notes;              /* lane-note events of the chart in play (0 = not counted yet) */
static int g_fired;                   /* the UI fade was started in this play (last note, or the score ended) */
static int g_played;                  /* the score ran in this play */
static volatile int g_hold;           /* the end of the stage is held */
static volatile int g_ms;             /* tribute time (ms): advances only while the game keeps updating (a pause freezes it) */
static uint64_t g_vb_last;
static uint32_t g_vb_acc;

static int in_tribute_song(void) {
    return psp_read32(METRO_SCENE_WORD) == METRO_SCENE_MAINGAME && psp_read8(METRO_GAME_SONG_BYTE) == METRO_TRIBUTE_SONG_ID &&
           psp_read32(METRO_APP_PTR) != 0u;
}

static void reset(void) {
    g_notes = 0; g_fired = 0; g_played = 0; g_hold = 0; g_ms = 0; g_vb_last = 0; g_vb_acc = 0;
}

/* Lane-note events of the chart (shortcut: lane codes 3..8 and kind 1 were measured on Supersonic 5B only; if another chart
 * counts differently the fade just starts when the score ends instead of on the last note). */
static uint32_t count_notes(uint32_t sp) {
    uint32_t chart = psp_read32(sp + METRO_SP_OFF_CHART);
    uint32_t n = chart ? psp_read32(chart + METRO_CHART_OFF_EVENT_COUNT) : 0u, notes = 0u;
    if (n == 0u || n > 20000u || !psp_mem_ptr(chart + METRO_CHART_OFF_EVENTS + n * METRO_CHART_EVENT_STRIDE, 4)) return 0u;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t e = chart + METRO_CHART_OFF_EVENTS + i * METRO_CHART_EVENT_STRIDE;
        uint32_t lane = psp_read8(e + METRO_CHART_EVENT_LANE_OFF);
        if (psp_read8(e + METRO_CHART_EVENT_KIND_OFF) == 1u && lane >= METRO_CHART_LANE_MIN && lane <= METRO_CHART_LANE_MAX) notes++;
    }
    return notes;
}

static void fade_ui(const char *why) {
    uint32_t panel = psp_read32(METRO_APP_PTR) + METRO_MG_OFF_PANEL;
    psp_write8(panel + METRO_PANEL_OFF_FADE_OUT, 1);
    psp_write32(panel + METRO_PANEL_OFF_FADE_ALPHA, 255u);
    g_fired = 1;
    psp_log("tribute: UI fade started (%s) vb=%llu\n", why, (unsigned long long)psp_display_vblanks());
}

void metro_tribute_tick(void) {
    if (!in_tribute_song()) {
        if (g_notes || g_fired || g_played || g_hold) reset();
        return;
    }
    if (g_fired || g_hold) return;
    uint32_t mg = psp_read32(METRO_APP_PTR), sp = mg + METRO_MG_OFF_SP;
    if (psp_read32(sp + METRO_SP_OFF_STARTED) != 1u) {            /* not playing: paused (2), or stopped (0) after playing */
        if (g_played && psp_read32(sp + METRO_SP_OFF_STARTED) == 0u) fade_ui("score end");
        return;
    }
    g_played = 1;
    if (!g_notes) {
        g_notes = count_notes(sp);
        if (g_notes) psp_log("tribute: %u lane notes in the chart\n", g_notes);
        else return;
    }
    uint32_t j = mg + METRO_MG_OFF_JUDGE + METRO_JUDGE_OFF_COUNTS, judged = 0u;
    for (int i = 0; i < 13; i++) judged += psp_read32(j + 4u * (uint32_t)i);
    if (judged >= g_notes) fade_ui("last note");
}

/* ---- the hold ---- */
/* The scene manager's step (once per frame). Once the stage has ended on its own (Result requested, the fade already
 * fired) it ramps a black overlay by 10 per frame and changes the scene at 255: keeping the overlay at 240 holds the Result
 * scene, with judge, score and records already done, for as long as the tribute lasts. */
void METRO_REAL(METRO_FN_SCENE_STEP)(void);
void METRO_WRAP(METRO_FN_SCENE_STEP)(void) {
    if (g_fired && g_ms < METRO_TRIBUTE_TOTAL_MS && in_tribute_song() && psp_read8(METRO_SCENE_REQUEST_BYTE) &&
        psp_read32(METRO_SCENE_NEXT_WORD) == METRO_SCENE_RESULT) {
        uint64_t vb = psp_display_vblanks();
        if (!g_hold) {
            g_hold = 1; g_ms = 0; g_vb_acc = 0; g_vb_last = vb;
            psp_log("tribute: stage ended, holding %d ms vb=%llu\n", METRO_TRIBUTE_TOTAL_MS, (unsigned long long)vb);
        } else {
            uint64_t d = vb - g_vb_last;
            g_vb_last = vb;
            g_vb_acc += d > 3u ? 1u : (uint32_t)d;      /* a gap (the host stopped) counts as one frame: the tribute time stands still */
            g_ms = (int)(g_vb_acc * 1000u / 60u);
            if (g_ms >= METRO_TRIBUTE_TOTAL_MS) psp_log("tribute: hold over vb=%llu\n", (unsigned long long)vb);
        }
        if (g_ms < METRO_TRIBUTE_TOTAL_MS && psp_read32(METRO_SCENE_FADE_ALPHA) > 240u) psp_write32(METRO_SCENE_FADE_ALPHA, 240u);
    }
    METRO_REAL(METRO_FN_SCENE_STEP)();
}

/* ---- the text ---- */
typedef struct { uint8_t *cov; int w, h, x, y; } line_t;
static line_t g_line[2];
static int g_built_h;

static void free_lines(void) {
    for (int i = 0; i < 2; i++) { free(g_line[i].cov); memset(&g_line[i], 0, sizeof g_line[i]); }
}

/* Rasterises `s` (ASCII) at `em` pixels into an 8-bit coverage box whose ink is centred at (cx, cy) in the frame. */
static void build_line(line_t *L, const unsigned char *ttf, const char *s, float em, float cx, float cy) {
    stbtt_fontinfo f;
    if (!stbtt_InitFont(&f, ttf, stbtt_GetFontOffsetForIndex(ttf, 0))) return;
    float sc = stbtt_ScaleForMappingEmToPixels(&f, em), pen = 0.0f;
    int x0 = 1 << 20, x1 = -(1 << 20), y0 = 1 << 20, y1 = -(1 << 20), n = (int)strlen(s);
    for (int pass = 0; pass < 2; pass++) {
        pen = 0.0f;
        for (int i = 0; i < n; i++) {
            int adv, lsb, gx0, gy0, gx1, gy1;
            stbtt_GetCodepointHMetrics(&f, s[i], &adv, &lsb);
            stbtt_GetCodepointBitmapBoxSubpixel(&f, s[i], sc, sc, pen - (float)(int)pen, 0.0f, &gx0, &gy0, &gx1, &gy1);
            int ix = (int)pen;
            if (pass == 0) {
                if (s[i] != ' ') { if (ix + gx0 < x0) x0 = ix + gx0; if (ix + gx1 > x1) x1 = ix + gx1; if (gy0 < y0) y0 = gy0; if (gy1 > y1) y1 = gy1; }
            } else if (s[i] != ' ' && gx1 > gx0 && gy1 > gy0) {
                int gw = gx1 - gx0, gh = gy1 - gy0;
                uint8_t *tmp = (uint8_t *)calloc((size_t)gw * (size_t)gh, 1);
                if (tmp) {
                    stbtt_MakeCodepointBitmapSubpixel(&f, tmp, gw, gh, gw, sc, sc, pen - (float)ix, 0.0f, s[i]);
                    for (int yy = 0; yy < gh; yy++)
                        for (int xx = 0; xx < gw; xx++) {
                            uint8_t *d = &L->cov[(size_t)(gy0 - y0 + yy) * (size_t)L->w + (size_t)(ix + gx0 - x0 + xx)];
                            int v = *d + tmp[yy * gw + xx];
                            *d = (uint8_t)(v > 255 ? 255 : v);
                        }
                    free(tmp);
                }
            }
            pen += (float)adv * sc;
            if (i + 1 < n) pen += (float)stbtt_GetCodepointKernAdvance(&f, s[i], s[i + 1]) * sc;
        }
        if (pass == 0) {
            if (x1 <= x0 || y1 <= y0) return;
            L->w = x1 - x0; L->h = y1 - y0;
            L->cov = (uint8_t *)calloc((size_t)L->w * (size_t)L->h, 1);
            if (!L->cov) { L->w = L->h = 0; return; }
            L->x = (int)(cx - (float)L->w * 0.5f + 0.5f); L->y = (int)(cy - (float)L->h * 0.5f + 0.5f);
        }
    }
}

/* Layout measured on the Respect clip (1280x800): both lines ~3.7% of the height, ink centred at 45.8% and 51.5%. */
static void build_lines(int w, int h) {
    free_lines();
    float em = (float)h * 0.037f;
    build_line(&g_line[0], k_light, "In memory of our friends", em, (float)w * 0.5f, (float)h * 0.458f);
    build_line(&g_line[1], k_bold, "Panamaman", em, (float)w * 0.5f, (float)h * 0.515f);
    g_built_h = h;
}

static int tribute_alpha(void) { return g_hold ? metro_tribute_alpha(g_ms) : 0; }

/* Draws over whatever is in `px` (the host may call it over black and over white to split colour and coverage). */
static int overlay(uint32_t *px, int w, int h) {
    int a = tribute_alpha();
    if (a <= 0) return 0;
    if (h != g_built_h || !g_line[0].cov) build_lines(w, h);
    for (int i = 0; i < 2; i++) {
        const line_t *L = &g_line[i];
        if (!L->cov) continue;
        for (int yy = 0; yy < L->h; yy++) {
            int y = L->y + yy;
            if (y < 0 || y >= h) continue;
            for (int xx = 0; xx < L->w; xx++) {
                int x = L->x + xx, c = L->cov[yy * L->w + xx] * a / 255;
                if (c == 0 || x < 0 || x >= w) continue;
                uint32_t p = px[(size_t)y * (size_t)w + (size_t)x], o = p & 0xFF000000u;
                for (int s = 0; s < 24; s += 8) o |= (uint32_t)((int)((p >> s) & 255u) + (255 - (int)((p >> s) & 255u)) * c / 255) << s;
                px[(size_t)y * (size_t)w + (size_t)x] = o;
            }
        }
    }
    return 1;
}

static uint64_t overlay_gen(void) {
    int a = tribute_alpha();
    return a > 0 ? (uint64_t)a + 1u : 0u;         /* same picture, same number: the host keeps its layer while the text is still */
}

void metro_tribute_init(void) {
    psp_window_set_overlay(overlay);
    psp_window_set_overlay_gen(overlay_gen);
}
