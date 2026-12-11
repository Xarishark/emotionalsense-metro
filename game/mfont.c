/* mfont.c -- see mfont.h. The glyphs are rasterised with stb_truetype from the embedded Noto subsets. */
#include "mfont.h"

#include <psprecomp/log.h>

#include "stb_truetype.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const unsigned char k_regular[] = {
#include "noto_regular.inc"
};
static const unsigned char k_bold[] = {
#include "noto_bold.inc"
};
static const unsigned char k_kr[] = {
#include "noto_kr.inc"
};
static const unsigned char k_jp[] = {
#include "noto_jp.inc"
};

enum { F_REG, F_BOLD, F_KR, F_JP, F_N };
static stbtt_fontinfo g_f[F_N];
static atomic_int g_ready;           /* 0 not yet, 1 loaded, -1 failed */

static int init(void) {
    int r = atomic_load(&g_ready);
    if (r) return r > 0;
    const unsigned char *d[F_N] = { k_regular, k_bold, k_kr, k_jp };
    stbtt_fontinfo f[F_N];
    int ok = 1;
    for (int i = 0; i < F_N; i++) ok = ok && stbtt_InitFont(&f[i], d[i], stbtt_GetFontOffsetForIndex(d[i], 0));
    if (ok) memcpy(g_f, f, sizeof g_f);     /* two threads may race here: both write the same values */
    atomic_store(&g_ready, ok ? 1 : -1);
    return ok;
}

/* the face for a code point: the Latin one of the weight asked for, else Hangul, else kana / kanji; NULL when none has it */
static const stbtt_fontinfo *face(uint32_t cp, int bold, int *gi) {
    if (!init()) return NULL;
    const stbtt_fontinfo *f = &g_f[bold ? F_BOLD : F_REG];
    if ((*gi = stbtt_FindGlyphIndex(f, (int)cp)) != 0) return f;
    for (int k = F_KR; k <= F_JP; k++) {
        f = &g_f[k];
        if ((*gi = stbtt_FindGlyphIndex(f, (int)cp)) != 0) return f;
    }
    return NULL;
}

int mfont_metrics(uint32_t cp, int bold, float em, mfont_glyph *g) {
    int gi;
    const stbtt_fontinfo *f = face(cp, bold, &gi);
    memset(g, 0, sizeof *g);
    if (!f) { g->adv = em * 0.5f; return 0; }
    const float sc = stbtt_ScaleForMappingEmToPixels(f, em);
    int adv, lsb, x0, y0, x1, y1;
    stbtt_GetGlyphHMetrics(f, gi, &adv, &lsb);
    stbtt_GetGlyphBitmapBox(f, gi, sc, sc, &x0, &y0, &x1, &y1);
    g->adv = (float)adv * sc;
    g->bw = x1 - x0; g->bh = y1 - y0;
    g->left = x0; g->top = -y0;
    return 1;
}

void mfont_raster(uint32_t cp, int bold, float em, const mfont_glyph *g, uint8_t *dst) {
    int gi;
    const stbtt_fontinfo *f = face(cp, bold, &gi);
    if (!f || g->bw <= 0 || g->bh <= 0) return;
    const float sc = stbtt_ScaleForMappingEmToPixels(f, em);
    stbtt_MakeGlyphBitmap(f, dst, g->bw, g->bh, g->bw, sc, sc, gi);
}

float mfont_ascent(int bold, float em) {
    if (!init()) return em * 0.9f;
    const stbtt_fontinfo *f = &g_f[bold ? F_BOLD : F_REG];
    int a, d, l;
    stbtt_GetFontVMetrics(f, &a, &d, &l);
    return (float)a * stbtt_ScaleForMappingEmToPixels(f, em);
}

float mfont_line(int bold, float em) {
    if (!init()) return em * 1.2f;
    const stbtt_fontinfo *f = &g_f[bold ? F_BOLD : F_REG];
    int a, d, l;
    stbtt_GetFontVMetrics(f, &a, &d, &l);
    return (float)(a - d + l) * stbtt_ScaleForMappingEmToPixels(f, em);
}

/* next code point of a UTF-8 string (a bad byte is skipped as U+FFFD); advances *s */
static uint32_t next_cp(const unsigned char **s) {
    const unsigned char *p = *s;
    uint32_t c = *p++;
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (c >= 0x80 && !n) { *s = p; return 0xFFFD; }
    if (n) c &= 0x3Fu >> n;
    for (; n; n--) {
        if ((*p & 0xC0) != 0x80) { *s = p; return 0xFFFD; }
        c = (c << 6) | (*p++ & 0x3Fu);
    }
    *s = p;
    return c;
}

float mfont_width(const char *utf8, int bold, float em) {
    float w = 0;
    for (const unsigned char *s = (const unsigned char *)utf8; *s;) {
        mfont_glyph g;
        mfont_metrics(next_cp(&s), bold, em, &g);
        w += g.adv;
    }
    return w;
}

void mfont_draw(uint32_t *px, int w, int h, const char *utf8, int bold, float em, float x, float y, unsigned rgb, float alpha) {
    const int cr = (int)(rgb >> 16 & 255), cg = (int)(rgb >> 8 & 255), cb = (int)(rgb & 255);
    float pen = x;
    for (const unsigned char *s = (const unsigned char *)utf8; *s;) {
        const uint32_t cp = next_cp(&s);
        mfont_glyph g;
        mfont_metrics(cp, bold, em, &g);
        if (g.bw > 0 && g.bh > 0) {
            uint8_t *cov = (uint8_t *)calloc((size_t)g.bw * (size_t)g.bh, 1);
            if (cov) {
                mfont_raster(cp, bold, em, &g, cov);
                const int ox = (int)floorf(pen + 0.5f) + g.left, oy = (int)floorf(y + 0.5f) - g.top;
                for (int j = 0; j < g.bh; j++) {
                    const int yy = oy + j;
                    if (yy < 0 || yy >= h) continue;
                    for (int i = 0; i < g.bw; i++) {
                        const int xx = ox + i, c = (int)((float)cov[j * g.bw + i] * alpha);
                        if (c == 0 || xx < 0 || xx >= w) continue;
                        uint32_t *d = &px[(size_t)yy * (size_t)w + (size_t)xx];
                        const int pr = (int)(*d & 255u), pg = (int)(*d >> 8 & 255u), pb = (int)(*d >> 16 & 255u);
                        *d = 0xFF000000u | (uint32_t)(pr + (cr - pr) * c / 255) | (uint32_t)(pg + (cg - pg) * c / 255) << 8 |
                             (uint32_t)(pb + (cb - pb) * c / 255) << 16;
                    }
                }
                free(cov);
            }
        }
        pen += g.adv;
    }
}

/* ---- the trace ---- */
static uint8_t g_seen[0x10000 / 8];
static atomic_int g_n_seen, g_n_missing;

void mfont_seen(uint32_t cp, int found) {
    cp &= 0xFFFFu;
    const uint8_t bit = (uint8_t)(1u << (cp & 7));
    if (g_seen[cp >> 3] & bit) return;
    g_seen[cp >> 3] |= bit;
    atomic_fetch_add(&g_n_seen, 1);
    if (!found) { atomic_fetch_add(&g_n_missing, 1); psp_log("font: U+%04X asked for, no face has it\n", cp); }
}

void mfont_report(void) {
    if (!atomic_load(&g_n_seen)) return;
    psp_log("font: %d distinct code points asked for, %d missing\n", atomic_load(&g_n_seen), atomic_load(&g_n_missing));
    /* ranges of what was asked for, to size the subset */
    static const struct { uint32_t a, b; const char *n; } R[] = {
        { 0x20, 0x7E, "ASCII" }, { 0xA0, 0x24F, "Latin-1/Ext" }, { 0x370, 0x4FF, "Greek/Cyrillic" }, { 0x2000, 0x2BFF, "punct/symbols" },
        { 0x3000, 0x30FF, "CJK punct/kana" }, { 0x3130, 0x318F, "jamo compat" }, { 0x4E00, 0x9FFF, "Han" }, { 0xAC00, 0xD7A3, "Hangul syllables" },
        { 0xFF00, 0xFFEF, "fullwidth" } };
    for (size_t r = 0; r < sizeof R / sizeof R[0]; r++) {
        int n = 0;
        for (uint32_t c = R[r].a; c <= R[r].b; c++) if (g_seen[c >> 3] & (1u << (c & 7))) n++;
        if (n) psp_log("font:   %-18s %d\n", R[r].n, n);
    }
}
