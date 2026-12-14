/* Pentavision .tpa/.tpk helpers used by the Link Charts overlay (linkcharts.c). Pure code: no game data, no I/O.
 * The cipher is injected (AES-128-ECB, key read from the player's own EBOOT at run time). */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef void (*lk_crypt_fn)(void *ctx, uint8_t *buf, size_t blocks, int decrypt);   /* in place, 16-byte blocks */

/* djb2 (h*33+c, h0=5381) of the lower-cased path: the name hash of every container record. */
uint32_t lk_djb2(const char *path);
/* LZO1X decode; returns the output size or -1 on bad input. */
int64_t lk_lzo1x_decompress(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap);
/* Literal-only LZO1X stream (valid, uncompressed). `out` needs lk_lzo1x_store_cap(n) bytes; returns the size. */
size_t lk_lzo1x_store_cap(size_t n);
size_t lk_lzo1x_store(const uint8_t *in, size_t n, uint8_t *out);

typedef struct { uint32_t hash; uint32_t size; uint8_t *data; } lk_rec;   /* data: decoded copy, owned by the list */
typedef struct { lk_rec *rec; size_t n; uint8_t hdr[12]; } lk_tpk;

/* Parse a whole .tpk image: header, optional AES of the body (hdr[5]), records [hash,csize,off,0]+data, optional LZO
 * (hdr[4]). Returns 0 and fills `out` (free with lk_tpk_free), or -1. `buf` is decrypted in place. */
int lk_tpk_parse(uint8_t *buf, size_t len, lk_crypt_fn crypt, void *cctx, lk_tpk *out);
void lk_tpk_free(lk_tpk *t);
/* Build a .tpk image with the header of `hdr` (hdr[4] LZO flag: records are stored with lk_lzo1x_store; hdr[5]: body
 * encrypted). Returns a malloc'd image and its size in *len. */
uint8_t *lk_tpk_build(const uint8_t hdr[12], const lk_rec *rec, size_t n, lk_crypt_fn crypt, void *cctx, size_t *len);

/* Text helper: copy `in` to `out` and add a line `add` after every line equal to `after` (the new line takes the same line end; after a
 * last line with none, "\r\n" comes first). Returns the output size, the number of insertions in *count. `out` needs n + count * (strlen(add) + 2)
 * bytes: n + n * (strlen(add) + 2) / strlen(after) is a bound. */
size_t lk_text_insert_after(const uint8_t *in, size_t n, const char *after, const char *add, uint8_t *out, int *count);
/* Text helper: copy `in` to `out` without the lines equal to `drop` (same line-end rules). Returns the output size, *count lines dropped. */
size_t lk_text_drop_line(const uint8_t *in, size_t n, const char *drop, uint8_t *out, int *count);
