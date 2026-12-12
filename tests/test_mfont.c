/* test_mfont.c -- the Noto subsets answer for Latin, Hangul, kana and level 1 kanji, proportionally, and say so for what they lack. */
#undef NDEBUG          /* the asserts call mfont_metrics: a release build must keep them */
#include "mfont.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    mfont_glyph g, w, i;
    assert(mfont_metrics('A', 0, 12.0f, &g) && g.bw > 4 && g.bh > 6 && g.top > 4);
    assert(mfont_metrics('W', 0, 12.0f, &w) && mfont_metrics('i', 0, 12.0f, &i) && w.adv > i.adv * 2.0f);   /* proportional */
    assert(mfont_metrics(' ', 0, 12.0f, &g) && g.adv > 1.0f && g.bw == 0);
    assert(mfont_metrics(0xD55C, 0, 12.0f, &g) && g.adv > 9.0f && g.bw > 6);          /* Hangul syllable (CJK face) */
    assert(mfont_metrics(0x3042, 0, 12.0f, &g) && g.bw > 6);                          /* hiragana */
    assert(mfont_metrics(0xFF21, 0, 12.0f, &g) && g.adv > 10.0f);                     /* fullwidth A: a real wide glyph */
    assert(mfont_metrics('A', 1, 12.0f, &g) && mfont_metrics('A', 0, 12.0f, &w) && g.adv >= w.adv);   /* bold is not narrower */
    assert(mfont_metrics(0x623B, 0, 12.0f, &g) && g.bw > 6);                          /* a level 1 kanji (the Japanese "return to title") */
    assert(!mfont_metrics(0x4E02, 0, 12.0f, &g) && g.adv == 6.0f);                    /* outside JIS X 0208 level 1: half an em, no bitmap */
    assert(mfont_metrics('A', 0, 24.0f, &g) && mfont_metrics('A', 0, 12.0f, &w) && g.adv > w.adv * 1.9f);   /* scales with the em */
    /* rasterising gives ink, anti-aliased (some value between 0 and 255) */
    assert(mfont_metrics('o', 0, 24.0f, &g));
    uint8_t *cov = (uint8_t *)calloc((size_t)g.bw * (size_t)g.bh, 1);
    int ink = 0, mid = 0;
    mfont_raster('o', 0, 24.0f, &g, cov);
    for (int k = 0; k < g.bw * g.bh; k++) { ink += cov[k] > 0; mid += cov[k] > 0 && cov[k] < 255; }
    assert(ink > 20 && mid > 5);
    free(cov);
    /* UTF-8 width = sum of the code points' advances; a bad byte is one U+FFFD (no face: half an em) */
    assert(mfont_metrics(0xD55C, 0, 12.0f, &g) && mfont_metrics(0xAE00, 0, 12.0f, &w));
    const float sum = g.adv + w.adv, wd = mfont_width("\xED\x95\x9C\xEA\xB8\x80", 0, 12.0f);   /* 한글 */
    assert(wd > sum - 0.001f && wd < sum + 0.001f);
    assert(mfont_width("\xFF", 0, 12.0f) > 0.0f);
    puts("mfont ok");
    return 0;
}
