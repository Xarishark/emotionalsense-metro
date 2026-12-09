/* emotionalsense-metro -- YUV420 planar -> ABGR8888 (see avc_csc.h). */

#include "avc_csc.h"

#include <stddef.h>

static int32_t t_cy[256];
static int32_t t_rv[256], t_gv[256], t_gu[256], t_bu[256];
static int32_t t_frv[256], t_fbu[256], t_fgu[256], t_fgv[256];
static volatile int t_ready;

static void tables(void) {
    if (t_ready) return;
    for (int i = 0; i < 256; i++) {
        int c = i - 128;
        t_cy[i]  = (i - 16) * 76309;
        t_rv[i]  = 104597 * c + 32768;
        t_gv[i]  = -53279 * c;
        t_gu[i]  = -25675 * c;
        t_bu[i]  = 132201 * c + 32768;
        t_frv[i] = (91881 * c) >> 16;
        t_fbu[i] = (116130 * c) >> 16;
        t_fgu[i] = 22554 * c;
        t_fgv[i] = 46802 * c;
    }
    t_ready = 1;
}

static inline uint32_t clamp8(int v) { return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
static inline uint32_t pack(int r, int g, int b) {
    return 0xFF000000u | (clamp8(b) << 16) | (clamp8(g) << 8) | clamp8(r);
}

static inline void pair_lim(uint32_t *o, int ya, int yb, int u, int v, int npx) {
    const int rv = t_rv[v], gg = t_gu[u] + t_gv[v] + 32768, bu = t_bu[u];
    int c = t_cy[ya];
    o[0] = pack((c + rv) >> 16, (c + gg) >> 16, (c + bu) >> 16);
    if (npx > 1) {
        c = t_cy[yb];
        o[1] = pack((c + rv) >> 16, (c + gg) >> 16, (c + bu) >> 16);
    }
}

static inline void pair_full(uint32_t *o, int ya, int yb, int u, int v, int npx) {
    const int r = t_frv[v], g = (t_fgu[u] + t_fgv[v]) >> 16, b = t_fbu[u];
    o[0] = pack(ya + r, ya - g, ya + b);
    if (npx > 1) o[1] = pack(yb + r, yb - g, yb + b);
}

void avc_csc_420(const uint8_t *py, int ys, const uint8_t *pu, int us, const uint8_t *pv, int vs,
                 int fw, int fh, int full, uint32_t *dst, int stride_px, int x0, int y0, int w, int h) {
    tables();
    int xs = x0 < 0 ? 0 : x0;
    int xe = x0 + w > fw ? fw : x0 + w;
    for (int j = 0; j < h; j++) {
        const int sy = y0 + j;
        uint32_t *row = dst + (size_t)j * (size_t)stride_px;
        if (!py || !pu || !pv || sy < 0 || sy >= fh || xs >= xe) {
            for (int i = 0; i < w; i++) row[i] = 0xFF000000u;
            continue;
        }
        for (int i = 0; i < xs - x0; i++) row[i] = 0xFF000000u;
        for (int i = xe - x0; i < w; i++) row[i] = 0xFF000000u;
        const uint8_t *yr = py + (size_t)sy * (size_t)ys;
        const uint8_t *ur = pu + (size_t)(sy >> 1) * (size_t)us;
        const uint8_t *vr = pv + (size_t)(sy >> 1) * (size_t)vs;
        uint32_t *o = row + (xs - x0);
        int sx = xs;
        if (sx & 1) {
            if (full) pair_full(o, yr[sx], 0, ur[sx >> 1], vr[sx >> 1], 1);
            else      pair_lim(o, yr[sx], 0, ur[sx >> 1], vr[sx >> 1], 1);
            o++; sx++;
        }
        if (full) {
            for (; sx + 1 < xe; sx += 2, o += 2) pair_full(o, yr[sx], yr[sx + 1], ur[sx >> 1], vr[sx >> 1], 2);
            if (sx < xe) pair_full(o, yr[sx], 0, ur[sx >> 1], vr[sx >> 1], 1);
        } else {
            for (; sx + 1 < xe; sx += 2, o += 2) pair_lim(o, yr[sx], yr[sx + 1], ur[sx >> 1], vr[sx >> 1], 2);
            if (sx < xe) pair_lim(o, yr[sx], 0, ur[sx >> 1], vr[sx >> 1], 1);
        }
    }
}
