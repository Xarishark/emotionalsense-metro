#include "edition.h"
#include "sosfull.h"

#ifndef METRO_SOS_KEY_ADDR
void metro_sos_full_init(void) {}   /* this edition has no Son of Sun (full version) */
void metro_sos_full_shutdown(void) {}
void metro_sos_full_tick(void) {}
#else

#include "linktpk.h"
#include "psprecomp/hle.h"
#include "psprecomp/log.h"
#include "psprecomp/mem.h"

#include <libavutil/aes.h>
#include <libavutil/mem.h>
#include "linkvfile.h"

#define DISC_TPA  "disc0:/PSP_GAME/USRDIR/data.tpa"
#define MS_TPA    "ms0:psp/savedata/ulks46189dat/data.tpa"
#define DISC_CSV  "disc0:/PSP_GAME/USRDIR/common_script.tpk"
#define LISTS_PKG "system/portable_newselectmusic.tpk"   /* the Arcade stage lists: "[STAGE1]" ... one song id per line, per mode */

static int g_orig = -1, g_full = -1;   /* song ids, set when the Arcade part is active */
static struct AVAES *g_aes[2];   /* [0] encrypt, [1] decrypt */
static vfile g_v[2];
static psp_io_vfile g_vf[2];

static void aes_crypt(void *ctx, uint8_t *buf, size_t blocks, int decrypt) {
    (void)ctx;
    if (blocks) av_aes_crypt(g_aes[decrypt ? 1 : 0], buf, buf, (int)blocks, NULL, decrypt);
}

/* `no` of the row whose name is `name` in the music list text ("no,name,..."), or -1 */
static int row_no(const uint8_t *csv, size_t n, const char *name) {
    size_t ln = strlen(name);
    for (size_t p = 0; p < n;) {
        const uint8_t *e = memchr(csv + p, '\n', n - p), *l = csv + p;
        size_t len = e ? (size_t)(e - l) : n - p;
        const uint8_t *c = memchr(l, ',', len);
        if (c && (size_t)(l + len - (c + 1)) > ln && !memcmp(c + 1, name, ln) && c[1 + ln] == ',' && l[0] >= '0' && l[0] <= '9') return atoi((const char *)l);
        p += len + 1;
    }
    return -1;
}

/* The music list of the disc: ids of "sos" and "sosfull". */
static int song_ids(const char *host_csv, int *orig, int *full) {
    size_t n;
    uint8_t *b = slurp(host_csv, &n);
    lk_tpk t;
    int r = -1;
    if (!b) return -1;
    if (!lk_tpk_parse(b, n, aes_crypt, NULL, &t)) {
        for (size_t i = 0; i < t.n; i++)
            if (t.rec[i].size > 8 && !memcmp(t.rec[i].data, "no,name,", 8)) {
                *orig = row_no(t.rec[i].data, t.rec[i].size, "sos"); *full = row_no(t.rec[i].data, t.rec[i].size, "sosfull");
                r = *orig >= 0 && *full >= 0 ? 0 : -1;
            }
        lk_tpk_free(&t);
    }
    free(b);
    return r;
}

/* What the rewrite needs: the ids of the two songs (stage list lines) and their names (disc pictures). */
typedef struct { char a[16], b[16]; const char *orig, *full; } ids;

/* Stage lists: the song follows the original in every list that has the original (it may already sit elsewhere in the list). */
static int xf_lists(lk_tpk *t, const ids *d, int *n) {
    for (size_t i = 0; i < t->n; i++) {
        lk_rec *r = &t->rec[i];
        if (r->size < 8 || memcmp(r->data, "[STAGE1]", 8)) continue;
        uint8_t *tmp = malloc((size_t)r->size * 2 + 16), *out = malloc((size_t)r->size * 2 + 16);
        int c1, c2;
        if (!tmp || !out) { free(tmp); free(out); return -1; }
        size_t l1 = lk_text_drop_line(r->data, r->size, d->b, tmp, &c1);
        size_t l2 = lk_text_insert_after(tmp, l1, d->a, d->b, out, &c2);
        free(tmp);
        if (c2) { free(r->data); r->data = out; r->size = (uint32_t)l2; (*n)++; } else free(out);
    }
    return 0;
}

/* Disc pictures: the full version has none of its own (the select shows "RANDOM"); it gets the original's, as copies of the records. */
static int xf_disc(lk_tpk *t, const ids *d, int *n) {
    static const char *const difs[] = { "nm", "hd", "mx", "rd", "dp" };
    size_t old = t->n, k = old;
    lk_rec *all = malloc((old + 5) * sizeof *all);
    if (!all) return -1;
    memcpy(all, t->rec, old * sizeof *all);
    for (size_t j = 0; j < 5; j++) {
        char po[200], pf[200];
        snprintf(po, sizeof po, "system/disc/%s_%s.gim", d->orig, difs[j]); snprintf(pf, sizeof pf, "system/disc/%s_%s.gim", d->full, difs[j]);
        uint32_t ho = lk_djb2(po), hf = lk_djb2(pf);
        size_t src = old, dup = 0;
        for (size_t i = 0; i < old; i++) { if (t->rec[i].hash == ho) src = i; if (t->rec[i].hash == hf) dup = 1; }
        if (src == old || dup) continue;
        uint8_t *c = malloc(t->rec[src].size ? t->rec[src].size : 1);
        if (!c) { free(all); return -1; }
        memcpy(c, t->rec[src].data, t->rec[src].size);
        all[k++] = (lk_rec){ hf, t->rec[src].size, c };
        (*n)++;
    }
    free(t->rec); t->rec = all; t->n = k;
    return 0;
}

typedef struct { const char *path; int (*fn)(lk_tpk *, const ids *, int *); uint8_t *img; size_t len, entry; int changed; } job;

/* One virtual data.tpa over `base` (the disc's, or the Memory Stick's): the packages of `jobs` rebuilt and appended to the end of the file,
 * their table entries moved. Returns 0 on success. */
static int make_tpa(vfile *v, const char *base, const ids *d, job *jobs, int nj, const char **why) {
    FILE *f = fopen(base, "rb");
    uint8_t h12[12], *tab = NULL;
    uint64_t fsz;
    size_t cnt;
    if (!f) { *why = "open"; return -1; }
    fsz = file_size(f);
    if (!read_at(f, 0, h12, 12)) { *why = "read"; goto fail; }
    cnt = h12[6] | (h12[7] << 8);
    tab = malloc(12 + 16 * cnt);
    if (!tab || !read_at(f, 12, tab + 12, 16 * cnt)) { *why = "read"; goto fail; }
    memcpy(tab, h12, 12);
    if (h12[5] == 1) aes_crypt(NULL, tab + 12, cnt, 1);
    for (size_t i = 0; i < cnt; i++) if ((uint64_t)rd32(tab + 12 + 16 * i + 8) + rd32(tab + 12 + 16 * i + 4) > fsz) { *why = "tpa table (wrong key?)"; goto fail; }
    for (int j = 0; j < nj; j++) {
        job *jb = &jobs[j];
        uint32_t ph = lk_djb2(jb->path);
        size_t e = 0;
        for (; e < cnt && rd32(tab + 12 + 16 * e) != ph; e++) {}
        if (e == cnt) { *why = "package missing"; goto fail; }
        uint32_t off = rd32(tab + 12 + 16 * e + 8), size = rd32(tab + 12 + 16 * e + 4);
        uint8_t *pkg = malloc(size ? size : 1);
        lk_tpk t = { 0 };
        jb->changed = 0; jb->entry = e; jb->img = NULL;
        if (!pkg || !read_at(f, off, pkg, size) || lk_tpk_parse(pkg, size, aes_crypt, NULL, &t)) { free(pkg); *why = "package"; goto fail; }
        int rc = jb->fn(&t, d, &jb->changed);
        if (!rc && jb->changed) jb->img = lk_tpk_build(t.hdr, t.rec, t.n, aes_crypt, NULL, &jb->len);
        free(pkg); lk_tpk_free(&t);
        if (rc || (jb->changed && !jb->img)) { *why = "memory"; goto fail; }
    }
    if (!jobs[0].img) { *why = "no list has the original"; goto fail; }
    v->f = f;
    add_mem(v, tab, 12 + 16 * (uint64_t)cnt);
    add_file(v, 12 + 16 * (uint64_t)cnt, fsz - 12 - 16 * (uint64_t)cnt);
    uint64_t end = fsz;
    for (int j = 0; j < nj; j++) {
        if (!jobs[j].img) continue;
        add_mem(v, jobs[j].img, jobs[j].len);
        wr32(tab + 12 + 16 * jobs[j].entry + 4, (uint32_t)jobs[j].len);
        wr32(tab + 12 + 16 * jobs[j].entry + 8, (uint32_t)end);
        end += jobs[j].len;
    }
    wr32(tab + 8, (uint32_t)(end - 12));
    if (h12[5] == 1) aes_crypt(NULL, tab + 12, cnt, 0);
    return 0;
fail:
    free(tab); fclose(f);
    return -1;
}

/* Library mode: free the heap/FILEs of the virtual data.tpa before the module is unloaded (dlclose does not free them). */
void metro_sos_full_shutdown(void) {
    for (int i = 0; i < 2; i++) {
        if (g_v[i].s) {
            for (size_t j = 0; j < g_v[i].n; j++) if (g_v[i].s[j].mem) free((void *)g_v[i].s[j].mem);
            free(g_v[i].s);
        }
        if (g_v[i].f) fclose(g_v[i].f);
        memset(&g_v[i], 0, sizeof g_v[i]);
        memset(&g_vf[i], 0, sizeof g_vf[i]);
    }
    for (int i = 0; i < 2; i++) { av_free(g_aes[i]); g_aes[i] = NULL; }
    g_orig = g_full = -1;
}

void metro_sos_full_init(void) {
    metro_sos_full_shutdown();   /* re-entrant: a second init starts clean */
    const char *env = getenv("EMOTIONALSENSE_METRO_SON_OF_SUN_FULL");
    /* shortcut: off by default until the broken combo/score in its play is fixed (2026-12-14); =1 turns it on. */
    if (!env || strcmp(env, "1")) { psp_log("son of sun full: off (EMOTIONALSENSE_METRO_SON_OF_SUN_FULL is not 1)\n"); return; }
    const char *why = "";
    char tpa[1100], ms[1100], csv[1100];
    ids d = { "", "", "sos", "sosfull" };
    int orig, full;
    const uint8_t *key = psp_mem_ptr(METRO_SOS_KEY_ADDR, 16);
    if (!key) { why = "key"; goto fail; }
    g_aes[0] = av_aes_alloc(); g_aes[1] = av_aes_alloc();
    if (!g_aes[0] || !g_aes[1] || av_aes_init(g_aes[0], key, 128, 0) || av_aes_init(g_aes[1], key, 128, 1)) { why = "aes"; goto fail; }
    if (!psp_io_host_path(DISC_TPA, tpa, sizeof tpa) || !psp_io_host_path(DISC_CSV, csv, sizeof csv)) { why = "disc files"; goto fail; }
    if (song_ids(csv, &orig, &full)) { why = "no sos/sosfull in the music list"; goto fail; }
    snprintf(d.a, sizeof d.a, "%d", orig); snprintf(d.b, sizeof d.b, "%d", full);
    job jobs[2] = { { .path = LISTS_PKG, .fn = xf_lists }, { .path = "system/disc.tpk", .fn = xf_disc } }, j2[2] = { { .path = LISTS_PKG, .fn = xf_lists }, { .path = "system/disc.tpk", .fn = xf_disc } };
    if (make_tpa(&g_v[0], tpa, &d, jobs, 2, &why)) goto fail;
    int ms_lists = -1;
    if (psp_io_host_path(MS_TPA, ms, sizeof ms)) {   /* a data.tpa on the Memory Stick is read instead of the disc's */
        if (make_tpa(&g_v[1], ms, &d, j2, 2, &why)) goto fail;
        ms_lists = j2[0].changed;
    }
    g_vf[0] = (psp_io_vfile){ g_v[0].size, vread, &g_v[0] };
    psp_io_add_virtual(DISC_TPA, &g_vf[0]);
    if (ms_lists >= 0) {
        g_vf[1] = (psp_io_vfile){ g_v[1].size, vread, &g_v[1] };
        psp_io_add_virtual(MS_TPA, &g_vf[1]);
    }
    g_orig = orig; g_full = full;
    psp_log("son of sun full: song %d after %d in %d lists, %d disc pictures (memory stick copy: %d lists)\n", full, orig, jobs[0].changed, jobs[1].changed, ms_lists);
    return;
fail:
    metro_sos_full_shutdown();
    psp_log("son of sun full: off (%s)\n", why);
}

/* Freestyle: the game builds its list (song ids, 20-byte entries, last one the RANDOM tile; entry count at +1044) from every music row
 * but the 49th, which it skips on purpose. After each build we copy the original's entry to right below it with the full's id. The
 * full has a chart in all five modes (4B 5B 6B 4BFX 6BFX) like the original, so no per-mode check is needed. */
#define FS_LIST 0x001ACE38u
#define FS_STRIDE 20u
/* The full is only added when the profile has it unlocked in the current mode (the list builder's own check; unlock_all turns every entry on). */
static int full_unlocked(uint32_t mode, uint32_t chart) {
#if defined(METRO_UNLOCK_SONGS_BASE) && defined(METRO_UNLOCK_SONG_XOR)
    if (mode >= 6u || chart > 3u) return 0;
    if (chart == 3u) chart = 2u;   /* the game's 0x21924 maps chart 3 to 2 */
    uint32_t addr = METRO_UNLOCK_SONGS_BASE + (uint32_t)g_full * 180u + mode * 30u + chart * 10u;
    if (!psp_mem_ptr(addr, 2)) return 0;
    uint16_t d = (uint16_t)(psp_read16(addr) ^ METRO_UNLOCK_SONG_XOR);
    return (d & 3u) != 0u;
#else
    (void)mode;
    (void)chart;
    return 1;
#endif
}
void metro_sos_full_tick(void) {
    if (g_full < 0 || psp_read32(METRO_SCENE_WORD) != METRO_SCENE_SELECT_MUSIC) return;
    uint32_t n = psp_read32(FS_LIST + 1044);
    if (n < 3 || n > 50 || psp_read32(FS_LIST + 1040) != 0x33u || psp_read32(FS_LIST + (n - 1) * FS_STRIDE) != 0x33u) return;
    uint32_t at = n;   /* index of the original */
    for (uint32_t i = 0; i < n; i++) {
        uint32_t id = psp_read32(FS_LIST + i * FS_STRIDE);
        if (id == (uint32_t)g_full) return;   /* already there */
        if (id == (uint32_t)g_orig) at = i;
    }
    if (at >= n - 1) return;
    if (!full_unlocked(psp_read32(FS_LIST + 1048) & 0xffu, psp_read32(FS_LIST + 1056) & 0xffu)) return;
    for (uint32_t i = n; i > at + 1; i--)
        for (uint32_t w = 0; w < FS_STRIDE; w += 4) psp_write32(FS_LIST + i * FS_STRIDE + w, psp_read32(FS_LIST + (i - 1) * FS_STRIDE + w));
    psp_write32(FS_LIST + (at + 1) * FS_STRIDE, (uint32_t)g_full);
    /* The slot at at+1 still holds the old next entry's four owned per-entry fields; start them as the game's
     * builder does (-1), not with the next song's live objects. */
    for (uint32_t w = 4; w < FS_STRIDE; w += 4) psp_write32(FS_LIST + (at + 1) * FS_STRIDE + w, 0xFFFFFFFFu);
    psp_write32(FS_LIST + 1044, n + 1);
}
#endif
