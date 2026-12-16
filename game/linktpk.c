#include "linktpk.h"
#include <stdlib.h>
#include <string.h>

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

uint32_t lk_djb2(const char *s) {
    uint32_t h = 5381;
    for (; *s; s++) h = h * 33u + (uint32_t)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
    return h;
}

/* Same algorithm as the game's decoder (0xE8048) and the kernel's lzo1x_decompress_safe. */
int64_t lk_lzo1x_decompress(const uint8_t *in, size_t n, uint8_t *out, size_t cap) {
    size_t i = 0, o = 0;
    int state = 0;
#define NEED(k) do { if (i + (k) > n) return -1; } while (0)
#define LIT(k) do { size_t _k = (k); NEED(_k); if (o + _k > cap) return -1; memcpy(out + o, in + i, _k); o += _k; i += _k; } while (0)
#define MATCH(len, d) do { size_t _l = (len), _d = (d); if (_d > o || o + _l > cap) return -1; \
        for (size_t _j = 0; _j < _l; _j++, o++) out[o] = out[o - _d]; } while (0)
#define EXT(base, var) do { size_t _b = (base); for (;;) { NEED(1); if (in[i]) break; _b += 255; i++; } var = _b + in[i++]; } while (0)
    NEED(1);
    if (in[0] > 17) { size_t k = in[0] - 17; i = 1; LIT(k); state = k >= 4 ? 4 : (int)k; }
    for (;;) {
        NEED(1);
        size_t t = in[i++], l, d;
        if (t < 16) {
            if (state == 0) {
                { size_t c = t; if (t == 0) EXT(15, c); else c = t; LIT(c + 3); }
                NEED(1); t = in[i++];
                if (t < 16) {
                    NEED(1); d = 2049 + (t >> 2) + ((size_t)in[i++] << 2);
                    MATCH(3, d); state = (int)(t & 3); if (state) LIT((size_t)state);
                    continue;
                }
            } else if (state == 4) {
                NEED(1); d = 2049 + (t >> 2) + ((size_t)in[i++] << 2);
                MATCH(3, d); state = (int)(t & 3); if (state) LIT((size_t)state);
                continue;
            } else {
                NEED(1); d = 1 + (t >> 2) + ((size_t)in[i++] << 2);
                MATCH(2, d); state = (int)(t & 3); if (state) LIT((size_t)state);
                continue;
            }
        }
        if (t >= 64) {
            NEED(1); d = 1 + ((t >> 2) & 7) + ((size_t)in[i++] << 3); l = (t >> 5) + 1; state = (int)(t & 3);
        } else if (t >= 32) {
            l = t & 31; if (l == 0) EXT(31, l);
            l += 2; NEED(2); d = 1 + ((in[i] | (in[i + 1] << 8)) >> 2); state = in[i] & 3; i += 2;
        } else {
            l = t & 7; if (l == 0) EXT(7, l);
            l += 2; NEED(2); unsigned v = in[i] | (in[i + 1] << 8);
            d = 16384 + ((t & 8) << 11) + (v >> 2); state = (int)(v & 3); i += 2;
            if (d == 16384) return (int64_t)o;
        }
        MATCH(l, d);
        if (state) LIT((size_t)state);
    }
#undef NEED
#undef LIT
#undef MATCH
#undef EXT
}

size_t lk_lzo1x_store_cap(size_t n) { return n + n / 255 + 32; }

size_t lk_lzo1x_store(const uint8_t *in, size_t n, uint8_t *out) {
    size_t o = 0;
    if (n == 0) { out[0] = 0x11; out[1] = out[2] = 0; return 3; }   /* a leading byte <= 17 would be read as an opcode */
    if (n <= 238) out[o++] = (uint8_t)(17 + n);
    else {
        size_t v = n - 18, k = (v - 1) / 255;
        out[o++] = 0;
        for (size_t j = 0; j < k; j++) out[o++] = 0;
        out[o++] = (uint8_t)(v - 255 * k);
    }
    memcpy(out + o, in, n); o += n;
    out[o++] = 0x11; out[o++] = 0; out[o++] = 0;
    return o;
}

void lk_tpk_free(lk_tpk *t) {
    for (size_t i = 0; i < t->n; i++) free(t->rec[i].data);
    free(t->rec); t->rec = NULL; t->n = 0;
}

int lk_tpk_parse(uint8_t *buf, size_t len, lk_crypt_fn crypt, void *cctx, lk_tpk *out) {
    memset(out, 0, sizeof *out);
    if (len < 12) return -1;
    memcpy(out->hdr, buf, 12);
    size_t count = buf[6] | (buf[7] << 8);
    uint8_t *body = buf + 12; size_t bl = len - 12;
    if (buf[5] == 1) crypt(cctx, body, bl / 16, 1);
    out->rec = calloc(count ? count : 1, sizeof *out->rec);
    if (!out->rec) return -1;
    size_t p = 0;
    for (size_t k = 0; k < count; k++) {
        if (p + 16 > bl) goto bad;
        uint32_t h = rd32(body + p), cs = rd32(body + p + 4);
        if (cs > bl - p - 16) goto bad;
        const uint8_t *src = body + p + 16;
        uint8_t *d;
        size_t dl;
        if (buf[4] == 1) {   /* LZO: the decoded size is not stored; grow until it fits */
            size_t cap = (size_t)cs * 8 + 4096;
            for (;;) {
                d = malloc(cap);
                if (!d) goto bad;
                int64_t r = lk_lzo1x_decompress(src, cs, d, cap);
                if (r >= 0) { dl = (size_t)r; break; }
                free(d);
                if (cap >= ((size_t)1 << 28)) goto bad;
                cap *= 4;
            }
        } else {
            d = malloc(cs ? cs : 1);
            if (!d) goto bad;
            memcpy(d, src, cs); dl = cs;
        }
        out->rec[k] = (lk_rec){ h, (uint32_t)dl, d };
        out->n = k + 1;
        p += 16 + cs;
    }
    return 0;
bad:
    lk_tpk_free(out);
    return -1;
}

uint8_t *lk_tpk_build(const uint8_t hdr[12], const lk_rec *rec, size_t n, lk_crypt_fn crypt, void *cctx, size_t *len) {
    if (n > 0xFFFFu) return NULL;
    size_t cap = 12;
    for (size_t i = 0; i < n; i++) cap += 16 + lk_lzo1x_store_cap(rec[i].size);
    uint8_t *b = malloc(cap + 16);
    if (!b) return NULL;
    memcpy(b, hdr, 12);
    b[6] = (uint8_t)n; b[7] = (uint8_t)(n >> 8);
    size_t p = 12, off = 0, lastp = 12;
    for (size_t i = 0; i < n; i++) {
        size_t cs;
        lastp = p;
        if (hdr[4] == 1) cs = lk_lzo1x_store(rec[i].data, rec[i].size, b + p + 16);
        else { memcpy(b + p + 16, rec[i].data, rec[i].size); cs = rec[i].size; }
        wr32(b + p, rec[i].hash); wr32(b + p + 4, (uint32_t)cs); wr32(b + p + 8, (uint32_t)off); wr32(b + p + 12, 0);
        p += 16 + cs; off += cs;
    }
    if (hdr[5] == 1 && n && (p - 12) % 16) {   /* the game's own files end on a whole cipher block */
        size_t pad = 16 - (p - 12) % 16;
        memset(b + p, 0, pad);
        if (hdr[4] == 1) wr32(b + lastp + 4, rd32(b + lastp + 4) + (uint32_t)pad);   /* LZO ignores bytes after its end marker */
        p += pad;
    }
    wr32(b + 8, (uint32_t)(p - 12));
    if (hdr[5] == 1) crypt(cctx, b + 12, (p - 12) / 16, 0);   /* whole blocks only; a short tail stays in the clear */
    *len = p;
    return b;
}

size_t lk_text_insert_after(const uint8_t *in, size_t n, const char *after, const char *add, uint8_t *out, int *count) {
    size_t la = strlen(after), ld = strlen(add), o = 0, p = 0;
    *count = 0;
    while (p < n) {
        const uint8_t *e = memchr(in + p, '\n', n - p);
        size_t len = e ? (size_t)(e - (in + p)) : n - p;   /* the line without its "\n" */
        int cr = len && in[p + len - 1] == '\r';
        size_t body = len - cr, full = len + (e != NULL);
        memcpy(out + o, in + p, full); o += full;
        if (body == la && !memcmp(in + p, after, la)) {
            if (!e) { out[o++] = '\r'; out[o++] = '\n'; }   /* the last line had no end: the new one follows, with none */
            memcpy(out + o, add, ld); o += ld;
            if (e) { if (cr) out[o++] = '\r'; out[o++] = '\n'; }
            (*count)++;
        }
        p += full;
    }
    return o;
}

size_t lk_text_drop_line(const uint8_t *in, size_t n, const char *drop, uint8_t *out, int *count) {
    size_t ld = strlen(drop), o = 0, p = 0;
    *count = 0;
    while (p < n) {
        const uint8_t *e = memchr(in + p, '\n', n - p);
        size_t len = e ? (size_t)(e - (in + p)) : n - p, body = len - (len && in[p + len - 1] == '\r'), full = len + (e != NULL);
        if (body == ld && !memcmp(in + p, drop, ld)) (*count)++;
        else { memcpy(out + o, in + p, full); o += full; }
        p += full;
    }
    return o;
}
