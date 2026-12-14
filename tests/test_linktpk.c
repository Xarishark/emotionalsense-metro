/* Synthetic checks of game/linktpk.c (djb2, LZO1X, .tpk build/parse with a toy cipher). No game data. */
#undef NDEBUG
#include "../game/linktpk.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void xor_crypt(void *ctx, uint8_t *b, size_t blocks, int decrypt) {   /* toy "cipher": same both ways */
    (void)ctx; (void)decrypt;
    for (size_t i = 0; i < blocks * 16; i++) b[i] ^= (uint8_t)(0x5A + i % 7);
}

int main(void) {
    assert(lk_djb2("a") == 5381u * 33 + 97);
    assert(lk_djb2("Song/ABC") == lk_djb2("song/abc"));   /* lower-cased */

    /* LZO1X: literal-only stream, short and long, round trip */
    for (size_t n = 0; n < 3000; n += (n < 300 ? 1 : 97)) {
        uint8_t *src = malloc(n + 1), *enc = malloc(lk_lzo1x_store_cap(n)), *dec = malloc(n + 1);
        for (size_t i = 0; i < n; i++) src[i] = (uint8_t)(i * 31 + 7);
        size_t el = lk_lzo1x_store(src, n, enc);
        assert(lk_lzo1x_decompress(enc, el, dec, n + 1) == (int64_t)n && !memcmp(src, dec, n));
        assert(lk_lzo1x_decompress(enc, el > 3 ? el - 3 : 0, dec, n + 1) < 0 || n == 0);   /* truncated end marker */
        free(src); free(enc); free(dec);
    }
    /* a stream with a match: literals "abcd", then copy 4 bytes from distance 4 (M2 opcode), then the end marker */
    {
        const uint8_t s[] = { 17 + 4, 'a', 'b', 'c', 'd', 0x6C /* len 4: (t>>5)+1=4 ; d=1+((t>>2)&7)+(b<<3) */, 0x00, 0x11, 0x00, 0x00 };
        uint8_t out[16];
        /* t=0x6C: len=(0x6C>>5)+1=4, d=1+((0x6C>>2)&7)+(0<<3)=1+3=4 */
        assert(lk_lzo1x_decompress(s, sizeof s, out, sizeof out) == 8 && !memcmp(out, "abcdabcd", 8));
    }
    uint8_t junk[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
    uint8_t o[8];
    assert(lk_lzo1x_decompress(junk, 4, o, 8) < 0);   /* never reads or writes out of bounds */

    /* .tpk: build (LZO + cipher) then parse back */
    uint8_t hdr[12] = { 0xDE, 0xC0, 4, 0, 1, 1, 0, 0, 0, 0, 0, 0 };
    lk_rec r[2] = { { lk_djb2("x/one"), 5, (uint8_t *)"hello" }, { lk_djb2("x/two"), 300, malloc(300) } };
    memset(r[1].data, 'z', 300);
    size_t len;
    uint8_t *img = lk_tpk_build(hdr, r, 2, xor_crypt, NULL, &len);
    assert(img && len > 12 && img[5] == 1 && img[6] == 2);
    lk_tpk t;
    assert(lk_tpk_parse(img, len, xor_crypt, NULL, &t) == 0 && t.n == 2);
    assert(t.rec[0].hash == r[0].hash && t.rec[0].size == 5 && !memcmp(t.rec[0].data, "hello", 5));
    assert(t.rec[1].size == 300 && t.rec[1].data[299] == 'z');
    lk_tpk_free(&t); free(img); free(r[1].data);
    img = malloc(20); memset(img, 0, 20); img[6] = 5;   /* 5 records claimed, none present */
    assert(lk_tpk_parse(img, 20, xor_crypt, NULL, &t) < 0);
    free(img);
    puts("test_linktpk OK");
    return 0;
}
