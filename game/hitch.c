/* hitch.c -- host fast paths for the two guest routines that dominate the MainGame load (Round 56, P2).
 *
 * The profile of the load frames shows the guest byte-loop memset and its LZO1X decoder (the same stream the link
 * tools already decode with lk_lzo1x_decompress), plus AES and copies. Replacing these changes no game state: same
 * arguments, same return value, same bytes. Ranges that are not plain guest memory fall back to the guest routine. */
#include "edition.h"

#if defined(METRO_FN_MEMSET) || defined(METRO_FN_LZO_DECOMPRESS)
#include <psprecomp/cpu.h>
#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "linktpk.h"

static int hitch_trace(void) {
    static int t = -1;
    if (t < 0) t = getenv("EMOTIONALSENSE_METRO_TRACE_HITCH") != NULL;
    return t;
}
#endif

#if defined(METRO_FN_MEMSET)
void METRO_REAL(METRO_FN_MEMSET)(void);
void METRO_WRAP(METRO_FN_MEMSET)(void) {
    const uint32_t dst = psp_arg(0), val = psp_arg(1), n = psp_arg(2);
    /* Small stores are cheaper in the guest loop than through a host call. */
    if (n >= 1024u) {
        void *d = psp_mem_ptr(dst, n);
        if (d) {
            if (hitch_trace()) psp_log("hitch: memset dst=%08x val=%02x n=%u\n", dst, val & 0xffu, n);
            memset(d, (int)(val & 0xffu), n);
            psp_mem_note_write(dst, n);
            psp_ret(dst);
            return;
        }
    }
    METRO_REAL(METRO_FN_MEMSET)();
}
#endif

#if defined(METRO_FN_LZO_DECOMPRESS)
static uint32_t guest_room(uint32_t a) {
    uint32_t lo = 0, hi = 32u * 1024u * 1024u;
    while (lo < hi) {
        const uint32_t mid = lo + (hi - lo + 1u) / 2u;
        if (psp_mem_ptr(a, mid)) lo = mid; else hi = mid - 1u;
    }
    return lo;
}
void METRO_REAL(METRO_FN_LZO_DECOMPRESS)(void);
void METRO_WRAP(METRO_FN_LZO_DECOMPRESS)(void) {
    const uint32_t in = psp_arg(0), in_len = psp_arg(1), out = psp_arg(2), out_len_p = psp_arg(3);
    const uint8_t *src = psp_mem_ptr(in, in_len);
    if (src && out_len_p && psp_mem_ptr(out_len_p, 4)) {
        const uint32_t room = guest_room(out);
        uint8_t *dst = room ? (uint8_t *)psp_mem_ptr(out, room) : NULL;
        if (dst) {
            const int64_t r = lk_lzo1x_decompress(src, in_len, dst, room);
            if (r >= 0) {
                if (hitch_trace()) psp_log("hitch: lzo in=%08x in_len=%u out=%08x out_len=%lld\n", in, in_len, out, (long long)r);
                if (r) psp_mem_note_write(out, (uint32_t)r);
                psp_write32(out_len_p, (uint32_t)r);
                psp_ret(0);
                return;
            }
        }
    }
    METRO_REAL(METRO_FN_LZO_DECOMPRESS)();
}
#endif
