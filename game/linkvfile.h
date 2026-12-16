/* Helpers shared by the overlays that serve a changed copy of a game file (linkcharts.c, sosfull.c): whole-file reads, 32-bit little endian
 * fields, and a virtual file made of memory pieces and pieces of one real file (psp_io_vfile). Pure code; no game data. */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#endif

/* ---- file helpers --------------------------------------------------------------------------------------------------- */
static inline int seek64(FILE *f, uint64_t off) {
#ifdef _WIN32
    return _fseeki64(f, (long long)off, SEEK_SET);
#else
    return fseeko(f, (off_t)off, SEEK_SET);
#endif
}
static inline int read_at(FILE *f, uint64_t off, void *dst, size_t n) { return seek64(f, off) == 0 && fread(dst, 1, n, f) == n; }
static inline uint64_t file_size(FILE *f) {
#ifdef _WIN32
    _fseeki64(f, 0, SEEK_END); return (uint64_t)_ftelli64(f);
#else
    fseeko(f, 0, SEEK_END); return (uint64_t)ftello(f);
#endif
}
static inline uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint64_t sz = file_size(f);
    uint8_t *b = malloc(sz ? sz : 1);
    if (!b || !read_at(f, 0, b, sz)) { free(b); fclose(f); return NULL; }
    fclose(f); *n = sz;
    return b;
}
static inline uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* ---- a virtual file made of memory pieces, pieces of one real file and lazy payloads --------------------------- */
typedef int (*vfile_lazy_fn)(void *ctx, const uint8_t **data, size_t *len);   /* data valid until release or next load */
typedef struct { uint64_t voff, len, foff; const uint8_t *mem; void *lazy; } seg;   /* mem NULL: base file; lazy: callback */
typedef struct { seg *s; size_t n, cap; FILE *f; uint64_t size; vfile_lazy_fn load; void (*release)(void *ctx); } vfile;

static inline int seg_add(vfile *v, seg x) {
    if (v->n && !x.mem && !x.lazy && !v->s[v->n - 1].mem && !v->s[v->n - 1].lazy && v->s[v->n - 1].foff + v->s[v->n - 1].len == x.foff) {   /* contiguous file bytes */
        v->s[v->n - 1].len += x.len; v->size += x.len; return 0;
    }
    if (v->n == v->cap) {
        size_t c = v->cap ? v->cap * 2 : 1024;
        seg *p = realloc(v->s, c * sizeof *p);
        if (!p) return -1;
        v->s = p; v->cap = c;
    }
    x.voff = v->size; v->s[v->n++] = x; v->size += x.len;
    return 0;
}
static inline int add_file(vfile *v, uint64_t foff, uint64_t len) { return len ? seg_add(v, (seg){ 0, len, foff, NULL, NULL }) : 0; }
static inline int add_mem(vfile *v, const uint8_t *m, uint64_t len) { return len ? seg_add(v, (seg){ 0, len, 0, m, NULL }) : 0; }
static inline int add_lazy(vfile *v, void *lazy, uint64_t len) { return len ? seg_add(v, (seg){ 0, len, 0, NULL, lazy }) : 0; }

static inline int64_t vread(void *ctx, uint64_t off, void *dst, size_t n) {
    vfile *v = ctx;
    uint8_t *d = dst;
    size_t got = 0;
    size_t lo = 0, hi = v->n;
    while (hi - lo > 1) { size_t m = (lo + hi) / 2; if (v->s[m].voff <= off) lo = m; else hi = m; }
    for (size_t i = lo; i < v->n && got < n; i++) {
        const seg *s = &v->s[i];
        if (off + got >= s->voff + s->len) continue;
        uint64_t in = off + got - s->voff;
        size_t take = (size_t)(s->len - in < n - got ? s->len - in : n - got);
        if (s->lazy) {
            const uint8_t *p = NULL; size_t l = 0;
            if (!v->load || v->load(s->lazy, &p, &l) || l < in + take) return got ? (int64_t)got : -1;
            memcpy(d + got, p + in, take);
            if (v->release && in + take == s->len) v->release(s->lazy);
        } else if (s->mem) memcpy(d + got, s->mem + in, take);
        else if (!read_at(v->f, s->foff + in, d + got, take)) return got ? (int64_t)got : -1;
        got += take;
    }
    return (int64_t)got;
}
