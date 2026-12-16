#include "edition.h"
#include "linkcharts.h"

#ifndef METRO_LINK_KEY_ADDR

void metro_link_charts_init(const char *data) { (void)data; }   /* this edition has no Link Charts */
void metro_link_charts_shutdown(void) {}
#else

#include "linktpk.h"
#include "psprecomp/hle.h"
#include "psprecomp/log.h"
#include "psprecomp/mem.h"

#include <libavutil/aes.h>
#include <libavutil/mem.h>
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

#include "linkvfile.h"

/* ---- the Link Disc's charts: metadata now, payload decoded on first read ---------------------------------------------- */
typedef struct { uint32_t hash, csize, size; uint64_t foff; uint8_t file, lzo, *dec; } lmeta;   /* one decoded-capable record */
static lmeta *g_link; static size_t g_nlink;   /* linkdata09..56 + 61 records, sorted by hash */
static char g_link_dir[1400];
static uint8_t g_faes[62], g_flzo[62];         /* per linkdata file: body AES, records LZO */
static struct { uint8_t *buf; size_t len; } g_fc[62];   /* decrypted compressed linkdata file, loaded only when a record is read */
static void *g_own[4096]; static size_t g_nown;   /* heap blocks retained by the virtual files */
static void own_add(void *p) { if (p && g_nown < sizeof g_own / sizeof g_own[0]) g_own[g_nown++] = p; }

static int cmp_rec(const void *a, const void *b) {
    uint32_t x = ((const lmeta *)a)->hash, y = ((const lmeta *)b)->hash;
    return x < y ? -1 : x > y;
}
static const lmeta *link_find(uint32_t h) {
    lmeta k = { h, 0, 0, 0, 0, 0, NULL };
    return bsearch(&k, g_link, g_nlink, sizeof k, cmp_rec);
}

static uint8_t *lzo_decode(const uint8_t *src, uint32_t cs, uint32_t *outlen) {
    size_t cap = (size_t)cs * 8 + 4096;
    for (;;) {
        uint8_t *d = malloc(cap);
        if (!d) return NULL;
        int64_t r = lk_lzo1x_decompress(src, cs, d, cap);
        if (r >= 0) { *outlen = (uint32_t)r; return d; }
        free(d);
        if (cap >= ((size_t)1 << 28)) return NULL;
        cap *= 4;
    }
}

/* Parse one .tpk buffer into metadata, decoding each record only to learn its real size and kind; payloads are freed. */
static int meta_parse_buf(uint8_t *b, size_t n, uint64_t base, int file, int want_kind, lmeta **out, size_t *nout) {
    *out = NULL; *nout = 0;
    if (n < 12) return -1;
    size_t count = b[6] | (size_t)(b[7] << 8);
    uint8_t *body = b + 12; size_t bl = n - 12;
    if (b[5] == 1) aes_crypt(&g_cx, body, bl / 16, 1);
    lmeta *arr = NULL; size_t na = 0, cap = 0, pos = 0;
    for (size_t k = 0; k < count; k++) {
        if (pos + 16 > bl) goto bad;
        uint32_t h = rd32(body + pos), cs = rd32(body + pos + 4);
        if (cs > bl - pos - 16) goto bad;
        const uint8_t *src = body + pos + 16;
        uint8_t *tmp = NULL; uint32_t size;
        if (b[4] == 1) { tmp = lzo_decode(src, cs, &size); if (!tmp) goto bad; }
        else size = cs;
        const uint8_t *p = tmp ? tmp : src;
        int keep = !want_kind || (size >= 4 && (!memcmp(p, "PTFF", 4) || !memcmp(p, "MIG.", 4)));
        if (keep) {
            if (na == cap) {
                size_t nc = cap ? cap * 2 : 512;
                lmeta *q = realloc(arr, nc * sizeof *q);
                if (!q) { free(tmp); goto bad; }
                arr = q; cap = nc;
            }
            arr[na++] = (lmeta){ h, cs, size, base + 12 + pos + 16, (uint8_t)file, b[4], NULL };
        }
        free(tmp);
        pos += 16 + cs;
    }
    *out = arr; *nout = na;
    return 0;
bad:
    free(arr);
    return -1;
}

static int load_link_charts(const char *dir) {
    snprintf(g_link_dir, sizeof g_link_dir, "%s", dir);
    size_t cap = 0;
    for (int i = 9; i <= 61; i++) {
        if (i > 56 && i != 61) continue;   /* 09..56: one CE song each; 61: the disc art of every song and difficulty */
        char p[1500]; size_t n;
        snprintf(p, sizeof p, "%s/linkdata%02d.tpk", dir, i);
        uint8_t *b = slurp(p, &n);
        if (!b) continue;
        g_faes[i] = n > 5 ? b[5] : 0; g_flzo[i] = n > 4 ? b[4] : 0;
        lmeta *arr = NULL; size_t na = 0;
        if (meta_parse_buf(b, n, 0, i, 1, &arr, &na) == 0) {
            for (size_t k = 0; k < na; k++) {
                if (g_nlink == cap) {
                    cap = cap ? cap * 2 : 512;
                    lmeta *q = realloc(g_link, cap * sizeof *g_link);
                    if (!q) { free(arr); free(b); return -1; }
                    g_link = q;
                }
                g_link[g_nlink++] = arr[k];
            }
            free(arr);
        }
        free(b);
    }
    qsort(g_link, g_nlink, sizeof *g_link, cmp_rec);
    return g_nlink ? 0 : -1;
}

/* The linkdata file's compressed bytes, decrypted once on first use; only the files a played scene touches are kept. */
static uint8_t *fcache_get(int file, size_t *len) {
    if (file <= 0 || file >= 62) return NULL;
    if (g_fc[file].buf) { *len = g_fc[file].len; return g_fc[file].buf; }
    char p[1500]; size_t n;
    snprintf(p, sizeof p, "%s/linkdata%02d.tpk", g_link_dir, file);
    uint8_t *b = slurp(p, &n);
    if (!b) return NULL;
    if (g_faes[file] && n > 12) aes_crypt(&g_cx, b + 12, (n - 12) / 16, 1);
    g_fc[file].buf = b; g_fc[file].len = n;
    *len = n; return b;
}

/* A lazy segment carries a linkdata record: raw = its LZO bytes (for a rebuilt LZO TPK), else decoded bytes. */
static int lazy_load(void *ctx, const uint8_t **out, size_t *len) {
    uintptr_t u = (uintptr_t)ctx; const int raw = (int)(u & 1);
    lmeta *m = (lmeta *)(u & ~(uintptr_t)1);
    size_t fn;
    uint8_t *fb = fcache_get(m->file, &fn);
    if (!fb || m->foff + m->csize > fn) return -1;
    const uint8_t *src = fb + m->foff;
    if (raw) { *out = src; *len = m->csize; return 0; }
    if (m->dec) { *out = m->dec; *len = m->size; return 0; }
    if (!m->lzo) { if (m->csize != m->size) return -1; *out = src; *len = m->size; return 0; }
    uint8_t *d = malloc(m->size ? m->size : 1);
    if (!d) return -1;
    int64_t r = lk_lzo1x_decompress(src, m->csize, d, m->size);
    if (r < 0 || (uint32_t)r != m->size) { free(d); return -1; }
    m->dec = d; *out = d; *len = m->size;
    return 0;
}
static void lazy_release(void *ctx) {
    uintptr_t u = (uintptr_t)ctx;
    if (u & 1) return;   /* raw: the bytes live in the file cache */
    lmeta *m = (lmeta *)(u & ~(uintptr_t)1);
    free(m->dec); m->dec = NULL;
}

/* Init-time comparison only: decode one linkdata record into a temporary buffer (no cache kept). */
static uint8_t *link_decode_temp(const lmeta *m, uint32_t *outlen) {
    char p[1500]; size_t n;
    snprintf(p, sizeof p, "%s/linkdata%02d.tpk", g_link_dir, m->file);
    uint8_t *b = slurp(p, &n);
    if (!b) return NULL;
    if (g_faes[m->file] && n > 12) aes_crypt(&g_cx, b + 12, (n - 12) / 16, 1);
    if (m->foff + m->csize > n) { free(b); return NULL; }
    uint8_t *out;
    if (m->lzo) {
        out = malloc(m->size ? m->size : 1);
        int64_t r = out ? lk_lzo1x_decompress(b + m->foff, m->csize, out, m->size) : -1;
        if (!out || r < 0 || (uint32_t)r != m->size) { free(out); out = NULL; }
    } else if (m->csize == m->size) {
        out = malloc(m->size ? m->size : 1);
        if (out) memcpy(out, b + m->foff, m->size);
    } else out = NULL;
    free(b);
    if (out) *outlen = m->size;
    return out;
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
        const lmeta *l = link_find(lk_djb2(path));
        if (!l || l->size != len) continue;
        uint32_t ll; uint8_t *ld = link_decode_temp(l, &ll);
        if (ld && ll == len && !memcmp(ld, cur, len)) { free(ld); return 1; }
        free(ld);
    }
    return 0;
}

/* One record to add/replace in a song package: lr != NULL is a lazy linkdata payload; else `data` is an owned copy. */
typedef struct { const lmeta *lr; const uint8_t *data; uint32_t len; int idx; uint32_t hash; } want;   /* idx: record replaced, -1 appended */

static int add_want(vfile *v, const want *w) {
    if (w->lr) return add_lazy(v, (void *)((uintptr_t)w->lr), w->len);
    return add_mem(v, w->data, w->len);
}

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
                const lmeta *lk = link_find(h);
                int bi = pkg_find(&pb, h);
                uint8_t *cur = NULL; uint32_t curlen = 0;
                if (bi >= 0) { cur = pkg_data(c->fb, &pb, bi); curlen = pb.r[bi].cs; }
                if (lk) {
                    if (bi < 0) { w[nw++] = (want){ lk, NULL, lk->size, -1, h }; c->st.added++; }
                    else {
                        int diff = !cur || curlen != lk->size;
                        if (!diff) {
                            uint32_t ll; uint8_t *ld = link_decode_temp(lk, &ll);
                            if (!ld || ll != curlen || memcmp(cur, ld, curlen)) diff = 1;
                            free(ld);
                        }
                        if (diff) { w[nw++] = (want){ lk, NULL, lk->size, bi, h }; c->st.replaced++; }
                    }
                } else if (d == 0 && bi >= 0 && pd.n && cur && displaced(song, k_modes[m], e, cur, curlen)) {
                    /* Season 2 put this mode's HD/MX chart in the NM slot (the Link Disc gives it its own slot): the disc's NM goes back */
                    int di = pkg_find(&pd, h);
                    uint8_t *orig = di >= 0 ? pkg_data(c->fd, &pd, di) : NULL;
                    if (orig) {
                        w[nw++] = (want){ NULL, orig, pd.r[di].cs, bi, h }; own_add(orig); orig = NULL; restored++;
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
            const lmeta *lk = link_find(h);
            if (lk && pkg_find(&pb, h) < 0 && nw < 64) { w[nw++] = (want){ lk, NULL, lk->size, -1, h }; c->st.art++; }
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
    own_add(hd);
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
            if (k >= 0) add_want(c->v, &w[k]); else add_file(c->v, pb.r[i].foff, len);
        }
        off += len;
    }
    for (int j = 0; j < nw; j++) if (w[j].idx < 0) {
        uint8_t *h = hd + hp; hp += 16;
        wr32(h, w[j].hash); wr32(h + 4, w[j].len); wr32(h + 8, (uint32_t)off); wr32(h + 12, 0);
        add_mem(c->v, h, 16); add_want(c->v, &w[j]); off += w[j].len;
    }
    wr32(c->tab + 16 * ei + 4, (uint32_t)(12 + total));
    wr32(c->tab + 16 * ei + 8, (uint32_t)start);
    c->cursor = start + 12 + total;
    free(pb.r); free(pd.r);
}

/* ---- startup -------------------------------------------------------------------------------------------------------- */
static vfile g_vtpa, g_vtpa2, g_vcsv;
static psp_io_vfile g_vf[3];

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
 * "random" picture for the rest. The Link Disc's pictures are appended as lazy LZO records: the base TPK body is kept as a file segment (one read from
 * data.tpa) and only the added records' compressed bytes are read (lazily) from linkdata. */
static void add_disc_art(bctx *c, char names[][64], int nsong) {
    uint32_t ph = lk_djb2("system/disc.tpk");
    int ei = find_entry(c->tab, c->count, ph);
    if (ei < 0) return;
    uint32_t size = rd32(c->tab + 16 * ei + 4);
    uint64_t at = rd32(c->tab + 16 * ei + 8);
    uint8_t hdr[12];
    if (size < 12 || !read_at(c->fb, at, hdr, 12)) return;
    if (hdr[4] != 1 || hdr[5] != 0) {   /* the base disc TPK is LZO and clear on this game; leave it untouched otherwise */
        psp_log("link charts: system/disc.tpk has an unexpected format (hdr4=%u hdr5=%u); disc art not added\n", (unsigned)hdr[4], (unsigned)hdr[5]);
        return;
    }
    uint8_t *buf = malloc(size ? size : 1);
    lmeta *base = NULL; size_t nb = 0;
    if (!buf || !read_at(c->fb, at, buf, size) || meta_parse_buf(buf, size, at, 0, 0, &base, &nb) != 0) { free(buf); free(base); return; }
    free(buf);
    const lmeta **add = malloc(((size_t)nsong * 4 + 1) * sizeof *add);
    if (!add) { free(base); return; }
    size_t na = 0;
    for (int i = 0; i < nsong; i++)
        for (size_t d = 0; d < 4; d++) {
            char path[300];
            snprintf(path, sizeof path, "system/disc/%s_%s.gim", names[i], k_pdifs[d]);
            uint32_t h = lk_djb2(path);
            int have = 0;
            for (size_t k = 0; k < nb; k++) if (base[k].hash == h) have = 1;
            const lmeta *lk = link_find(h);
            if (!have && lk && lk->lzo) add[na++] = lk;
        }
    if (!na) { free(add); free(base); return; }
    uint64_t total_dec = 0, base_body = 0;
    for (size_t k = 0; k < nb; k++) { total_dec += base[k].size; base_body += 16 + base[k].csize; }
    uint64_t added_body = 0;
    for (size_t j = 0; j < na; j++) added_body += 16 + add[j]->csize;
    uint64_t body = base_body + added_body;
    uint8_t *hd = malloc(12 + 16 * na);
    if (!hd) { free(add); free(base); return; }
    own_add(hd);
    memcpy(hd, hdr, 12);
    size_t ncount = nb + na;
    hd[6] = (uint8_t)ncount; hd[7] = (uint8_t)(ncount >> 8);
    wr32(hd + 8, (uint32_t)body);
    uint64_t start = c->v->size;
    add_mem(c->v, hd, 12);
    add_file(c->v, at + 12, base_body);   /* base records, unchanged (headers + LZO payloads; drop any trailing pad) */
    for (size_t j = 0; j < na; j++) {
        uint8_t *h = hd + 12 + 16 * j;
        wr32(h, add[j]->hash); wr32(h + 4, add[j]->csize); wr32(h + 8, (uint32_t)total_dec); wr32(h + 12, 0);
        add_mem(c->v, h, 16);
        add_lazy(c->v, (void *)((uintptr_t)add[j] | 1), add[j]->csize);   /* raw LZO bytes */
        total_dec += add[j]->size;
    }
    wr32(c->tab + 16 * ei + 4, (uint32_t)(12 + body));
    wr32(c->tab + 16 * ei + 8, (uint32_t)start);
    c->cursor = start + 12 + body;
    c->st.art += (int)na;
    if (getenv("EMOTIONALSENSE_LINK_CHECK")) {
        uint32_t nl = (uint32_t)(12 + body);
        uint8_t *img = malloc(nl ? nl : 1);
        int64_t r = img ? vread(c->v, start, img, nl) : -1;
        lk_tpk t = { 0 };
        int rc = (r == (int64_t)nl) ? lk_tpk_parse(img, nl, aes_crypt, &g_cx, &t) : -2;
        psp_log("link check: disc virtual %u bytes, read %lld, parse %d, records %zu (base %zu + added %zu)\n",
                nl, (long long)r, rc, t.n, nb, na);
        if (rc != 0 && img) {
            size_t cnt = img[6] | ((size_t)img[7] << 8), pos = 0, bl = nl - 12;
            for (size_t k = 0; k < cnt; k++) {
                if (pos + 16 > bl) { psp_log("link check: rec %zu hdr past body (%zu/%zu)\n", k, pos, bl); break; }
                uint32_t h = rd32(img + 12 + pos), cs = rd32(img + 12 + pos + 4);
                if (cs > bl - pos - 16) { psp_log("link check: rec %zu cs=%u past body (pos %zu, bl %zu)\n", k, cs, pos, bl); break; }
                uint32_t dl; uint8_t *d = lzo_decode(img + 12 + pos + 16, cs, &dl);
                if (!d) { psp_log("link check: rec %zu hash=%08X cs=%u LZO fail (pos %zu)\n", k, h, cs, pos); break; }
                free(d); pos += 16 + cs;
            }
        }
        lk_tpk_free(&t); free(img);
    }
    free(add); free(base);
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
        uint64_t dsize = file_size(fd);
        if (!read_at(fd, 0, d12, 12)) { *why = "read"; goto fail; }
        cntd = d12[6] | (d12[7] << 8);
        tabdb = malloc(16 * (size_t)cntd + 1);
        if (!tabdb || !read_at(fd, 12, tabdb, 16 * (size_t)cntd)) { *why = "read"; goto fail; }
        if (d12[5] == 1) aes_crypt(&g_cx, tabdb, cntd, 1);
        if (!key_ok(tabdb, cntd, dsize)) { *why = "tpa table (wrong key?)"; goto fail; }
        tabd = tabdb;
    }
    v->f = fb;
    v->load = lazy_load; v->release = lazy_release;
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
    own_add(tabb);
    if (fd && fd != fb) fclose(fd);
    return 0;
fail:
    free(tabb); free(tabdb);
    if (fd && fd != fb) fclose(fd);
    if (fb) fclose(fb);
    return -1;
}


/* Library mode: free the heap/FILEs of the virtual files before the module is unloaded (dlclose does not free them). */
void metro_link_charts_shutdown(void) {
    vfile *vs[3] = { &g_vtpa, &g_vtpa2, &g_vcsv };
    for (int i = 0; i < 3; i++) {
        free(vs[i]->s);
        if (vs[i]->f) fclose(vs[i]->f);
        memset(vs[i], 0, sizeof *vs[i]);
    }
    for (size_t i = 0; i < g_nown; i++) free(g_own[i]);
    g_nown = 0;
    for (size_t i = 0; i < g_nlink; i++) free(g_link[i].dec);
    free(g_link); g_link = NULL; g_nlink = 0;
    for (int i = 0; i < 62; i++) { free(g_fc[i].buf); g_fc[i].buf = NULL; g_fc[i].len = 0; }
    memset(g_faes, 0, sizeof g_faes); memset(g_flzo, 0, sizeof g_flzo); g_link_dir[0] = 0;
    av_free(g_cx.enc); av_free(g_cx.dec);
    memset(&g_cx, 0, sizeof g_cx);
    memset(g_vf, 0, sizeof g_vf);
}

void metro_link_charts_init(const char *data) {
    metro_link_charts_shutdown();   /* re-entrant: a second init starts clean */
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
    if (make_tpa(&g_vtpa, disc_tpa, disc_tpa, names, nsong, &st, &why)) goto fail;
    if (season2) {
        if (make_tpa(&g_vtpa2, ms_tpa, disc_tpa, names, nsong, &st2, &why)) goto fail;
    }
    add_mem(&g_vcsv, newcsv, nl);
    own_add(newcsv); newcsv = NULL;
    g_vf[0] = (psp_io_vfile){ g_vtpa.size, vread, &g_vtpa };
    psp_io_add_virtual(DISC_TPA, &g_vf[0]);
    if (season2) {
        g_vf[1] = (psp_io_vfile){ g_vtpa2.size, vread, &g_vtpa2 };
        psp_io_add_virtual(MS_TPA, &g_vf[1]);
    }
    g_vf[2] = (psp_io_vfile){ g_vcsv.size, vread, &g_vcsv };
    psp_io_add_virtual(DISC_CSV, &g_vf[2]);
    psp_log("link charts: %d songs, +%d charts, %d replaced, +%d pictures, %d list rows updated; season 2: %s (%d songs, +%d, %d replaced, %d NM restored in %d songs), %.0f ms\n",
            st.songs, st.added, st.replaced, st.art, rows, season2 ? "yes" : "no", st2.songs, st2.added, st2.replaced, st2.restored, st2.s2_songs,
            (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC);
    free(lkb); free(csvb); lk_tpk_free(&lt); lk_tpk_free(&ct);
    return;
fail:
    free(lkb); free(csvb); free(merged); free(newcsv);
    lk_tpk_free(&lt); lk_tpk_free(&ct);
    metro_link_charts_shutdown();
    psp_log("link charts: off (%s)\n", why);
}
#endif
