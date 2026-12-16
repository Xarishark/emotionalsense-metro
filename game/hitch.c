/* hitch.c -- host fast paths for the two guest routines that dominate the MainGame load (Round 56, P2).
 *
 * The profile of the load frames shows the guest byte-loop memset and its LZO1X decoder (the same stream the link
 * tools already decode with lk_lzo1x_decompress), plus AES and copies. Replacing these changes no game state: same
 * arguments, same return value, same bytes. Ranges that are not plain guest memory fall back to the guest routine. */
#include "edition.h"

#if defined(METRO_FN_MEMSET) || defined(METRO_FN_LZO_DECOMPRESS)
#include <psprecomp/cpu.h>
#include <psprecomp/dispatch.h>
#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#include <libavutil/aes.h>

#include "linktpk.h"

static int hitch_trace(void) {
    static int t = -1;
    if (t < 0) t = getenv("EMOTIONALSENSE_METRO_TRACE_HITCH") != NULL;
    return t;
}
#endif

/* ---- guest call hook: host AES-128-ECB for the TPA record decrypt (Round 58) --------------------------------
 * The CE TPA reader calls the Rijndael buffer decrypt 0xE31B0(ctx, in, out, len) with mode 0 (ECB); the BS reader
 * calls the block decrypt 0xF1964(ctx, in, out) per 16 bytes. Both use the EBOOT's TPA key; libavutil's AES does
 * the same blocks on the host. Anything that is not the expected mode/geometry falls through to the guest. */
#if defined(METRO_LINK_KEY_ADDR)
#  define HITCH_TPA_KEY_ADDR METRO_LINK_KEY_ADDR
#elif defined(METRO_SOS_KEY_ADDR)
#  define HITCH_TPA_KEY_ADDR METRO_SOS_KEY_ADDR
#endif

#ifdef HITCH_TPA_KEY_ADDR
static struct AVAES *g_aes_dec;
static uint8_t g_aes_key[16];
static int g_aes_have;
static pthread_mutex_t g_aes_m = PTHREAD_MUTEX_INITIALIZER;

static int aead_ready(void) {
    const uint8_t *k = (const uint8_t *)psp_mem_ptr(HITCH_TPA_KEY_ADDR, 16);
    if (!k) return 0;
    if (g_aes_dec && g_aes_have && !memcmp(g_aes_key, k, 16)) return 1;
    if (!g_aes_dec) g_aes_dec = av_aes_alloc();
    if (!g_aes_dec) return 0;
    memcpy(g_aes_key, k, 16);
    if (av_aes_init(g_aes_dec, g_aes_key, 128, 1) < 0) { g_aes_have = 0; return 0; }
    g_aes_have = 1;
    return 1;
}

static int host_ecb_decrypt(const uint8_t *in, uint8_t *out, size_t len) {
    if (len < 16 || (len & 15)) return 0;
    pthread_mutex_lock(&g_aes_m);
    int ok = aead_ready();
    if (ok) av_aes_crypt(g_aes_dec, out, in, (int)(len / 16), NULL, 1);
    pthread_mutex_unlock(&g_aes_m);
    return ok;
}

static int host_one_block(uint32_t in, uint32_t out) {
    uint8_t *src = (uint8_t *)psp_mem_ptr(in, 16), *dst = (uint8_t *)psp_mem_ptr(out, 16);
    if (!src || !dst) return 0;
    uint8_t tmp[16];
    if (!host_ecb_decrypt(src, tmp, 16)) return 0;
    memcpy(dst, tmp, 16);
    psp_mem_note_write(out, 16);
    return 1;
}
#endif

static int host_aes_on(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("EMOTIONALSENSE_HOST_AES"); on = !(e && !strcmp(e, "0")); }
    return on;
}

/* The title and first selection loads are left to the guest so the scripted routes keep their timing; the host AES
 * is used only where the P2 hitches are: the MainGame load and the selection reload after the Result screen. */
static int fast_aes_allowed(void) {
#ifdef METRO_SCENE_WORD
    const uint32_t sc = psp_read32(METRO_SCENE_WORD);
    const uint32_t prev = psp_read32(METRO_SCENE_PREV_WORD);
    if (sc == METRO_SCENE_MAINGAME) return 1;                       /* gameplay load */
    if (sc == METRO_SCENE_SELECT_MUSIC && (prev == METRO_SCENE_RESULT || prev == 0x1Du)) return 1;  /* back from Result */
#if defined(METRO_LINK_KEY_ADDR)                                    /* CE: the first selection load too (CE routes do not depend on its timing) */
    if (sc == METRO_SCENE_SELECT_MUSIC) return 1;
#endif
    return 0;
#else
    return 1;
#endif
}

/* EMOTIONALSENSE_VERIFY_AES=1: let the guest run the real routine on a copy, compute the host result on another and
 * compare byte for byte (first mismatch logged); used to prove the host path before trusting it. */
static int verify_aes(void) {
    static int v = -1;
    if (v < 0) v = getenv("EMOTIONALSENSE_VERIFY_AES") != NULL;
    return v;
}
static int call_guest_checked(psp_fn_t fn, uint32_t ra) {
    psp_frame f = { ra, psp_cpu.frame };
    psp_cpu.frame = &f;
    fn();
    psp_cpu.frame = f.prev;
    if (psp_cpu.unwind == ra) psp_cpu.unwind = 0;
    return 0;
}

static int guest_call_hook(psp_fn_t fn, uint32_t ra) {
    static int trace = -1;
    if (trace < 0) trace = getenv("EMOTIONALSENSE_METRO_TRACE_GUEST_CALL") != NULL;
    const uint32_t a0 = psp_cpu.r[PSP_REG_A0], a1 = psp_cpu.r[PSP_REG_A1];
    const uint32_t a2 = psp_cpu.r[PSP_REG_A2], a3 = psp_cpu.r[PSP_REG_A3];
    if (trace && (ra == 0x000DFEE8u || ra == 0x000E03B0u || ra == 0x000E083Cu || ra == 0x000F1F10u)) {
        static int shown;
        if (shown < 30) {
            shown++;
            psp_log("guestcall ra=%08x a0=%08x a1=%08x a2=%08x a3=%08x sc=%u prev=%u next=%u req=%u vb=%llu\n", ra, a0, a1, a2, a3,
                    (unsigned)(psp_read32(METRO_SCENE_WORD)), (unsigned)(psp_read32(METRO_SCENE_PREV_WORD)),
                    (unsigned)(psp_read32(METRO_SCENE_NEXT_WORD)), (unsigned)(psp_read32(METRO_SCENE_REQUEST_BYTE)),
                    (unsigned long long)psp_display_vblanks());
        }
    }
#ifdef HITCH_TPA_KEY_ADDR
    if (!host_aes_on() || !fast_aes_allowed()) return 0;
    /* CE: Rijndael buffer decrypt of a whole TPA record, mode 0 (ECB), 16-byte blocks. */
    if ((ra == 0x000DFEE8u || ra == 0x000E03B0u || ra == 0x000E083Cu) && ra != 0u) {
        if (psp_read32(a0 + 4) != 16u || psp_read32(a0 + 12) != 0u || !a3 || (a3 & 15u)) return 0;
        uint8_t *src = (uint8_t *)psp_mem_ptr(a1, a3), *dst = (uint8_t *)psp_mem_ptr(a2, a3);
        if (!src || !dst) return 0;
        if (verify_aes()) {
            static int done;
            if (done < 8) {
                uint8_t *host = (uint8_t *)malloc(a3);
                if (host && host_ecb_decrypt(src, host, a3)) {
                    call_guest_checked(fn, ra);
                    size_t bad = 0, first = 0;
                    for (size_t i = 0; i < a3; i++) if (host[i] != dst[i]) { if (!bad) first = i; bad++; }
                    psp_log("verify-aes CE len=%u bad=%zu first=%zu host=%02x%02x guest=%02x%02x\n", a3, bad, first,
                            host[first], host[first + 1], dst[first], dst[first + 1]);
                    done++;
                }
                free(host);
                return 1;
            }
        }
        if (!host_ecb_decrypt(src, dst, a3)) return 0;
        if (trace) psp_log("host-aes CE hit len=%u sc=%u prev=%u vb=%llu\n", a3, (unsigned)psp_read32(METRO_SCENE_WORD), (unsigned)psp_read32(METRO_SCENE_PREV_WORD), (unsigned long long)psp_display_vblanks());
        psp_mem_note_write(a2, a3);
        psp_cpu.r[PSP_REG_V0] = 0;
        return 1;
    }
    /* BS: per-block Rijndael decrypt called from the ECB/CBC loops of the TPA reader. */
    if ((ra == 0x000F1F10u || ra == 0x000F1E10u) && ra != 0u) {
        if (psp_read32(a0 + 4) != 16u || psp_read32(a0 + 12) != 0u) return 0;
        if (verify_aes()) {
            static int done;
            if (done < 8) {
                uint8_t *src = (uint8_t *)psp_mem_ptr(a1, 16), *dst = (uint8_t *)psp_mem_ptr(a2, 16);
                if (src && dst) {
                    uint8_t host[16];
                    if (host_ecb_decrypt(src, host, 16)) {
                        call_guest_checked(fn, ra);
                        size_t bad = 0, first = 0;
                        for (size_t i = 0; i < 16; i++) if (host[i] != dst[i]) { if (!bad) first = i; bad++; }
                        psp_log("verify-aes BS bad=%zu first=%zu host=%02x%02x guest=%02x%02x\n", bad, first,
                                host[first], host[first + 1], dst[first], dst[first + 1]);
                        done++;
                    }
                }
                return 1;
            }
        }
        if (!host_one_block(a1, a2)) return 0;
        if (trace) { static int shown; if (shown < 4) { shown++; psp_log("host-aes BS hit sc=%u prev=%u vb=%llu\n", (unsigned)psp_read32(METRO_SCENE_WORD), (unsigned)psp_read32(METRO_SCENE_PREV_WORD), (unsigned long long)psp_display_vblanks()); } }
        psp_cpu.r[PSP_REG_V0] = 0;
        return 1;
    }
#endif
    return 0;
}
void metro_hitch_init(void) { psp_set_guest_call_hook(guest_call_hook); }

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
