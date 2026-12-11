/* mfont.h -- Noto Sans text for the host (Round 23): the sceLibFont stand-in and the host's own dialogs.
 * Faces: Noto Sans Regular and Bold (Latin, Greek, Cyrillic), Noto Sans CJK KR Regular (Hangul) and Noto Sans CJK JP Regular
 * (kana, CJK punctuation, fullwidth forms, the kanji of JIS X 0208 level 1), subsets of third_party/noto. A code point goes to
 * the first face that has it; none: nothing is drawn. */
#ifndef METRO_MFONT_H
#define METRO_MFONT_H

#include <stdint.h>

typedef struct {
    float adv;                  /* pen advance, pixels */
    int bw, bh;                 /* bitmap size (0 for a blank glyph) */
    int left, top;              /* bitmap left edge from the pen, bitmap top edge above the baseline */
} mfont_glyph;

/* metrics of `cp` at `em` pixels (em box height); returns 0 when no face has the code point (then adv is half an em) */
int mfont_metrics(uint32_t cp, int bold, float em, mfont_glyph *g);
/* 8-bit coverage of the glyph into `dst` (bw*bh bytes, pitch bw); `g` from mfont_metrics */
void mfont_raster(uint32_t cp, int bold, float em, const mfont_glyph *g, uint8_t *dst);
/* The Latin face's vertical metrics at `em`: baseline below the top of the line box, and the line height */
float mfont_ascent(int bold, float em);
float mfont_line(int bold, float em);

/* UTF-8 text for the host's dialogs */
float mfont_width(const char *utf8, int bold, float em);
/* Draws `utf8` with the left end of the baseline at (x, y) in the 0xAABBGGRR frame `px` (w x h), colour 0xRRGGBB, alpha 0..1 */
void mfont_draw(uint32_t *px, int w, int h, const char *utf8, int bold, float em, float x, float y, unsigned rgb, float alpha);

/* Trace of what the game asked for (EMOTIONALSENSE_METRO_TRACE_FONT=1): a log line per new code point and a summary */
void mfont_seen(uint32_t cp, int found);
void mfont_report(void);

#endif
