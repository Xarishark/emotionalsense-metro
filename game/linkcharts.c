#include "edition.h"
#include "linkcharts.h"

#ifndef METRO_LINK_KEY_ADDR

void metro_link_charts_init(const char *data) { (void)data; }   /* this edition has no Link Charts */
#else

#include "linktpk.h"
#include "psprecomp/hle.h"
#include "psprecomp/log.h"
#include "psprecomp/mem.h"

#include <libavutil/aes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LIST_HASH_CSV "no,name,"
#define DISC_TPA  "disc0:/PSP_GAME/USRDIR/data.tpa"
#define DISC_CSV  "disc0:/PSP_GAME/USRDIR/common_script.tpk"
#define MS_TPA    "ms0:psp/savedata/ulks46190dat/data.tpa"

/* ---- AES-128-ECB with the key the player's EBOOT carries ------------------------------------------------------------ */
typedef struct { struct AVAES *enc, *dec; } crypt_ctx;
static crypt_ctx g_cx;

static void aes_crypt(void *ctx, uint8_t *buf, size_t blocks, int decrypt) {
    crypt_ctx *c = ctx;
    if (blocks) av_aes_crypt(decrypt ? c->dec : c->enc, buf, buf, (int)blocks, NULL, decrypt);
}

/* ---- file helpers --------------------------------------------------------------------------------------------------- */
static int seek64(FILE *f, uint64_t off) {
#ifdef _WIN32
    return _fseeki64(f, (long long)off, SEEK_SET);
#else
    return fseeko(f, (off_t)off, SEEK_SET);
#endif
}
static int read_at(FILE *f, uint64_t off, void *dst, size_t n) { return seek64(f, off) == 0 && fread(dst, 1, n, f) == n; }
static uint64_t file_size(FILE *f) {
#ifdef _WIN32
    _fseeki64(f, 0, SEEK_END); return (uint64_t)_ftelli64(f);
#else
    fseeko(f, 0, SEEK_END); return (uint64_t)ftello(f);
#endif
}
static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint64_t sz = file_size(f);
    uint8_t *b = malloc(sz ? sz : 1);
    if (!b || !read_at(f, 0, b, sz)) { free(b); fclose(f); return NULL; }
    fclose(f); *n = sz;
    return b;
}
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* ---- a virtual file made of memory pieces and pieces of one real file ------------------------------------------------ */
typedef struct { uint64_t voff, len, foff; const uint8_t *mem; } seg;   /* mem NULL: bytes of the base file */
typedef struct { seg *s; size_t n, cap; FILE *f; uint64_t size; } vfile;

static int seg_add(vfile *v, seg x) {
    if (v->n && !x.mem && !v->s[v->n - 1].mem && v->s[v->n - 1].foff + v->s[v->n - 1].len == x.foff) {   /* contiguous file bytes */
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
static int add_file(vfile *v, uint64_t foff, uint64_t len) { return len ? seg_add(v, (seg){ 0, len, foff, NULL }) : 0; }
static int add_mem(vfile *v, const uint8_t *m, uint64_t len) { return len ? seg_add(v, (seg){ 0, len, 0, m }) : 0; }

static int64_t vread(void *ctx, uint64_t off, void *dst, size_t n) {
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
        if (s->mem) memcpy(d + got, s->mem + in, take);
        else if (!read_at(v->f, s->foff + in, d + got, take)) return got ? (int64_t)got : -1;
        got += take;
    }
    return (int64_t)got;
}

/* ---- the Link Disc's charts ------------------------------------------------------------------------------------------ */
static lk_rec *g_link; static size_t g_nlink;   /* PTFF records of linkdata09..56, sorted by hash */

static int cmp_rec(const void *a, const void *b) {
    uint32_t x = ((const lk_rec *)a)->hash, y = ((const lk_rec *)b)->hash;
    return x < y ? -1 : x > y;
}
static const lk_rec *link_find(uint32_t h) {
    lk_rec k = { h, 0, NULL };
    return bsearch(&k, g_link, g_nlink, sizeof k, cmp_rec);
}

static int load_link_charts(const char *dir) {
    size_t cap = 0;
    for (int i = 9; i <= 61; i++) {
        if (i > 56 && i != 61) continue;   /* 09..56: one CE song each; 61: the disc art of every song and difficulty */
        char p[1400]; size_t n;
        snprintf(p, sizeof p, "%s/linkdata%02d.tpk", dir, i);
        uint8_t *b = slurp(p, &n);
        if (!b) continue;
        lk_tpk t;
        if (lk_tpk_parse(b, n, aes_crypt, &g_cx, &t) == 0) {
            for (size_t k = 0; k < t.n; k++) {
                if (t.rec[k].size < 4 || (memcmp(t.rec[k].data, "PTFF", 4) && memcmp(t.rec[k].data, "MIG.", 4))) continue;   /* charts and gim pictures */
                if (g_nlink == cap) {
                    cap = cap ? cap * 2 : 512;
                    g_link = realloc(g_link, cap * sizeof *g_link);
                    if (!g_link) { free(b); return -1; }
                }
                g_link[g_nlink++] = t.rec[k];
                t.rec[k].data = NULL;   /* ownership moved */
            }
            lk_tpk_free(&t);
        }
        free(b);
    }
    qsort(g_link, g_nlink, sizeof *g_link, cmp_rec);
    return g_nlink ? 0 : -1;
}

/* ---- the music list: the CE's rows with the Link Disc's columns (the 6kfx ones stay: the CE has no 6B FX) ------------- */
#define MAXF 64
static int split(char *line, char **f) {
    int n = 0;
    f[n++] = line;
    for (char *p = line; *p && n < MAXF; p++) if (*p == ',') { *p = '\0'; f[n++] = p + 1; }
    return n;
}

#define ROWMAX 4096
/* Output goes through put() so the row text (Korean bytes included) is copied verbatim. */
static uint8_t *merge_list(const uint8_t *ce, size_t cl, const uint8_t *lk, size_t ll, size_t *outl, int *rows) {
    char *b = malloc(ll + 1);
    uint8_t *out = malloc(cl + ll + 64);
    char (*lrow)[ROWMAX] = calloc(256, ROWMAX);
    if (!b || !out || !lrow) { free(b); free(out); free(lrow); return NULL; }
    memcpy(b, lk, ll); b[ll] = 0;
    char *lf[256][MAXF]; int lnf[256], nl = 0;
    for (char *p = strtok(b, "\n"); p && nl < 256; p = strtok(NULL, "\n")) {
        size_t k = strlen(p);
        if (k && p[k - 1] == '\r') k--;
        if (k >= ROWMAX) continue;
        memcpy(lrow[nl], p, k); lrow[nl][k] = 0;
        lnf[nl] = split(lrow[nl], lf[nl]); nl++;
    }
    char hrow[ROWMAX], *hf[MAXF]; int nh = 0;
    size_t o = 0, p = 0; *rows = 0;
    for (int line = 0; p < cl; line++) {
        const uint8_t *e = memchr(ce + p, '\n', cl - p);
        size_t len = e ? (size_t)(e - (ce + p)) : cl - p;
        size_t rl = len && ce[p + len - 1] == '\r' ? len - 1 : len;
        if (rl < ROWMAX) {
            char row[ROWMAX]; memcpy(row, ce + p, rl); row[rl] = 0;
            char *f[MAXF]; int nf = split(row, f);
            if (line == 0) { memcpy(hrow, ce + p, rl); hrow[rl] = 0; nh = split(hrow, hf); memcpy(out + o, ce + p, rl); o += rl; }
            else {
                int m = -1;
                for (int j = 0; j < nl && nf == nh && nf > 1; j++) if (lnf[j] == nh && !strcmp(lf[j][1], f[1])) { m = j; break; }
                if (m < 0) { memcpy(out + o, ce + p, rl); o += rl; }
                else {
                    int changed = 0;
                    for (int i = 0; i < nf; i++) {
                        const char *v = f[i];
                        char lv[16];
                        if (i > 1 && strncmp(hf[i], "6kfx_", 5)) {
                            v = lf[m][i];
                            /* The Link Disc writes a chart it added or corrected as 100 + level (flea's corrected NM is 104 where the CE has 4). The CE
                             * would draw the low bits of 109 as 13; the level itself is the part under 100. */
                            size_t hl = strlen(hf[i]);
                            int is_lv = (hl > 3 && (!strcmp(hf[i] + hl - 3, "_nm") || !strcmp(hf[i] + hl - 3, "_hd") || !strcmp(hf[i] + hl - 3, "_mx"))) || !strcmp(hf[i], "dplevel");
                            if (is_lv && atoi(v) >= 100) { snprintf(lv, sizeof lv, "%d", atoi(v) - 100); v = lv; }
                            changed |= strcmp(f[i], v) != 0;
                        }
                        size_t k = strlen(v);
                        if (i) out[o++] = ',';
                        memcpy(out + o, v, k); o += k;
                    }
                    *rows += changed;
                }
            }
        } else { memcpy(out + o, ce + p, rl); o += rl; }
        memcpy(out + o, ce + p + rl, len - rl); o += len - rl;   /* the '\r', if any */
        if (!e) break;
        out[o++] = '\n'; p += len + 1;
    }
    free(b); free(lrow);
    *outl = o;
    return out;
}

/* ---- data.tpa: song packages with the Link Disc's charts -------------------------------------------------------------- */
typedef struct { uint32_t hash, cs, off, w3; uint64_t foff; } prec;   /* one record of a song package: header words + file position of its data */
typedef struct { prec *r; size_t n; uint8_t hdr[12]; uint64_t at; uint32_t size; } pkg;

static int pkg_walk(FILE *f, uint64_t at, uint32_t size, pkg *p) {
    memset(p, 0, sizeof *p);
    if (size < 12 || !read_at(f, at, p->hdr, 12) || p->hdr[4] || p->hdr[5]) return -1;   /* plain packages only */
    size_t cnt = p->hdr[6] | (p->hdr[7] << 8), pos = 12;
    p->r = calloc(cnt ? cnt : 1, sizeof *p->r); p->at = at; p->size = size;
    if (!p->r) return -1;
    for (; p->n < cnt; p->n++) {
        uint8_t h[16];
        if (pos + 16 > size || !read_at(f, at + pos, h, 16)) goto bad;
        prec *r = &p->r[p->n];
        *r = (prec){ rd32(h), rd32(h + 4), rd32(h + 8), rd32(h + 12), at + pos + 16 };
        if (r->cs > size - pos - 16) goto bad;
        pos += 16 + r->cs;
    }
    return 0;
bad:
    free(p->r); memset(p, 0, sizeof *p);
    return -1;
}
static int pkg_find(const pkg *p, uint32_t h) {
    for (size_t i = 0; i < p->n; i++) if (p->r[i].hash == h) return (int)i;
    return -1;
}
static uint8_t *pkg_data(FILE *f, const pkg *p, int i) {
    uint8_t *b = malloc(p->r[i].cs ? p->r[i].cs : 1);
    if (b && !read_at(f, p->r[i].foff, b, p->r[i].cs)) { free(b); b = NULL; }
    return b;
}

static const char *const k_modes[] = { "3k", "4k", "5k", "6k", "4kfx" };   /* no 6kfx: the CE has no 6B FX */
static const char *const k_difs[] = { "nm", "hd", "mx", "dp" };
static const char *const k_pdifs[] = { "nm", "hd", "mx", "rd", "dp" };   /* names of the difficulties in picture files */

typedef struct { int added, replaced, restored, songs, s2_songs, art; } stats;

/* Is `cur` (a chart in the NM slot) the Link Disc's HD/MX/DP chart of the same song and mode? */
static int displaced(const char *song, const char *mode, int e, const uint8_t *cur, uint32_t len) {
    for (size_t d = 1; d < sizeof k_difs / sizeof *k_difs; d++) {
        char path[300];
        snprintf(path, sizeof path, "song/%s/%s_%s_%s%s.pt", song, song, mode, k_difs[d], e ? "_e" : "");
        const lk_rec *l = link_find(lk_djb2(path));
        if (l && l->size == len && !memcmp(l->data, cur, len)) return 1;
    }
    return 0;
}

typedef struct { const uint8_t *data; uint32_t len; int idx; uint32_t hash; } want;   /* idx: record replaced, -1 appended */

typedef struct {
    vfile *v; FILE *fb, *fd;            /* base file, disc file (the same FILE without Season 2) */
    uint8_t *tab, *tabd; uint16_t count, countd;   /* decrypted tables */
    uint64_t cursor; stats st;
} bctx;

static int find_entry(const uint8_t *tab, uint16_t count, uint32_t h) {
    for (int i = 0; i < count; i++) if (rd32(tab + 16 * i) == h) return i;
    return -1;
}

static void build_song(bctx *c, const char *song) {
    char path[300];
    snprintf(path, sizeof path, "song/%s/%s.tpk", song, song);
    uint32_t ph = lk_djb2(path);
    int ei = find_entry(c->tab, c->count, ph);
    pkg pb, pd;
    memset(&pd, 0, sizeof pd);
    if (ei < 0 || pkg_walk(c->fb, rd32(c->tab + 16 * ei + 8), rd32(c->tab + 16 * ei + 4), &pb) != 0) return;
    if (c->tabd) {
        int di = find_entry(c->tabd, c->countd, ph);
        if (di >= 0) pkg_walk(c->fd, rd32(c->tabd + 16 * di + 8), rd32(c->tabd + 16 * di + 4), &pd);
    }
    want w[64]; int nw = 0, restored = 0;
    for (size_t m = 0; m < sizeof k_modes / sizeof *k_modes; m++)
        for (size_t d = 0; d < sizeof k_difs / sizeof *k_difs; d++)
            for (int e = 0; e < 2; e++) {
                snprintf(path, sizeof path, "song/%s/%s_%s_%s%s.pt", song, song, k_modes[m], k_difs[d], e ? "_e" : "");
                uint32_t h = lk_djb2(path);
                const lk_rec *lk = link_find(h);
                int bi = pkg_find(&pb, h);
                uint8_t *cur = NULL; uint32_t curlen = 0;
                if (bi >= 0) { cur = pkg_data(c->fb, &pb, bi); curlen = pb.r[bi].cs; }
                if (lk) {
                    if (bi < 0) { w[nw++] = (want){ lk->data, lk->size, -1, h }; c->st.added++; }
                    else if (!cur || curlen != lk->size || memcmp(cur, lk->data, curlen)) { w[nw++] = (want){ lk->data, lk->size, bi, h }; c->st.replaced++; }
                } else if (d == 0 && bi >= 0 && pd.n && cur && displaced(song, k_modes[m], e, cur, curlen)) {
                    /* Season 2 put this mode's HD/MX chart in the NM slot (the Link Disc gives it its own slot): the disc's NM goes back */
                    int di = pkg_find(&pd, h);
                    uint8_t *orig = di >= 0 ? pkg_data(c->fd, &pd, di) : NULL;
                    if (orig) {
                        w[nw++] = (want){ orig, pd.r[di].cs, bi, h }; orig = NULL; restored++;
                    }
                    free(orig);
                }
                free(cur);
            }
    /* the song's jackets for the difficulties the CE has none of (song/<m>/<m>_<dif>_<1|2>.gim): added, never replaced */
    for (size_t d = 0; d < sizeof k_pdifs / sizeof *k_pdifs; d++)
        for (int n = 1; n <= 2; n++) {
            snprintf(path, sizeof path, "song/%s/%s_%s_%d.gim", song, song, k_pdifs[d], n);
            uint32_t h = lk_djb2(path);
            const lk_rec *lk = link_find(h);
            if (lk && pkg_find(&pb, h) < 0 && nw < 64) { w[nw++] = (want){ lk->data, lk->size, -1, h }; c->st.art++; }
        }
    if (!nw) { free(pb.r); free(pd.r); return; }
    c->st.restored += restored; c->st.songs++; c->st.s2_songs += restored > 0;
    uint64_t total = 0;
    for (size_t i = 0; i < pb.n; i++) {
        int k = -1; for (int j = 0; j < nw; j++) if (w[j].idx == (int)i) k = j;
        total += 16 + (k >= 0 ? w[k].len : pb.r[i].cs);
    }
    size_t nnew = 0;
    for (int j = 0; j < nw; j++) if (w[j].idx < 0) { total += 16 + w[j].len; nnew++; }
    uint8_t *hd = malloc(12 + 16 * (pb.n + nnew));   /* the package header and every rewritten record header; kept for the run */
    if (!hd) { free(pb.r); free(pd.r); return; }
    memcpy(hd, pb.hdr, 12);
    hd[6] = (uint8_t)(pb.n + nnew); hd[7] = (uint8_t)((pb.n + nnew) >> 8);
    wr32(hd + 8, (uint32_t)total);
    uint64_t start = c->v->size, hp = 12, off = 0;
    add_mem(c->v, hd, 12);
    for (size_t i = 0; i < pb.n; i++) {
        int k = -1; for (int j = 0; j < nw; j++) if (w[j].idx == (int)i) k = j;
        uint32_t len = k >= 0 ? w[k].len : pb.r[i].cs;
        if (k < 0 && off == pb.r[i].off) add_file(c->v, pb.r[i].foff - 16, 16 + (uint64_t)len);
        else {
            uint8_t *h = hd + hp; hp += 16;
            wr32(h, pb.r[i].hash); wr32(h + 4, len); wr32(h + 8, (uint32_t)off); wr32(h + 12, pb.r[i].w3);
            add_mem(c->v, h, 16);
            if (k >= 0) add_mem(c->v, w[k].data, len); else add_file(c->v, pb.r[i].foff, len);
        }
        off += len;
    }
    for (int j = 0; j < nw; j++) if (w[j].idx < 0) {
        uint8_t *h = hd + hp; hp += 16;
        wr32(h, w[j].hash); wr32(h + 4, w[j].len); wr32(h + 8, (uint32_t)off); wr32(h + 12, 0);
        add_mem(c->v, h, 16); add_mem(c->v, w[j].data, w[j].len); off += w[j].len;
    }
    wr32(c->tab + 16 * ei + 4, (uint32_t)(12 + total));
    wr32(c->tab + 16 * ei + 8, (uint32_t)start);
    c->cursor = start + 12 + total;
    free(pb.r); free(pd.r);
}

/* ---- startup -------------------------------------------------------------------------------------------------------- */
static vfile g_vtpa, g_vtpa2, g_vcsv;

static int song_names(const uint8_t *csv, size_t n, char names[][64], int cap) {
    int k = 0, line = 0;
    for (size_t p = 0; p < n && k < cap; line++) {
        const uint8_t *e = memchr(csv + p, '\n', n - p);
        size_t len = e ? (size_t)(e - (csv + p)) : n - p;
        if (line) {
            const uint8_t *a = memchr(csv + p, ',', len);
            if (a) {
                const uint8_t *b = memchr(a + 1, ',', len - (size_t)(a + 1 - (csv + p)));
                if (b && b - a - 1 < 64 && b > a + 1) { memcpy(names[k], a + 1, (size_t)(b - a - 1)); names[k][b - a - 1] = 0; k++; }
            }
        }
        if (!e) break;
        p += len + 1;
    }
    return k;
}

static int find_list(const lk_tpk *t) {
    for (size_t i = 0; i < t->n; i++) if (t->rec[i].size > 8 && !memcmp(t->rec[i].data, LIST_HASH_CSV, 8)) return (int)i;
    return -1;
}

static int key_ok(const uint8_t *tab, uint16_t count, uint64_t fsize) {
    for (int i = 0; i < count; i++) if ((uint64_t)rd32(tab + 16 * i + 8) + rd32(tab + 16 * i + 4) > fsize) return 0;
    return 1;
}

/* system/disc.tpk holds the disc picture of every song and difficulty (system/disc/<song>_<dif>.gim); the CE has NM and HD only and falls back to the
 * "random" picture for the rest. The ones the Link Disc carries are added. */
static void add_disc_art(bctx *c, char names[][64], int nsong) {
    uint32_t ph = lk_djb2("system/disc.tpk");
    int ei = find_entry(c->tab, c->count, ph);
    if (ei < 0) return;
    uint32_t size = rd32(c->tab + 16 * ei + 4);
    uint8_t *buf = malloc(size ? size : 1);
    lk_tpk t;
    lk_rec *all = NULL;
    if (!buf || !read_at(c->fb, rd32(c->tab + 16 * ei + 8), buf, size) || lk_tpk_parse(buf, size, aes_crypt, &g_cx, &t)) { free(buf); return; }
    all = malloc((t.n + (size_t)nsong * 4 + 1) * sizeof *all);
    size_t n = t.n;
    if (all) {
        memcpy(all, t.rec, t.n * sizeof *all);
        for (int i = 0; i < nsong; i++)
            for (size_t d = 0; d < 4; d++) {
                char path[300];
                snprintf(path, sizeof path, "system/disc/%s_%s.gim", names[i], k_pdifs[d]);
                uint32_t h = lk_djb2(path);
                const lk_rec *lk = link_find(h);
                int have = 0;
                for (size_t k = 0; k < t.n; k++) if (t.rec[k].hash == h) have = 1;
                if (lk && !have) all[n++] = *lk;
            }
    }
    if (all && n > t.n) {
        size_t nl;
        uint8_t *img = lk_tpk_build(t.hdr, all, n, aes_crypt, &g_cx, &nl);
        if (img) {
            uint64_t start = c->v->size;
            add_mem(c->v, img, nl);
            wr32(c->tab + 16 * ei + 4, (uint32_t)nl);
            wr32(c->tab + 16 * ei + 8, (uint32_t)start);
            c->cursor = c->v->size;
            c->st.art += (int)(n - t.n);
        }
    }
    free(all); lk_tpk_free(&t); free(buf);
}

/* One virtual data.tpa over `base` (the disc's file, or Season 2's with `disc` the disc's); 0 on success. */
static int make_tpa(vfile *v, const char *base, const char *disc, char names[][64], int nsong, stats *st, const char **why) {
    FILE *fb = fopen(base, "rb"), *fd = strcmp(base, disc) ? fopen(disc, "rb") : fb;
    uint8_t *tabb = NULL, *tabdb = NULL, *tabd = NULL;
    uint16_t cnt, cntd;
    uint64_t bsize;
    uint8_t h12[12];
    if (!fb || !fd) { *why = "open"; goto fail; }
    bsize = file_size(fb);
    if (!read_at(fb, 0, h12, 12)) { *why = "read"; goto fail; }
    cnt = h12[6] | (h12[7] << 8); cntd = cnt;
    tabb = malloc(12 + 16 * (size_t)cnt);
    if (!tabb || !read_at(fb, 12, tabb + 12, 16 * (size_t)cnt)) { *why = "read"; goto fail; }
    memcpy(tabb, h12, 12);
    if (h12[5] == 1) aes_crypt(&g_cx, tabb + 12, cnt, 1);
    if (!key_ok(tabb + 12, cnt, bsize)) { *why = "tpa table (wrong key?)"; goto fail; }
    if (fd != fb) {
        uint8_t d12[12];
        if (!read_at(fd, 0, d12, 12)) { *why = "read"; goto fail; }
        cntd = d12[6] | (d12[7] << 8);
        tabdb = malloc(16 * (size_t)cntd + 1);
        if (!tabdb || !read_at(fd, 12, tabdb, 16 * (size_t)cntd)) { *why = "read"; goto fail; }
        if (d12[5] == 1) aes_crypt(&g_cx, tabdb, cntd, 1);
        tabd = tabdb;
    }
    v->f = fb;
    add_mem(v, tabb, 12 + 16 * (uint64_t)cnt);       /* patched below, same buffer */
    add_file(v, 12 + 16 * (uint64_t)cnt, bsize - 12 - 16 * (uint64_t)cnt);
    {
        bctx c = { v, fb, fd, tabb + 12, tabd, cnt, cntd, bsize, { 0 } };
        for (int i = 0; i < nsong; i++) build_song(&c, names[i]);
        add_disc_art(&c, names, nsong);
        wr32(tabb + 8, (uint32_t)(c.cursor - 12));
        *st = c.st;
    }
    if (h12[5] == 1) aes_crypt(&g_cx, tabb + 12, cnt, 0);
    free(tabdb);
    return 0;
fail:
    free(tabb); free(tabdb);
    if (fd && fd != fb) fclose(fd);
    if (fb) fclose(fb);
    return -1;
}


void metro_link_charts_init(const char *data) {
    const char *env = getenv("EMOTIONALSENSE_METRO_LINK_CHARTS");
    if (env && !strcmp(env, "0")) { psp_log("link charts: off (EMOTIONALSENSE_METRO_LINK_CHARTS=0)\n"); return; }
    char dir[1400], p[1500], disc_tpa[1100], disc_csv[1100], ms_tpa[1100];
    snprintf(dir, sizeof dir, "%s/editions/bs_kr/disc/PSP_GAME/USRDIR/linkdata", data);
    snprintf(p, sizeof p, "%s/linkdata06.tpk", dir);
    size_t ln;
    uint8_t *lkb = slurp(p, &ln);
    if (!lkb) return;   /* Black Square not prepared: the CE reads its own files, untouched */
    clock_t t0 = clock();
    const char *why = "";
    uint8_t *csvb = NULL, *merged = NULL, *newcsv = NULL;
    lk_tpk lt = { 0 }, ct = { 0 };
    const uint8_t *key = psp_mem_ptr(METRO_LINK_KEY_ADDR, 16);
    if (!key) { why = "key"; goto fail; }
    g_cx.enc = av_aes_alloc(); g_cx.dec = av_aes_alloc();
    if (!g_cx.enc || !g_cx.dec || av_aes_init(g_cx.enc, key, 128, 0) || av_aes_init(g_cx.dec, key, 128, 1)) { why = "aes"; goto fail; }
    if (!psp_io_host_path(DISC_TPA, disc_tpa, sizeof disc_tpa) || !psp_io_host_path(DISC_CSV, disc_csv, sizeof disc_csv)) { why = "disc files"; goto fail; }
    int season2 = psp_io_host_path(MS_TPA, ms_tpa, sizeof ms_tpa);

    /* music list */
    size_t cn;
    csvb = slurp(disc_csv, &cn);
    if (!csvb || lk_tpk_parse(csvb, cn, aes_crypt, &g_cx, &ct) || lk_tpk_parse(lkb, ln, aes_crypt, &g_cx, &lt)) { why = "containers (wrong key?)"; goto fail; }
    int ci = find_list(&ct), li = find_list(&lt);
    if (ci < 0 || li < 0) { why = "music list"; goto fail; }
    static char names[128][64];
    int nsong = song_names(ct.rec[ci].data, ct.rec[ci].size, names, 128);
    int rows = 0;
    size_t ml;
    merged = merge_list(ct.rec[ci].data, ct.rec[ci].size, lt.rec[li].data, lt.rec[li].size, &ml, &rows);
    if (!merged) { why = "memory"; goto fail; }
    free(ct.rec[ci].data); ct.rec[ci].data = merged; ct.rec[ci].size = (uint32_t)ml; merged = NULL;
    size_t nl;
    newcsv = lk_tpk_build(ct.hdr, ct.rec, ct.n, aes_crypt, &g_cx, &nl);
    if (!newcsv) { why = "memory"; goto fail; }

    /* data.tpa: the disc's, and Season 2's when the game would use that one instead */
    if (load_link_charts(dir)) { why = "no charts in linkdata"; goto fail; }
    stats st = { 0 }, st2 = { 0 };
    static psp_io_vfile vf_tpa, vf_tpa2, vf_csv;
    if (make_tpa(&g_vtpa, disc_tpa, disc_tpa, names, nsong, &st, &why)) goto fail;
    vf_tpa = (psp_io_vfile){ g_vtpa.size, vread, &g_vtpa };
    psp_io_add_virtual(DISC_TPA, &vf_tpa);
    if (season2) {
        if (make_tpa(&g_vtpa2, ms_tpa, disc_tpa, names, nsong, &st2, &why)) goto fail;
        vf_tpa2 = (psp_io_vfile){ g_vtpa2.size, vread, &g_vtpa2 };
        psp_io_add_virtual(MS_TPA, &vf_tpa2);
    }
    add_mem(&g_vcsv, newcsv, nl);
    vf_csv = (psp_io_vfile){ g_vcsv.size, vread, &g_vcsv };
    psp_io_add_virtual(DISC_CSV, &vf_csv);
    psp_log("link charts: %d songs, +%d charts, %d replaced, +%d pictures, %d list rows updated; season 2: %s (%d songs, +%d, %d replaced, %d NM restored in %d songs), %.0f ms\n",
            st.songs, st.added, st.replaced, st.art, rows, season2 ? "yes" : "no", st2.songs, st2.added, st2.replaced, st2.restored, st2.s2_songs,
            (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC);
    free(lkb); free(csvb); lk_tpk_free(&lt); lk_tpk_free(&ct);
    return;
fail:
    psp_log("link charts: off (%s)\n", why);
    free(lkb); free(csvb); free(merged); free(newcsv);
    lk_tpk_free(&lt); lk_tpk_free(&ct);
}
#endif
