/* texqueue.c -- the launcher's background texture upscaler, seen from the game (Round 28; the P3's es_tex_tick, adapted).
 *
 * <EMOTIONALSENSE_TEX_QUEUE>/.scene says "play" while a song is on (the MainGame scene, Club Tour included) and "out" otherwise, written
 * only when that changes (temp file + rename): the launcher upscales only outside a song. <queue>/.status ("run <n> <seq>",
 * "done <n> <seq>", "idle 0 <seq>") is read at most once a second and never during a song; a small box in the bottom right corner
 * fades in when a batch starts ("run") and once per "done" <seq>, stays 3 seconds and fades out. It takes no input and has a generation
 * of its own, so it costs nothing while it stands still. Without the env var nothing is written, read or drawn. */
#include "edition.h"
#include "mfont.h"
#include "overlay.h"
#include "texqueue.h"

#if METRO_HAS_TEXQUEUE

#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#  include <windows.h>
#endif

enum { TOAST_IN = 15, TOAST_HOLD = 180, TOAST_OUT = 30, STATUS_EVERY = 60 };   /* vblanks */

static char g_dir[1100];
static int g_scene_play = -1;                       /* what .scene holds: 1 play, 0 out, -1 nothing written yet */
static atomic_int g_kind, g_n;                      /* 0 none, 1 run, 2 done; the count shown */
static atomic_int g_out;                            /* the scene is outside a song (the notice may show) */
static unsigned g_seen;                             /* the last "done" sequence number shown */
static unsigned long long g_status_vb;
static _Atomic unsigned long long g_start;          /* the vblank the box appeared */

static void write_atomic(const char *name, const char *text) {
    char path[1200], tmp[1210];
    snprintf(path, sizeof path, "%s/%s", g_dir, name);
    snprintf(tmp, sizeof tmp, "%s.part", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return;
    fputs(text, f);
    fclose(f);
#ifdef _WIN32
    MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING);
#else
    if (rename(tmp, path) != 0) remove(tmp);
#endif
}

void metro_texqueue_tick(void) {
    if (!g_dir[0]) return;
    const int play = psp_read32(METRO_SCENE_WORD) == METRO_SCENE_MAINGAME;
    const unsigned long long vb = psp_display_vblanks();
    if (play != g_scene_play) {
        g_scene_play = play;
        atomic_store(&g_out, !play);
        write_atomic(".scene", play ? "play\n" : "out\n");
        psp_log("texqueue: scene %s vb=%llu\n", play ? "play" : "out", vb);
    }
    if (play) { atomic_store(&g_kind, 0); return; }
    if (g_status_vb && vb - g_status_vb < STATUS_EVERY) return;
    g_status_vb = vb ? vb : 1;
    char path[1200], st[16] = "";
    int n = 0;
    unsigned seq = 0;
    snprintf(path, sizeof path, "%s/.status", g_dir);
    FILE *f = fopen(path, "rb");
    if (!f) { if (atomic_load(&g_kind) == 1) atomic_store(&g_kind, 0); return; }
    const int ok = fscanf(f, "%15s %d %u", st, &n, &seq) == 3;
    fclose(f);
    if (!ok) return;
    if (!strcmp(st, "run")) {
        if (atomic_load(&g_kind) != 1) atomic_store(&g_start, vb);
        atomic_store(&g_n, n);
        atomic_store(&g_kind, 1);
    } else if (!strcmp(st, "done")) {
        if (seq != g_seen) { g_seen = seq; atomic_store(&g_start, vb); atomic_store(&g_n, n); atomic_store(&g_kind, 2); }
    } else if (atomic_load(&g_kind) == 1) atomic_store(&g_kind, 0);
}

/* the box's opacity now: 0 to 1 over TOAST_IN vblanks, 1 for TOAST_HOLD, back to 0 over TOAST_OUT; 0 when there is nothing to show */
static float alpha_now(void) {
    if (!atomic_load(&g_out) || !atomic_load(&g_kind)) return 0.0f;
    const unsigned long long t = psp_display_vblanks() - atomic_load(&g_start);
    if (t < TOAST_IN) return (float)(t + 1) / TOAST_IN;
    if (t < TOAST_IN + TOAST_HOLD) return 1.0f;
    if (t < TOAST_IN + TOAST_HOLD + TOAST_OUT) return (float)(TOAST_IN + TOAST_HOLD + TOAST_OUT - t) / TOAST_OUT;
    return 0.0f;
}

static uint64_t notice_gen(void) {
    const float a = alpha_now();
    if (a <= 0.0f) return 0;
    uint64_t h = 14695981039346656037ull;
    h = (h ^ (uint64_t)atomic_load(&g_kind)) * 1099511628211ull;
    h = (h ^ (uint64_t)(unsigned)atomic_load(&g_n)) * 1099511628211ull;
    h = (h ^ (uint64_t)(a * 255.0f)) * 1099511628211ull;
    return h | 1u;
}

/* 0xAABBGGRR pixel blend of rgb at coverage a (0..1) */
static void blend_px(uint32_t *px, int w, int h, int x, int y, unsigned rgb, float a) {
    if (x < 0 || y < 0 || x >= w || y >= h || a <= 0.0f) return;
    uint32_t *d = &px[(size_t)y * (size_t)w + (size_t)x];
    const float ia = 1.0f - a;
    const unsigned dr = *d & 255u, dg = *d >> 8 & 255u, db = *d >> 16 & 255u, da = *d >> 24;
    const unsigned oa = (unsigned)(a * 255.0f + da * ia);
    *d = (unsigned)((rgb >> 16 & 255u) * a + dr * ia) | (unsigned)((rgb >> 8 & 255u) * a + dg * ia) << 8 |
         (unsigned)((rgb & 255u) * a + db * ia) << 16 | (oa > 255u ? 255u : oa) << 24;
}

/* rounded box x0..x1, y0..y1 (radius r): `rgb` at `a` inside, and a ring of `ring` pixels in `rgb2` */
static void rbox(uint32_t *px, int w, int h, float x0, float y0, float x1, float y1, float r, float ring, unsigned rgb, float a, unsigned rgb2, float a2) {
    for (int y = (int)y0; y <= (int)y1; y++)
        for (int x = (int)x0; x <= (int)x1; x++) {
            const float cx = fminf(fmaxf((float)x + 0.5f, x0 + r), x1 - r), cy = fminf(fmaxf((float)y + 0.5f, y0 + r), y1 - r);
            const float d = hypotf((float)x + 0.5f - cx, (float)y + 0.5f - cy) - r;   /* < 0: inside */
            if (d > 0.5f) continue;
            const float edge = d > -0.5f ? 0.5f - d : 1.0f;                          /* soft outer edge */
            blend_px(px, w, h, x, y, rgb, a * edge);
            if (d > -ring) blend_px(px, w, h, x, y, rgb2, a2 * edge * fminf(1.0f, d + ring));
        }
}

static int notice_draw(uint32_t *px, int w, int h) {
    const float a = alpha_now();
    if (a <= 0.0f) return 0;
    const float s = (float)w / 480.0f;
    char t[48];
    snprintf(t, sizeof t, atomic_load(&g_kind) == 2 ? "Textures upscaled (%d)" : "Upscaling textures (%d)", atomic_load(&g_n));
    const float em = 8.0f * s, bw = mfont_width(t, 1, em) + 14.0f * s, bh = 15.0f * s;
    const float x1 = (float)w - 8.0f * s, y1 = (float)h - 8.0f * s, x0 = x1 - bw, y0 = y1 - bh;
    rbox(px, w, h, x0, y0, x1, y1, 5.0f * s, 0.8f * s, 0x202020, 0.88f * a, 0xE08A00, a);
    mfont_draw(px, w, h, t, 1, em, x0 + 7.0f * s, y0 + bh * 0.5f + 0.357f * em, 0xFFFFFF, a);
    return 1;
}

void metro_texqueue_init(void) {
    g_dir[0] = '\0'; g_scene_play = -1;
    atomic_store(&g_kind, 0); atomic_store(&g_n, 0); atomic_store(&g_out, 0);
    g_seen = 0; g_status_vb = 0; atomic_store(&g_start, 0);
    const char *q = getenv("EMOTIONALSENSE_TEX_QUEUE");
    if (!q || !*q) return;
    snprintf(g_dir, sizeof g_dir, "%s", q);
    metro_overlay_add(notice_draw, notice_gen);
}
#else /* edition without this feature: the options stay accepted and have no effect */
void metro_texqueue_init(void) {}
void metro_texqueue_tick(void) {}
#endif
