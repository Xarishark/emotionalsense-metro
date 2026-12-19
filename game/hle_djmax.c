/* emotionalsense-metro -- additional HLE firmware implementations for DJMAX Metro (CE-KR).
 *
 * Implements the firmware modules and entry points needed beyond psprecomp's base table:
 * SysMemUserForUser, ThreadManForUser, ModuleMgrForUser, UtilsForUser, Kernel_Library,
 * sceDisplay, sceUmdUser, sceImpose, sceRtc, sceUtility (Savedata/MsgDialog/Install/Netconf),
 * sceVaudio, sceAtrac3plus, sceMpeg, sceLibFont (minimal), sceHprm and sceNet* stubs.
 */

#include <psprecomp/hle.h>
#include "psprecomp/log.h"
#include <psprecomp/cpu.h>
#include <psprecomp/dispatch.h>
#include <psprecomp/mem.h>
#include <psprecomp/render.h>
#include "edition.h"
#include "at3_dec.h"
#include "dialog.h"
#include "linkdisc.h"
#include "cardhold.h"
#include "calibrate.h"
#include "avc_dec.h"
#include "mfont.h"

#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#ifdef _WIN32
#  include <direct.h>
#endif

/* EMOTIONALSENSE_METRO_AUTOPLAY=1 (a dump-route aid, off by default): GPI bit 7 turns on the game's own debug autoplay
 * (docs/timing-ce.md), so a scripted route finishes a song and reaches the Result screen. */
static void hle_GetGPI(void) {
    const char *v = getenv("EMOTIONALSENSE_METRO_AUTOPLAY");
    psp_ret(v && *v && strcmp(v, "0") ? 128 : 0);
}
static void hle_ok(void) { psp_ret(SCE_KERNEL_ERROR_OK); }

static int av_trace(void) {
    static int t = -1;
    if (t < 0) t = getenv("EMOTIONALSENSE_METRO_TRACE_AV") != NULL;
    return t;
}
static int mpeg_trace(void) {
    static int t = -1;
    if (t < 0) t = getenv("EMOTIONALSENSE_METRO_TRACE_MPEG") != NULL;
    return t;
}
static int g_demux_trace_count;
static void av_hexdump(const char *what, uint32_t addr, uint32_t n) {
    if (!addr) return;
    uint8_t *p = (uint8_t *)psp_mem_ptr(addr, n);
    if (!p) return;
    psp_log("av: %s @0x%08X:", what, addr);
    for (uint32_t i = 0; i < n; i++) psp_log(" %02x", p[i]);
    psp_log_putc('\n');
}

/* ---- SysMemUserForUser / ThreadManForUser / ModuleMgrForUser ------------- */

static void hle_KernelTotalFreeMemSize(void) {
    /* Delegate to psprecomp's sceKernelMaxFreeMemSize (0xA291F107). */
    psp_hle_call(0xA291F107u);
}

static void hle_KernelSysClock2USec(void) {
    /* int sceKernelSysClock2USec(SceKernelSysClock *clock, u32 *low_sec, u32 *high_usec) */
    uint32_t clk = psp_arg(0);
    uint32_t p_sec = psp_arg(1);
    uint32_t p_usec = psp_arg(2);
    uint64_t us = 0;
    if (clk) {
        uint64_t lo = psp_read32(clk + 0);
        uint64_t hi = psp_read32(clk + 4);
        us = lo | (hi << 32);
    }
    if (p_sec)  psp_write32(p_sec,  (uint32_t)(us / 1000000ull));
    if (p_usec) psp_write32(p_usec, (uint32_t)(us % 1000000ull));
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static uint32_t g_mod_uid = 0x00100001u;
static void hle_KernelLoadModule(void) {
    uint32_t path_addr = psp_arg(0);
    if (getenv("EMOTIONALSENSE_METRO_TRACE_MOD")) {
        char path[256] = {0};
        if (path_addr) psp_str(path_addr, path, sizeof path);
        psp_log("mod: sceKernelLoadModule('%s') -> 0x%08X\n", path, g_mod_uid);
    }
    psp_ret(g_mod_uid++);
}

/* ---- sceUmdUser ---------------------------------------------------------- */

#define PSP_UMD_PRESENT  0x02u
#define PSP_UMD_READY    0x20u
#define PSP_UMD_READABLE 0x10u

static uint32_t g_umd_cbid;

static void hle_UmdActivate(void) {
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_UmdCheckMedium(void) {
    psp_ret(1u);
}

static void hle_UmdGetDriveStat(void) {
    const uint32_t link = metro_linkdisc_drive_stat(psp_cpu.r[31]);
    psp_ret(link ? link : PSP_UMD_PRESENT | PSP_UMD_READABLE | PSP_UMD_READY);
}

static void hle_UmdRegisterUMDCallBack(void) {
    g_umd_cbid = psp_arg(0);
    if (g_umd_cbid)
        psp_callback_notify(g_umd_cbid, PSP_UMD_PRESENT | PSP_UMD_READABLE | PSP_UMD_READY);
    if (getenv("EMOTIONALSENSE_METRO_TRACE_UMD"))
        psp_log("umd: register cbid=%u valid=%d\n", g_umd_cbid, psp_callback_valid(g_umd_cbid));
    psp_ret(SCE_KERNEL_ERROR_OK);
}

/* ---- Kernel_Library (memcpy / memset) ------------------------------------ */

static void hle_KernelMemset(void) {
    uint32_t dst = psp_arg(0);
    uint8_t  val = (uint8_t)psp_arg(1);
    uint32_t len = psp_arg(2);
    void *p = len ? psp_mem_ptr(dst, len) : NULL;
    if (p) {
        memset(p, val, len);
        psp_mem_note_write(dst, len);
    } else {
        for (uint32_t i = 0; i < len; i++) psp_write8(dst + i, val);
    }
    psp_ret(dst);
}

static void hle_KernelMemcpy(void) {
    uint32_t dst = psp_arg(0), src = psp_arg(1), len = psp_arg(2);
    void *dp = len ? psp_mem_ptr(dst, len) : NULL;
    const void *sp = len ? psp_mem_ptr(src, len) : NULL;
    if (dp && sp) {
        memmove(dp, sp, len);
        psp_mem_note_write(dst, len);
    } else {
        for (uint32_t i = 0; i < len; i++) psp_write8(dst + i, psp_read8(src + i));
    }
    psp_ret(dst);
}

/* ---- sceDisplay ---------------------------------------------------------- */

static void hle_DisplayGetFramePerSec(void) {
    psp_cpu.f[0] = 59.94006f;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_DisplayWaitVblankStart(void) {
    /* Delegate to psprecomp's sceDisplayWaitVblank (0x36CDFADE). */
    psp_hle_call(0x36CDFADEu);
}

/* ---- sceRtc -------------------------------------------------------------- */

static void fill_psp_time(uint32_t ptr, int local) {
    if (!ptr) return;
    time_t now = time(NULL);
    struct tm t;
#ifdef _WIN32
    if (local) localtime_s(&t, &now); else gmtime_s(&t, &now);
#else
    if (local) localtime_r(&now, &t); else gmtime_r(&now, &t);
#endif
    psp_write16(ptr + 0,  (uint16_t)(t.tm_year + 1900));
    psp_write16(ptr + 2,  (uint16_t)(t.tm_mon + 1));
    psp_write16(ptr + 4,  (uint16_t)t.tm_mday);
    psp_write16(ptr + 6,  (uint16_t)t.tm_hour);
    psp_write16(ptr + 8,  (uint16_t)t.tm_min);
    psp_write16(ptr + 10, (uint16_t)t.tm_sec);
    psp_write32(ptr + 12, 0);
}

static void hle_RtcGetCurrentClock(void) {
    fill_psp_time(psp_arg(0), 0);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_RtcGetCurrentClockLocalTime(void) {
    fill_psp_time(psp_arg(0), 1);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

/* ---- sceUtility ---------------------------------------------------------- */

#ifdef METRO_SCENE_WORD
#define SCENE_FOR_LOG psp_read32(METRO_SCENE_WORD)
#else
#define SCENE_FOR_LOG 0u /* the edition has no scene word yet */
#endif
static int g_confirm_cross = METRO_NATIVE_CONFIRM_CROSS;

static void hle_UtilityGetSystemParamInt(void) {
    uint32_t id = psp_arg(0), out = psp_arg(1);
    uint32_t val = 0;
    if (id == 8) val = 1;                       /* PSP_SYSTEMPARAM_ID_INT_LANGUAGE: 1 = English */
    if (id == 9) val = g_confirm_cross ? 1 : 0; /* PSP_SYSTEMPARAM_ID_INT_BUTTON_PREFERENCE */
    if (getenv("EMOTIONALSENSE_METRO_TRACE_UTIL"))
        psp_log("util: GetSystemParamInt id=%u -> %u\n", id, val);
    if (out) psp_write32(out, val);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static uint32_t g_savedata_status;
static uint32_t g_msgdialog_status;
static uint32_t g_install_status;
static uint32_t g_netconf_status;

#define SD_MODE      0x30
#define SD_GAMENAME  0x3C
#define SD_SAVENAME  0x4C
#define SD_FILENAME  0x64
#define SD_BUF       0x74
#define SD_BUFSIZE   0x78
#define SD_DATASIZE  0x7C

static void hle_mkdir(const char *p) {
#ifdef _WIN32
    _mkdir(p);
#else
    mkdir(p, 0755);
#endif
}

static void savedata_mkdirs(const char *dir) {
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s", dir);
    for (char *p = tmp + 1; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        hle_mkdir(tmp);
        *p = '/';
    }
    hle_mkdir(tmp);
}

static int savedata_write(const char *path, const void *data, uint32_t size) {
    char dir[512];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) { *slash = '\0'; savedata_mkdirs(dir); }
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t n = fwrite(data, 1, size, f);
    fclose(f);
    return n == size ? 0 : -1;
}

static int savedata_read(const char *path, void *buf, uint32_t cap) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t n = fread(buf, 1, cap, f);
    fclose(f);
    return (int)n;
}

static void hle_SavedataInitStart(void) {
    uint32_t params = psp_arg(0);
    uint32_t res = 0;
    if (params) {
        uint32_t mode = psp_read32(params + SD_MODE);
        char game[16] = {0}, save[24] = {0}, file[16] = {0}, path[512];
        psp_str(params + SD_GAMENAME, game, sizeof game);
        psp_str(params + SD_SAVENAME, save, sizeof save);
        psp_str(params + SD_FILENAME, file, sizeof file);
        if (file[0]) {
            char dir[64], esc[192];
            /* "<>" is the firmware's "no save name": the folder is just the game id, as on a PSP
             * and in PPSSPP, so saves copy over and the name is the same on Windows. */
            if (!strcmp(save, "<>")) save[0] = '\0';
            snprintf(dir, sizeof dir, "%s%s", game, save);
            psp_io_escape_name(dir, esc, sizeof esc);
            snprintf(path, sizeof path, "%s/ms/PSP/SAVEDATA/%s/%s",
                     psp_io_root(), esc, file);
            if (!save[0]) {   /* earlier builds wrote "<game><>": move it once, never over a newer one */
                char old[512], now[512], oldname[64], oldesc[192];
                struct stat st;
                snprintf(oldname, sizeof oldname, "%s<>", game);
                psp_io_escape_name(oldname, oldesc, sizeof oldesc);
                snprintf(old, sizeof old, "%s/ms/PSP/SAVEDATA/%s", psp_io_root(), oldesc);
                snprintf(now, sizeof now, "%s/ms/PSP/SAVEDATA/%s", psp_io_root(), esc);
                if (stat(old, &st) == 0 && stat(now, &st) != 0 && rename(old, now) == 0)
                    psp_log("util: save folder %s -> %s\n", oldesc, esc);
            }
            if (getenv("EMOTIONALSENSE_METRO_TRACE_UTIL"))
                psp_log("util: SavedataInitStart mode=%u path=%s vblank=%llu size=%u ra=0x%08X\n",
                        mode, path, (unsigned long long)psp_display_vblanks(),
                        psp_read32(params + SD_DATASIZE), psp_cpu.r[PSP_REG_RA]);
            if (mode == 1 || mode == 5) {          /* SAVE / AUTOSAVE */
                uint32_t buf = psp_read32(params + SD_BUF);
                uint32_t len = psp_read32(params + SD_DATASIZE);
                void *p = len ? psp_mem_ptr(buf, len) : NULL;
                if (p) savedata_write(path, p, len);
                else if (!len) {   /* an empty save only makes the folder (the Link Disc install); never truncate a file */
                    char dir[512];
                    snprintf(dir, sizeof dir, "%s", path);
                    char *slash = strrchr(dir, '/');
                    if (slash) { *slash = '\0'; savedata_mkdirs(dir); }
                }
            } else if (mode == 0 || mode == 4) {   /* LOAD / AUTOLOAD */
                uint32_t buf = psp_read32(params + SD_BUF);
                uint32_t cap = psp_read32(params + SD_BUFSIZE);
                void *p = cap ? psp_mem_ptr(buf, cap) : NULL;
                int n = p ? savedata_read(path, p, cap) : -1;
                if (p && n > 0) psp_mem_note_write(buf, (uint32_t)n);
                if (n >= 0) psp_write32(params + SD_DATASIZE, (uint32_t)n);
                else res = 0x80110307u;            /* SCE_UTILITY_SAVEDATA_ERROR_LOAD_NO_DATA */
            } else if (mode == 3) {                /* DELETE */
                remove(path);
            }
        }
        psp_write32(params + 44, res);
    }
    g_savedata_status = 2;   /* VISIBLE */
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_SavedataUpdate(void) {
    if (g_savedata_status == 2) g_savedata_status = 3;   /* QUIT */
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_SavedataShutdownStart(void) {
    g_savedata_status = 4;   /* FINISHED */
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_SavedataGetStatus(void) {
    uint32_t s = g_savedata_status;
    if (s == 4) g_savedata_status = 0;
    psp_ret(s);
}

static void hle_MsgDialogInitStart(void) {
    uint32_t params = psp_arg(0);
    if (params) psp_write32(params + 44, 0);
    g_msgdialog_status = 2;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MsgDialogUpdate(void) {
    if (g_msgdialog_status == 2) g_msgdialog_status = 3;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MsgDialogShutdownStart(void) {
    g_msgdialog_status = 4;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MsgDialogGetStatus(void) {
    uint32_t s = g_msgdialog_status;
    if (s == 4) g_msgdialog_status = 0;
    psp_ret(s);
}

static void hle_InstallInitStart(void) {
    uint32_t params = psp_arg(0);
    if (params) psp_write32(params + 44, 0);
    g_install_status = 2;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_InstallUpdate(void) {
    if (g_install_status == 2) g_install_status = 3;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_InstallShutdownStart(void) {
    g_install_status = 4;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_InstallGetStatus(void) {
    uint32_t s = g_install_status;
    if (s == 4) g_install_status = 0;
    psp_ret(s);
}

static void hle_NetconfInitStart(void) {
    uint32_t params = psp_arg(0);
    if (params) psp_write32(params + 44, 0);
    g_netconf_status = 2;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_NetconfUpdate(void) {
    if (g_netconf_status == 2) g_netconf_status = 3;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_NetconfShutdownStart(void) {
    g_netconf_status = 4;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_NetconfGetStatus(void) {
    uint32_t s = g_netconf_status;
    if (s == 4) g_netconf_status = 0;
    psp_ret(s);
}

/* ---- sceHprm / sceNet* (safe single-player stubs) ------------------------ */

static void hle_HprmLatch(void) {
    uint32_t dst = psp_arg(0);
    if (dst) {
        for (uint32_t i = 0; i < 16; i += 4) psp_write32(dst + i, 0);
    }
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_NetGetLocalEtherAddr(void) {
    uint32_t dst = psp_arg(0);
    if (dst) {
        static const uint8_t mac[6] = { 0x02, 0x00, 0x00, 0x46, 0x19, 0x00 };
        for (uint32_t i = 0; i < 6; i++) psp_write8(dst + i, mac[i]);
    }
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_NetEtherNtostr(void) {
    uint32_t dst = psp_arg(1);
    if (dst) {
        const char *s = "02:00:00:46:19:00";
        for (size_t i = 0; i <= strlen(s); i++) psp_write8(dst + (uint32_t)i, (uint8_t)s[i]);
    }
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_NetAdhocctlGetState(void) {
    uint32_t dst = psp_arg(0);
    if (dst) psp_write32(dst, 0);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

/* ---- sceLibFont (Noto Sans through mfont.c) ------------------------------ */
/* The game never sets a size or a style (no sceFontSetResolution/SetFontStyle call is made): one size, METRO_FONT_EM pixels (Bold), fits
 * the layout it was written for (a 16 row cell, baseline 13 rows down). Metrics are real and proportional. */

#define METRO_FONT_EM   14.0f
#define METRO_FONT_ASC  13          /* rows from the top of the cell to the baseline */
#define METRO_FONT_H    16u         /* cell height */
#define METRO_FONT_W    15u         /* the widest advance: a CJK glyph */

static int font_trace(void) {
    static int t = -1;
    if (t < 0) t = getenv("EMOTIONALSENSE_METRO_TRACE_FONT") != NULL;
    return t;
}

static void hle_FontNewLib(void) {
    uint32_t p_err = psp_arg(1);
    if (p_err) psp_write32(p_err, 0);
    if (font_trace()) psp_log("font: sceFontNewLib -> 1\n");
    psp_ret(1u);
}

static void hle_FontFindOptimumFont(void) {
    uint32_t p_err = psp_arg(2);
    if (p_err) psp_write32(p_err, 0);
    if (font_trace()) psp_log("font: sceFontFindOptimumFont -> 0\n");
    psp_ret(0u);
}

static void hle_FontOpen(void) {
    uint32_t p_err = psp_arg(3);
    if (p_err) psp_write32(p_err, 0);
    if (font_trace()) psp_log("font: sceFontOpen -> 1\n");
    psp_ret(1u);
}

static void hle_FontGetFontInfo(void) {
    uint32_t info = psp_arg(1);
    if (info) {
        void *p = psp_mem_ptr(info, 264);
        if (p) {
            memset(p, 0, 264);
            psp_mem_note_write(info, 264);
        }
        /* SceFontInfo: 26.6 fixed-point integer metrics at +0x00..+0x24,
         * matching PSP libfont layout (maxGlyphBaseYI at +0x14 sets baseline). */
        psp_write32(info + 0x00, METRO_FONT_W << 6);  /* maxGlyphWidthI */
        psp_write32(info + 0x04, METRO_FONT_H << 6);  /* maxGlyphHeightI */
        psp_write32(info + 0x08, METRO_FONT_ASC << 6);                  /* maxGlyphAscenderI */
        psp_write32(info + 0x0C, (METRO_FONT_H - METRO_FONT_ASC) << 6); /* maxGlyphDescenderI */
        psp_write32(info + 0x10, 0);                  /* maxGlyphLeftXI */
        psp_write32(info + 0x14, METRO_FONT_ASC << 6);  /* maxGlyphBaseYI */
        psp_write32(info + 0x18, 0);                  /* minGlyphCenterXI */
        psp_write32(info + 0x1C, METRO_FONT_ASC << 6);  /* maxGlyphTopYI */
        psp_write32(info + 0x20, METRO_FONT_W << 6);  /* maxGlyphAdvanceXI */
        psp_write32(info + 0x24, METRO_FONT_H << 6);  /* maxGlyphAdvanceYI */
        /* Float metrics at +0x28..+0x4C and pixel u16 dimensions at +0x50..+0x56. */
        float fw = (float)METRO_FONT_W, fh = (float)METRO_FONT_H, fa = (float)METRO_FONT_ASC;
        uint32_t uw, uh, ua;
        memcpy(&uw, &fw, 4);
        memcpy(&uh, &fh, 4);
        memcpy(&ua, &fa, 4);
        psp_write32(info + 0x28, uw);                 /* maxGlyphWidthF */
        psp_write32(info + 0x2C, uh);                 /* maxGlyphHeightF */
        psp_write32(info + 0x30, ua);                 /* maxGlyphAscenderF */
        psp_write32(info + 0x3C, ua);                 /* maxGlyphBaseYF */
        psp_write32(info + 0x44, ua);                 /* maxGlyphTopYF */
        psp_write32(info + 0x48, uw);                 /* maxGlyphAdvanceXF */
        psp_write32(info + 0x4C, uh);                 /* maxGlyphAdvanceYF */
        psp_write16(info + 0x50, (uint16_t)METRO_FONT_W);
        psp_write16(info + 0x52, (uint16_t)METRO_FONT_H);
        psp_write16(info + 0x54, (uint16_t)METRO_FONT_W);
        psp_write16(info + 0x56, (uint16_t)METRO_FONT_H);
    }
    if (font_trace()) psp_log("font: sceFontGetFontInfo\n");
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static int32_t font_fx(float v) { return (int32_t)floorf(v * 64.0f + 0.5f); }

static void hle_FontGetCharInfo(void) {
    uint32_t ch = psp_arg(1) & 0xFFFFu;
    uint32_t info = psp_arg(2);
    mfont_glyph g;
    const int found = mfont_metrics(ch, 1, METRO_FONT_EM, &g);
    if (font_trace()) mfont_seen(ch, found || ch < 0x20u);
    if (info) {
        void *p = psp_mem_ptr(info, 60);
        if (p) {
            memset(p, 0, 60);
            psp_mem_note_write(info, 60);
        }
        const int32_t adv = font_fx(g.adv);
        /* SceFontCharInfo after the four bitmap words: width, height, ascender, descender, bearingHX, bearingHY, advanceH,
         * bearingVX, bearingVY, advanceV (26.6) */
        psp_write32(info + 0,  (uint32_t)g.bw);               /* bitmapWidth */
        psp_write32(info + 4,  (uint32_t)g.bh);               /* bitmapHeight */
        psp_write32(info + 8,  (uint32_t)g.left);             /* bitmapLeft */
        psp_write32(info + 12, (uint32_t)g.top);              /* bitmapTop */
        /* the game steps its pen by width + 1 pixel (measured, Round 23; it ignores advanceH): width = advance - 1 */
        psp_write32(info + 16, (uint32_t)font_fx(g.adv > 1.0f ? g.adv - 1.0f : 0.0f));  /* width */
        psp_write32(info + 20, (uint32_t)font_fx((float)g.bh));            /* height */
        psp_write32(info + 24, (uint32_t)font_fx((float)g.top));           /* ascender */
        psp_write32(info + 28, (uint32_t)font_fx((float)(g.bh - g.top)));  /* descender */
        psp_write32(info + 32, (uint32_t)font_fx((float)g.left));          /* bearingHX */
        psp_write32(info + 36, (uint32_t)font_fx((float)g.top));           /* bearingHY */
        psp_write32(info + 40, (uint32_t)adv);                             /* advanceH */
        psp_write32(info + 44, 0);                                         /* bearingVX */
        psp_write32(info + 48, 0);                                         /* bearingVY */
        psp_write32(info + 52, METRO_FONT_H << 6);                         /* advanceV */
    }
    if (font_trace()) psp_log("font: sceFontGetCharInfo ch=0x%X adv=%.2f bmp=%dx%d left=%d top=%d\n", ch, g.adv, g.bw, g.bh, g.left, g.top);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_FontGetCharGlyphImage(void) {
    uint32_t ch = psp_arg(1) & 0xFFFFu;
    uint32_t glyph_ptr = psp_arg(2);
    if (!glyph_ptr) { psp_ret(SCE_KERNEL_ERROR_OK); return; }

    uint32_t fmt          = psp_read32(glyph_ptr + 0);
    int32_t  x0           = (int32_t)psp_read32(glyph_ptr + 4) >> 6;
    int32_t  y0           = (int32_t)psp_read32(glyph_ptr + 8) >> 6;
    uint32_t buf_w        = psp_read16(glyph_ptr + 12);
    uint32_t buf_h        = psp_read16(glyph_ptr + 14);
    uint32_t bytes_per_ln = psp_read16(glyph_ptr + 16);
    uint32_t buf_addr     = psp_read32(glyph_ptr + 20);

    mfont_glyph g;
    const int found = mfont_metrics(ch, 1, METRO_FONT_EM, &g);
    if (font_trace()) {
        mfont_seen(ch, found || ch < 0x20u);
        static uint64_t last_vb;
        const uint64_t vb = psp_display_vblanks();
        if (vb - last_vb > 20) psp_log("font: text drawn at vblank %llu (scene %u)\n", (unsigned long long)vb, SCENE_FOR_LOG);
        last_vb = vb;
        static int c;
        if (c++ < 24)
            psp_log("font: sceFontGetCharGlyphImage ch=0x%X fmt=%u pos=(%d,%d) buf=%ux%u bpl=%u ptr=0x%08X\n",
                    ch, fmt, x0, y0, buf_w, buf_h, bytes_per_ln, buf_addr);
    }

    if (!buf_addr || !buf_w || !buf_h || !bytes_per_ln || g.bw <= 0 || g.bh <= 0) {
        psp_ret(SCE_KERNEL_ERROR_OK);
        return;
    }

    uint32_t total_bytes = buf_h * bytes_per_ln;
    uint8_t *dst = (uint8_t *)psp_mem_ptr(buf_addr, total_bytes);
    uint8_t *cov = dst ? (uint8_t *)malloc((size_t)g.bw * (size_t)g.bh) : NULL;
    if (!cov) {
        psp_ret(SCE_KERNEL_ERROR_OK);
        return;
    }
    memset(cov, 0, (size_t)g.bw * (size_t)g.bh);
    mfont_raster(ch, 1, METRO_FONT_EM, &g, cov);
    {   /* the game tints this coverage dark on a light box: a little gamma keeps thin strokes from washing out */
        static uint8_t lut[256];
        if (!lut[255]) for (int i = 0; i < 256; i++) lut[i] = (uint8_t)(255.0f * powf((float)i / 255.0f, 0.75f) + 0.5f);
        for (int i = 0; i < g.bw * g.bh; i++) cov[i] = lut[cov[i]];
    }

    /* the game has already added bitmapLeft and taken bitmapTop off its baseline: (x0, y0) is the bitmap's top left */
    for (int gy = 0; gy < g.bh; gy++) {
        int32_t py = y0 + gy;
        if (py < 0 || (uint32_t)py >= buf_h) continue;
        uint8_t *line = dst + (uint32_t)py * bytes_per_ln;
        for (int gx = 0; gx < g.bw; gx++) {
            const uint8_t v = cov[gy * g.bw + gx];
            int32_t px = x0 + gx;
            if (!v || px < 0 || (uint32_t)px >= buf_w) continue;
            uint32_t ux = (uint32_t)px;
            switch (fmt) {
            case 0: /* PSP_FONT_PIXELFORMAT_4: even pixel in low nibble, odd in high nibble */
            case 1: { /* PSP_FONT_PIXELFORMAT_4_REV: even pixel in high nibble, odd in low nibble */
                if ((ux >> 1) >= bytes_per_ln) break;
                const int hi = (fmt == 0) == ((ux & 1u) != 0);
                const uint8_t n = (uint8_t)(v >> 4), old = hi ? (uint8_t)(line[ux >> 1] >> 4) : (uint8_t)(line[ux >> 1] & 15u);
                if (n > old) line[ux >> 1] = hi ? (uint8_t)((line[ux >> 1] & 0x0Fu) | (n << 4)) : (uint8_t)((line[ux >> 1] & 0xF0u) | n);
                break;
            }
            case 2: /* PSP_FONT_PIXELFORMAT_8 */
                if (ux < bytes_per_ln && v > line[ux]) line[ux] = v;
                break;
            case 3: /* PSP_FONT_PIXELFORMAT_24: white, coverage as the level */
                if (ux * 3u + 2u < bytes_per_ln) {
                    line[ux * 3u + 0u] = v;
                    line[ux * 3u + 1u] = v;
                    line[ux * 3u + 2u] = v;
                }
                break;
            case 4: /* PSP_FONT_PIXELFORMAT_32: white, coverage as alpha */
                if (ux * 4u + 3u < bytes_per_ln) {
                    line[ux * 4u + 0u] = 0xFFu;
                    line[ux * 4u + 1u] = 0xFFu;
                    line[ux * 4u + 2u] = 0xFFu;
                    if (v > line[ux * 4u + 3u]) line[ux * 4u + 3u] = v;
                }
                break;
            default:
                break;
            }
        }
    }
    free(cov);
    psp_mem_note_write(buf_addr, total_bytes);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

/* ---- sceVaudio ----------------------------------------------------------- */

static uint32_t g_vaudio_samples = 1024;

static void hle_VaudioChReserve(void) {
    if (av_trace()) psp_log("av: VaudioChReserve samples=%u freq=%u ch=%u\n", psp_arg(0), psp_arg(1), psp_arg(2));
    g_vaudio_samples = psp_arg(0) ? psp_arg(0) : 1024;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_VaudioChRelease(void) {
    psp_audio_channel_stop(8);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_VaudioOutputBlocking(void) {
    int vol = (int)psp_arg(0);
    uint32_t buf_addr = psp_arg(1);
    uint32_t n = g_vaudio_samples;
    const int16_t *buf = buf_addr ? (const int16_t *)psp_mem_ptr(buf_addr, n * 4) : NULL;
    if (av_trace()) {
        static uint32_t blocks;
        if (++blocks % 100 == 1)
            psp_log("vaudio[%llu]: block %u t=%.3f\n",
                    (unsigned long long)psp_display_vblanks(), blocks,
                    (double)psp_clock_us() / 1e6);
    }
    if (buf) psp_audio_output(8, vol, vol, buf, (int)n);
    const uint64_t play_us = (uint64_t)n * 1000000u / 44100u;
    psp_audio_wait(8, play_us);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

/* ---- sceAtrac3plus ------------------------------------------------------- */

#define MAX_ATRAC_IDS 8
#define AT3_FRAME_SAMPLES 2048

typedef struct {
    int      used;
    uint32_t buf;
    uint32_t buf_size;
    uint8_t *file;
    uint32_t file_size;
    uint32_t filled;
    uint32_t data_off;
    uint32_t data_size;
    uint32_t align;
    int      channels;
    uint32_t total_frames;
    uint32_t total_samples;
    uint32_t pos;
    int      loop_num;
    at3_dec *dec;
} djmax_atrac;

static djmax_atrac g_atrac[MAX_ATRAC_IDS];

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }

static void atrac_free(djmax_atrac *a) {
    at3_close(a->dec);
    free(a->file);
    memset(a, 0, sizeof *a);
}

static djmax_atrac *atrac_arg(void) {
    int id = (int)psp_arg(0);
    return (id >= 0 && id < MAX_ATRAC_IDS && g_atrac[id].used) ? &g_atrac[id] : NULL;
}

static void hle_AtracSetDataAndGetID(void) {
    uint32_t buf  = psp_arg(0);
    uint32_t size = psp_arg(1);
    if (av_trace()) {
        psp_log("av: AtracSetDataAndGetID buf=0x%08X size=%u\n", buf, size);
        av_hexdump("atrac hdr", buf, 64);
    }
    const uint8_t *src = size >= 12 ? (const uint8_t *)psp_mem_ptr(buf, size) : NULL;
    if (!src || memcmp(src, "RIFF", 4) || memcmp(src + 8, "WAVE", 4)) {
        psp_ret(0x80630006u);
        return;
    }
    for (int i = 0; i < MAX_ATRAC_IDS; i++) {
        if (g_atrac[i].used) continue;
        djmax_atrac *a = &g_atrac[i];
        memset(a, 0, sizeof *a);
        a->file_size = le32(src + 4) + 8;
        a->channels = 2;
        a->align = 0;
        uint32_t rate = 44100, tag = 0;
        const uint8_t *extra = NULL; int extra_n = 0;
        uint32_t p = 12;
        while (p + 8 <= size) {
            uint32_t csz = le32(src + p + 4);
            const uint8_t *c = src + p + 8;
            if (!memcmp(src + p, "fmt ", 4) && p + 8 + 18 <= size) {
                tag = le16(c); a->channels = (int)le16(c + 2); rate = le32(c + 4);
                a->align = le16(c + 12);
                if (csz >= 18 && le16(c + 16) && p + 8 + 18 + le16(c + 16) <= size) {
                    extra = c + 18; extra_n = (int)le16(c + 16);
                }
            } else if (!memcmp(src + p, "fact", 4) && csz >= 4) {
                a->total_samples = le32(c);
            } else if (!memcmp(src + p, "data", 4)) {
                a->data_off = p + 8;
                a->data_size = csz;
                break;
            }
            p += 8 + csz + (csz & 1);
        }
        if (!a->data_off || !a->align) { psp_ret(0x80630006u); return; }
        if (a->data_off + a->data_size > a->file_size) a->data_size = a->file_size - a->data_off;
        a->total_frames = a->data_size / a->align;
        if (!a->total_samples) a->total_samples = a->total_frames * AT3_FRAME_SAMPLES;
        a->file = malloc(a->file_size);
        if (!a->file) { psp_ret(0x80630006u); return; }
        a->filled = size < a->file_size ? size : a->file_size;
        memcpy(a->file, src, a->filled);
        a->dec = at3_open(tag != 0x270, a->channels, (int)rate, (int)a->align, extra, extra_n);
        if (!a->dec) {
            psp_log("emotionalsense-metro: cannot open ATRAC decoder (tag 0x%X)\n", tag);
            atrac_free(a);
            psp_ret(0x80630006u);
            return;
        }
        a->used = 1;
        a->buf = buf;
        a->buf_size = size;
        if (av_trace())
            psp_log("av: atrac id=%d file=%u data_off=%u frames=%u align=%u ch=%d samples=%u\n",
                    i, a->file_size, a->data_off, a->total_frames, a->align, a->channels, a->total_samples);
        psp_ret((uint32_t)i);
        return;
    }
    psp_ret(0x80630003u);
}

static void hle_AtracReleaseAtracID(void) {
    int id = (int)psp_arg(0);
    if (id >= 0 && id < MAX_ATRAC_IDS && g_atrac[id].used) atrac_free(&g_atrac[id]);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static uint32_t atrac_ready_frames(const djmax_atrac *a) {
    if (a->filled <= a->data_off) return 0;
    uint32_t have = (a->filled - a->data_off) / a->align;
    if (have > a->total_frames) have = a->total_frames;
    return have > a->pos ? have - a->pos : 0;
}

static void hle_AtracDecodeData(void) {
    djmax_atrac *a = atrac_arg();
    uint32_t out_samples = psp_arg(1);
    uint32_t out_n       = psp_arg(2);
    uint32_t out_end     = psp_arg(3);
    uint32_t out_remain  = psp_arg(4);
    if (!a) { psp_ret(0x80630003u); return; }

    int n = 0, end = 0;
    int16_t *dst = (int16_t *)psp_mem_ptr(out_samples, AT3_FRAME_SAMPLES * 2u * (uint32_t)a->channels);
    if (a->pos >= a->total_frames) {
        end = 1;
    } else if (atrac_ready_frames(a) > 0 && dst) {
        const uint8_t *blk = a->file + a->data_off + (size_t)a->pos * a->align;
        n = at3_decode(a->dec, blk, (int)a->align, dst, AT3_FRAME_SAMPLES);
        a->pos++;
        if (a->pos >= a->total_frames) end = 1;
    }
    if (dst && n < AT3_FRAME_SAMPLES)
        memset(dst + (size_t)n * a->channels, 0, (size_t)(AT3_FRAME_SAMPLES - n) * a->channels * 2);
    if (dst) psp_mem_note_write(out_samples, AT3_FRAME_SAMPLES * 2u * (uint32_t)a->channels);
    if (av_trace()) {
        static int cnt;
        if (cnt++ < 20 || end) psp_log("av: atrac Decode id=%u pos=%u/%u n=%d end=%d ready=%u\n",
                                       psp_arg(0), a->pos, a->total_frames, n, end, atrac_ready_frames(a));
    }
    if (out_n)      psp_write32(out_n, (uint32_t)n);
    if (out_end)    psp_write32(out_end, (uint32_t)end);
    if (out_remain) psp_write32(out_remain, a->filled >= a->file_size ? (uint32_t)-1 : atrac_ready_frames(a));
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_AtracGetRemainFrame(void) {
    djmax_atrac *a = atrac_arg();
    uint32_t out_remain = psp_arg(1);
    if (out_remain) psp_write32(out_remain, !a || a->filled >= a->file_size
                                            ? (uint32_t)-1 : atrac_ready_frames(a));
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_AtracGetSecondBufferInfo(void) {
    if (psp_arg(1)) psp_write32(psp_arg(1), 0);
    if (psp_arg(2)) psp_write32(psp_arg(2), 0);
    psp_ret(0x80630022u);
}

static void hle_AtracGetStreamDataInfo(void) {
    djmax_atrac *a = atrac_arg();
    uint32_t p_ptr  = psp_arg(1);
    uint32_t p_byts = psp_arg(2);
    uint32_t p_ofs  = psp_arg(3);
    uint32_t writable = 0, ofs = 0, buf = 0;
    if (a) {
        buf = a->buf;
        ofs = a->filled;
        writable = a->file_size - a->filled;
        if (writable > a->buf_size) writable = a->buf_size;
    }
    if (av_trace()) psp_log("av: atrac GetStreamDataInfo id=%u -> ptr=0x%08X writable=%u ofs=%u\n", psp_arg(0), buf, writable, ofs);
    if (p_ptr)  psp_write32(p_ptr, buf);
    if (p_byts) psp_write32(p_byts, writable);
    if (p_ofs)  psp_write32(p_ofs, ofs);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_AtracAddStreamData(void) {
    djmax_atrac *a = atrac_arg();
    uint32_t n = psp_arg(1);
    if (!a) { psp_ret(0x80630003u); return; }
    if (av_trace()) psp_log("av: atrac AddStreamData id=%u n=%u filled=%u/%u\n", psp_arg(0), n, a->filled, a->file_size);
    if (n > a->file_size - a->filled) n = a->file_size - a->filled;
    if (n > a->buf_size) n = a->buf_size;
    const uint8_t *src = n ? (const uint8_t *)psp_mem_ptr(a->buf, n) : NULL;
    if (src) { memcpy(a->file + a->filled, src, n); a->filled += n; }
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_AtracGetChannel(void) {
    djmax_atrac *a = atrac_arg();
    if (psp_arg(1)) psp_write32(psp_arg(1), a ? (uint32_t)a->channels : 2);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_AtracGetMaxSample(void) {
    if (psp_arg(1)) psp_write32(psp_arg(1), AT3_FRAME_SAMPLES);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_AtracGetNextSample(void) {
    djmax_atrac *a = atrac_arg();
    if (psp_arg(1)) psp_write32(psp_arg(1), a && a->pos < a->total_frames ? AT3_FRAME_SAMPLES : 0);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_AtracGetSoundSample(void) {
    djmax_atrac *a = atrac_arg();
    if (psp_arg(1)) psp_write32(psp_arg(1), a ? a->total_samples : 0);
    if (psp_arg(2)) psp_write32(psp_arg(2), (uint32_t)-1);
    if (psp_arg(3)) psp_write32(psp_arg(3), (uint32_t)-1);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_AtracGetNextDecodePosition(void) {
    djmax_atrac *a = atrac_arg();
    if (a && a->pos >= a->total_frames) { psp_ret(0x80630024u); return; }
    if (psp_arg(1)) psp_write32(psp_arg(1), a ? a->pos * AT3_FRAME_SAMPLES : 0);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_AtracSetLoopNum(void) {
    djmax_atrac *a = atrac_arg();
    if (a) a->loop_num = (int)psp_arg(1);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_AtracResetPlayPosition(void) {
    djmax_atrac *a = atrac_arg();
    if (a) {
        uint32_t f = psp_arg(1) / AT3_FRAME_SAMPLES;
        a->pos = f > a->total_frames ? a->total_frames : f;
        uint32_t need = a->data_off + a->pos * a->align;
        if (need > a->filled) a->filled = need;
    }
    psp_ret(SCE_KERNEL_ERROR_OK);
}

/* ---- sceMpeg ------------------------------------------------------------- */

#define SCE_MPEG_ERROR_NO_DATA 0x80618001u
#define PS_PKT      2048u
#define AT3_AU_HDR  8u
#define AT3_BLOCK   744u

typedef struct { uint8_t *d; size_t head, len, cap; uint64_t pushed; } fifo;

static void fifo_push(fifo *f, const uint8_t *p, size_t n) {
    if (f->head && f->head + f->len + n > f->cap) {
        memmove(f->d, f->d + f->head, f->len);
        f->head = 0;
    }
    if (f->head + f->len + n > f->cap) {
        size_t nc = f->cap ? f->cap : 65536;
        while (nc < f->head + f->len + n) nc *= 2;
        uint8_t *nd = realloc(f->d, nc);
        if (!nd) return;
        f->d = nd; f->cap = nc;
    }
    memcpy(f->d + f->head + f->len, p, n);
    f->len += n;
    f->pushed += n;
}
static uint8_t *fifo_ptr(fifo *f) { return f->d + f->head; }
static void fifo_pop(fifo *f, size_t n) { f->head += n; f->len -= n; if (!f->len) f->head = 0; }
static void fifo_clear(fifo *f) { f->head = f->len = 0; }

typedef struct { uint64_t off, pts, dts; } ts_ent;
#define TS_MAX 256
typedef struct { ts_ent e[TS_MAX]; int n; } ts_list;

static void ts_add(ts_list *t, uint64_t off, uint64_t pts, uint64_t dts) {
    if (t->n == TS_MAX) { memmove(t->e, t->e + 1, (TS_MAX - 1) * sizeof t->e[0]); t->n--; }
    t->e[t->n++] = (ts_ent){ off, pts, dts };
}
static void ts_take(ts_list *t, uint64_t off, uint64_t *pts, uint64_t *dts) {
    int k = -1;
    for (int i = 0; i < t->n; i++) if (t->e[i].off <= off) k = i;
    if (k < 0) return;
    *pts = t->e[k].pts; *dts = t->e[k].dts;
    memmove(t->e, t->e + k, (size_t)(t->n - k) * sizeof t->e[0]);
    t->n -= k;
}

typedef struct { uint64_t pts, dts, count; int valid; } ts_interp;
static ts_interp g_vts_i, g_ats_i;

static uint64_t ts_interp_next(ts_interp *s, uint64_t pts, uint64_t dts,
                               uint64_t num, uint64_t den, uint64_t *out_dts) {
    if (!s->valid || s->pts != pts) {
        s->pts = pts; s->dts = dts; s->count = 0; s->valid = 1;
    } else {
        s->count++;
    }
    *out_dts = s->dts + s->count * num / den;
    return s->pts + s->count * num / den;
}

static uint32_t g_rb_addr, g_rb_data, g_rb_cb, g_rb_cb_arg;
static int32_t  g_rb_total_pkts, g_rb_wp;
static int      g_rb_eof;
static fifo     g_vid, g_aud;
static ts_list  g_vts, g_ats;
static uint64_t g_stream_size;
static uint64_t g_raw_demuxed;
static uint8_t  g_sig[PS_PKT];
static int      g_sig_have;
static uint64_t g_vid_consumed, g_aud_consumed;
static int      g_have_vid_stream, g_have_aud_stream;
static int      g_atrac_read;
static int      g_aus_no_audio;

static uint8_t  g_afr[AT3_AU_HDR + AT3_BLOCK];
static int      g_afr_valid;

/* P3: the opening movie's ATRAC3+ audio is prefetched straight from movie/1.pmf into a host FIFO, independently of
 * the guest's 1 MiB video+audio ringbuffer. The guest still reads and demuxes the file exactly as before (EOF and
 * title timing unchanged); its audio payload is only counted as held, while GetAtracAu is served from this FIFO. */
static fifo      g_pf_aud;
static ts_list   g_pf_ats;
static ts_interp g_pf_ats_i;
static uint64_t  g_pf_aud_consumed;
static int       g_pf_skip_guest, g_pf_skip_pf;
static int       g_pf_active, g_pf_started, g_pf_done, g_pf_stop;
static pthread_mutex_t g_pf_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_pf_cv = PTHREAD_COND_INITIALIZER;
static pthread_t g_pf_thread;
static char      g_pf_path[1024];
static void pf_stop(void);
static void pf_try_start(void);
static uint8_t *g_au_buf; static size_t g_au_len, g_au_cap;
static int      g_au_valid;

unsigned long long metro_mpeg_frames;   /* video frames converted for the screen (the shell reports how many of the opening were shown) */
static avc_dec *g_avc;
static pthread_mutex_t g_avc_m = PTHREAD_MUTEX_INITIALIZER;
static at3_dec *g_mpeg_at3;

static uint32_t read_be32(uint32_t addr) {
    return ((uint32_t)psp_read8(addr + 0) << 24) | ((uint32_t)psp_read8(addr + 1) << 16) |
           ((uint32_t)psp_read8(addr + 2) <<  8) | ((uint32_t)psp_read8(addr + 3) <<  0);
}

static uint64_t pes_ts(const uint8_t *b) {
    return ((uint64_t)((b[0] >> 1) & 7) << 30) | ((uint64_t)b[1] << 22) |
           ((uint64_t)(b[2] >> 1) << 15) | ((uint64_t)b[3] << 7) | (b[4] >> 1);
}

static void mpeg_reset_streams(void) {
    pf_stop();
    fifo_clear(&g_vid); fifo_clear(&g_aud);
    g_vts.n = g_ats.n = 0;
    g_vts_i.valid = g_ats_i.valid = 0;
    g_vid.pushed = g_aud.pushed = 0;
    g_vid_consumed = g_aud_consumed = 0;
    g_afr_valid = g_au_valid = 0;
    g_aus_no_audio = 0;
    g_rb_eof = 0;
    g_stream_size = 0;
    g_raw_demuxed = 0;
    g_sig_have = 0;
    g_demux_trace_count = 0;
    pthread_mutex_lock(&g_avc_m);
    if (g_avc) avc_flush(g_avc);
    pthread_mutex_unlock(&g_avc_m);
}

static void demux_pack(const uint8_t *p) {
    if (memcmp(p, "\x00\x00\x01\xba", 4)) return;
    size_t o = 14 + (p[13] & 7);
    while (o + 6 <= PS_PKT && !p[o] && !p[o + 1] && p[o + 2] == 1) {
        uint8_t sid = p[o + 3];
        size_t ln = ((size_t)p[o + 4] << 8) | p[o + 5];
        size_t end = o + 6 + ln;
        if (!ln || end > PS_PKT) end = PS_PKT;
        if (sid == 0xE0 || sid == 0xBD) {
            const uint8_t *b = p + o + 6;
            size_t blen = end - (o + 6);
            if (blen >= 3 && 3 + (size_t)b[2] <= blen) {
                size_t hl = b[2];
                uint64_t pts = 0, dts = 0; int has = 0;
                if ((b[1] & 0x80) && hl >= 5) { pts = dts = pes_ts(b + 3); has = 1; }
                if ((b[1] & 0xC0) == 0xC0 && hl >= 10) dts = pes_ts(b + 8);
                const uint8_t *pay = b + 3 + hl;
                size_t plen = blen - 3 - hl;
                if (mpeg_trace() && g_demux_trace_count++ < 80)
                    psp_log("mpeg[%llu]: pack sid=0x%02X ln=%zu hl=%zu plen=%zu has=%d pts=%llu vidpush=%llu audpush=%llu\n",
                            (unsigned long long)psp_display_vblanks(), sid, ln, hl, plen, has,
                            (unsigned long long)pts, (unsigned long long)g_vid.pushed,
                            (unsigned long long)g_aud.pushed);
                if (sid == 0xBD) {
                    if (plen > 4) { pay += 4; plen -= 4; } else plen = 0;
                    if (plen && g_have_aud_stream) {
                        if (has) ts_add(&g_ats, g_aud.pushed, pts, dts);
                        fifo_push(&g_aud, pay, plen);
                    }
                } else {
                    if (has) ts_add(&g_vts, g_vid.pushed, pts, dts);
                    if (plen) fifo_push(&g_vid, pay, plen);
                }
            }
        }
        o = end;
    }
}


/* ---- P3: opening movie audio prefetch -------------------------------------------------------------- */
static void pf_demux_pack(const uint8_t *p) {
    if (memcmp(p, "\x00\x00\x01\xba", 4)) return;
    size_t o = 14 + (p[13] & 7);
    while (o + 6 <= PS_PKT && !p[o] && !p[o + 1] && p[o + 2] == 1) {
        uint8_t sid = p[o + 3];
        size_t ln = ((size_t)p[o + 4] << 8) | p[o + 5];
        size_t end = o + 6 + ln;
        if (!ln || end > PS_PKT) end = PS_PKT;
        if (sid == 0xBD) {
            const uint8_t *b = p + o + 6;
            size_t blen = end - (o + 6);
            if (blen >= 3 && 3 + (size_t)b[2] <= blen) {
                size_t hl = b[2];
                uint64_t pts = 0, dts = 0; int has = 0;
                if ((b[1] & 0x80) && hl >= 5) { pts = dts = pes_ts(b + 3); has = 1; }
                if ((b[1] & 0xC0) == 0xC0 && hl >= 10) dts = pes_ts(b + 8);
                const uint8_t *pay = b + 3 + hl;
                size_t plen = blen - 3 - hl;
                if (plen > 4) { pay += 4; plen -= 4; } else plen = 0;
                if (plen) {
                    pthread_mutex_lock(&g_pf_m);
                    if (has) ts_add(&g_pf_ats, g_pf_aud.pushed, pts, dts);
                    fifo_push(&g_pf_aud, pay, plen);
                    pthread_cond_broadcast(&g_pf_cv);
                    pthread_mutex_unlock(&g_pf_m);
                }
            }
        }
        o = end;
    }
}

static void *pf_thread(void *arg) {
    (void)arg;
    FILE *f = fopen(g_pf_path, "rb");
    if (!f) goto done;
    if (fseek(f, 2048, SEEK_SET) != 0) { fclose(f); goto done; }
    uint8_t *buf = (uint8_t *)malloc(PS_PKT);
    if (!buf) { fclose(f); goto done; }
    while (!g_pf_stop && fread(buf, 1, PS_PKT, f) == PS_PKT) pf_demux_pack(buf);
    free(buf);
    fclose(f);
done:
    pthread_mutex_lock(&g_pf_m);
    g_pf_done = 1;
    pthread_cond_broadcast(&g_pf_cv);
    pthread_mutex_unlock(&g_pf_m);
    return NULL;
}

static void pf_stop(void) {
    int was = g_pf_active;
    if (was) {
        g_pf_stop = 1;
        pthread_mutex_lock(&g_pf_m);
        pthread_cond_broadcast(&g_pf_cv);
        pthread_mutex_unlock(&g_pf_m);
        pthread_join(g_pf_thread, NULL);
    }
    g_pf_active = g_pf_started = g_pf_stop = g_pf_done = 0;
    pthread_mutex_lock(&g_pf_m);
    fifo_clear(&g_pf_aud);
    g_pf_aud.pushed = 0;
    g_pf_ats.n = 0; g_pf_ats_i.valid = 0;
    g_pf_aud_consumed = 0;
    g_pf_skip_guest = g_pf_skip_pf = 0;
    pthread_mutex_unlock(&g_pf_m);
}

static void pf_try_start(void) {
    if (g_pf_started) return;
    g_pf_started = 1;
    if (!g_stream_size) return;
    char path[1024];
    if (!psp_io_host_path("disc0:/PSP_GAME/USRDIR/movie/1.pmf", path, sizeof path)) return;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fclose(f);
    if (sz <= 0 || (uint64_t)sz != g_stream_size + 2048ull) return;   /* only the opening movie, not a BGA stream */
    snprintf(g_pf_path, sizeof g_pf_path, "%s", path);
    g_pf_done = 0; g_pf_stop = 0;
    if (pthread_create(&g_pf_thread, NULL, pf_thread, NULL) != 0) return;
    g_pf_active = 1;
    psp_log("mpeg: P3 audio prefetch: %s (%ld bytes)\n", path, sz);
}

#define ES_MPEG_DROP_AFTER_AUS 30

static int32_t rb_free_pkts(void) {
    if (g_rb_eof && g_vid.len == 0 && !g_au_valid)
        return g_rb_total_pkts;
    size_t held = g_vid.len + g_aud.len + g_au_len * (size_t)g_au_valid;
    if (held > 1024 * 1024 && g_aud.len && !g_atrac_read && g_aus_no_audio >= ES_MPEG_DROP_AFTER_AUS) {
        size_t drop = g_aud.len / 2;
        fifo_pop(&g_aud, drop);
        g_aud_consumed += drop;
        held = g_vid.len + g_aud.len + g_au_len * (size_t)g_au_valid;
    }
    if (held > 1024 * 1024) return 0;
    int32_t used = (int32_t)(held / PS_PKT);
    int32_t fr = g_rb_total_pkts - used;
    if (fr < 0) fr = 0;
    return fr;
}

/* TRACE_MPEG: one line each time the result of a call changes (the frame where the video ends, a Put that returns 0, ...) */
static void mpeg_edge(int slot, const char *what, int32_t code) {
    static int32_t last[8] = {0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff};
    if (!mpeg_trace() || last[slot] == code) return;
    last[slot] = code;
    psp_log("mpeg[%llu]: %s -> %d (vid fifo %zu, raw %llu/%llu, eof %d)\n", (unsigned long long)psp_display_vblanks(), what, code, g_vid.len,
            (unsigned long long)g_raw_demuxed, (unsigned long long)g_stream_size, g_rb_eof);
}

/* TRACE_MPEG: calls per second of the Mpeg API (put, avc au, avc decode, csc, atrac au), one line per 60 vblanks */
static void mpeg_count(int slot) {
    static unsigned c[6]; static uint64_t last; static uint32_t who[6], ra[6];
    if (!mpeg_trace()) return;
    c[slot]++; who[slot] = psp_threadman_current_uid(); ra[slot] = psp_cpu.r[PSP_REG_RA];
    uint64_t vb = psp_display_vblanks();
    if (vb / 60 == last) return;
    last = vb / 60;
    psp_log("mpegrate[%llu]: put=%u avcau=%u decode=%u csc=%u atracau=%u mpeg(g_vid %zu, raw %llu/%llu) put:t%x ra%x avcau:t%x ra%x decode:t%x ra%x\n", (unsigned long long)vb, c[0], c[1], c[2], c[3], c[4], g_vid.len,
            (unsigned long long)g_raw_demuxed, (unsigned long long)g_stream_size, who[0], ra[0], who[1], ra[1], who[2], ra[2]);
    for (int i = 0; i < 6; i++) c[i] = 0;
}

static void rb_sync_struct(void) {
    if (!g_rb_addr) return;
    psp_write32(g_rb_addr + 12, (uint32_t)rb_free_pkts());
}

static void hle_MpegQueryStreamOffset(void) {
    uint32_t buf     = psp_arg(1);
    uint32_t out_ofs = psp_arg(2);
    if (av_trace()) av_hexdump("mpeg hdr", buf, 64);
    uint32_t ofs     = buf ? read_be32(buf + 0x08) : 0x800u;
    if (ofs == 0) ofs = 0x800u;
    if (out_ofs) psp_write32(out_ofs, ofs);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegQueryStreamSize(void) {
    uint32_t buf      = psp_arg(0);
    uint32_t out_size = psp_arg(1);
    uint32_t sz       = buf ? read_be32(buf + 0x0C) : 0;
    if (sz != g_stream_size) {
        g_stream_size = sz;
        g_sig_have = 0;
    }
    if (mpeg_trace()) psp_log("mpeg[%llu]: QueryStreamSize %u\n",
                              (unsigned long long)psp_display_vblanks(), sz);
    if (out_size) psp_write32(out_size, sz);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegQueryMemSize(void) { psp_ret(0x10000u); }

static void hle_MpegRingbufferQueryMemSize(void) {
    int32_t pkts = (int32_t)psp_arg(0);
    if (pkts < 1) pkts = 1;
    psp_ret((uint32_t)(pkts * (2048 + 104)));
}

static void hle_MpegRingbufferConstruct(void) {
    uint32_t rb   = psp_arg(0);
    int32_t  pkts = (int32_t)psp_arg(1);
    uint32_t data = psp_arg(2);
    uint32_t cb   = psp_arg(4);
    uint32_t arg  = psp_arg(5);
    if (av_trace()) psp_log("av: MpegRingbufferConstruct pkts=%d data=0x%08X size=%u cb=0x%08X\n",
                            pkts, data, psp_arg(3), cb);

    g_rb_addr       = rb;
    g_rb_total_pkts = pkts > 0 ? pkts : 512;
    g_rb_wp         = 0;
    g_rb_data       = data;
    g_rb_cb         = cb;
    g_rb_cb_arg     = arg;
    mpeg_reset_streams();
    if (rb) {
        psp_write32(rb +  0, (uint32_t)g_rb_total_pkts);
        psp_write32(rb +  4, 0);
        psp_write32(rb +  8, 0);
        psp_write32(rb + 12, (uint32_t)g_rb_total_pkts);
        psp_write32(rb + 16, 2048);
        psp_write32(rb + 20, data);
        psp_write32(rb + 24, cb);
        psp_write32(rb + 28, arg);
        psp_write32(rb + 32, data + (uint32_t)g_rb_total_pkts * 2048u);
        psp_write32(rb + 36, 0);
        psp_write32(rb + 40, 0);
    }
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegRingbufferDestruct(void) {
    mpeg_edge(5, "RingbufferDestruct", 1);
    mpeg_reset_streams();
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegRingbufferAvailableSize(void) {
    psp_ret((uint32_t)rb_free_pkts());
}

static void hle_MpegRingbufferPut(void) {
    mpeg_count(0);
    pf_try_start();
    int32_t want = (int32_t)psp_arg(1);
    int32_t avail = (int32_t)psp_arg(2);
    int32_t free_pkts = rb_free_pkts();
    if (avail < want)      want = avail;
    if (free_pkts < want)  want = free_pkts;
    if (want <= 0 || !g_rb_cb) { mpeg_edge(0, "RingbufferPut none", 0); psp_ret(0); return; }

    int32_t total = 0;
    while (want > 0) {
        int32_t chunk = want;
        if (chunk > g_rb_total_pkts - g_rb_wp) chunk = g_rb_total_pkts - g_rb_wp;
        uint32_t ptr = g_rb_data + (uint32_t)g_rb_wp * PS_PKT;

        psp_cpu_state saved = psp_cpu;
        psp_cpu.r[PSP_REG_A0] = ptr;
        psp_cpu.r[PSP_REG_A1] = (uint32_t)chunk;
        psp_cpu.r[PSP_REG_A2] = g_rb_cb_arg;
        psp_cpu.r[PSP_REG_RA] = 0;
        psp_call_from_host(g_rb_cb);
        int32_t added = (int32_t)psp_cpu.r[PSP_REG_V0];
        psp_cpu = saved;

        if (added < 0) { g_rb_eof = 1; break; }
        if (added == 0) break;
        if (added > chunk) added = chunk;
        for (int32_t i = 0; i < added; i++) {
            const uint8_t *pk = (const uint8_t *)psp_mem_ptr(ptr + (uint32_t)i * PS_PKT, PS_PKT);
            if (g_stream_size && g_raw_demuxed >= g_stream_size) {
                if (g_stream_size <= 256 * 1024 && pk && g_sig_have && !memcmp(pk, g_sig, PS_PKT))
                    g_raw_demuxed = 0;
                else
                    continue;
            }
            if (pk && g_raw_demuxed == 0) {
                memcpy(g_sig, pk, PS_PKT);
                g_sig_have = 1;
            }
            if (pk) demux_pack(pk);
            g_raw_demuxed += PS_PKT;
        }
        total += added;
        g_rb_wp = (g_rb_wp + added) % g_rb_total_pkts;
        want -= added;
    }
    if (g_rb_addr) {
        psp_write32(g_rb_addr + 8, psp_read32(g_rb_addr + 8) + (uint32_t)total);
        rb_sync_struct();
    }
    mpeg_edge(0, "RingbufferPut", total > 0);
    mpeg_edge(1, "ringbuffer eof", g_rb_eof);
    psp_ret((uint32_t)total);
}

/* The song's title card is on screen while the chart and the video load; on the PSP the UMD took a while, here it is one
 * frame. The load is held at the video's creation until the card has been up for CARD_MS of real time (the vblank count
 * stands still during the load, and a guest delay returns early). */
#define CARD_MS 2000
static _Atomic uint64_t g_card_from;   /* last time the host saw the game outside MainGame: the card goes up right after */

static uint64_t card_now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

void metro_card_tick(void) {
    if (psp_read32(METRO_SCENE_WORD) != METRO_SCENE_MAINGAME) g_card_from = card_now_us();
}

static void card_hold(void) {
    static int ms = -1;
    if (ms < 0) {
        const char *e = getenv("EMOTIONALSENSE_METRO_CARD_MS");   /* 0 for the scripted routes, timed from the song's start */
        ms = e ? atoi(e) : CARD_MS;
        if (ms < 0) ms = 0;
    }
    if (psp_read32(METRO_SCENE_WORD) != METRO_SCENE_MAINGAME || metro_calibrate_active()) return;
    const uint64_t up = card_now_us() - g_card_from, want = (uint64_t)ms * 1000u;
    if (up >= want) return;
    psp_log("title card: held %llu ms more\n", (unsigned long long)((want - up) / 1000u));
    psp_threadman_sleep_real(want - up);
}

static void hle_MpegCreate(void) {
    card_hold();
    uint32_t mpeg = psp_arg(0);
    uint32_t data = psp_arg(1);
    if (mpeg) psp_write32(mpeg, data ? data : mpeg);
    mpeg_reset_streams();
    g_have_vid_stream = g_have_aud_stream = 0;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegDelete(void) {
    mpeg_edge(4, "MpegDelete", 1);
    mpeg_reset_streams();
    g_have_vid_stream = g_have_aud_stream = 0;
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegRegistStream(void) {
    uint32_t type = psp_arg(1);
    if (type == 0) {
        g_raw_demuxed = 0;
        g_sig_have = 0;
        g_have_vid_stream = 1;
    }
    if (type == 1) g_have_aud_stream = 1;
    psp_ret(type + 1u);
}

static void hle_MpegMallocAvcEsBuf(void) { psp_ret(1u); }

static void hle_MpegQueryAtracEsSize(void) {
    uint32_t out_es  = psp_arg(1);
    uint32_t out_pcm = psp_arg(2);
    if (out_es)  psp_write32(out_es, 2112u);
    if (out_pcm) psp_write32(out_pcm, 8192u);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void au_write(uint32_t au, uint64_t pts, uint64_t dts, uint32_t es_size) {
    if (!au) return;
    psp_write32(au +  0, (uint32_t)(pts >> 32));
    psp_write32(au +  4, (uint32_t)pts);
    psp_write32(au +  8, (uint32_t)(dts >> 32));
    psp_write32(au + 12, (uint32_t)dts);
    psp_write32(au + 16, 0);
    psp_write32(au + 20, es_size);
}

static void hle_MpegInitAu(void) {
    au_write(psp_arg(2), (uint64_t)-1, (uint64_t)-1, 0);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static long find_aud(const uint8_t *d, size_t n, size_t from) {
    for (size_t i = from; i + 4 < n; i++) {
        if (d[i] == 0 && d[i + 1] == 0) {
            if (d[i + 2] == 1 && (d[i + 3] & 0x1f) == 9) return (long)i;
            if (d[i + 2] == 0 && d[i + 3] == 1 && i + 4 < n && (d[i + 4] & 0x1f) == 9) return (long)i;
        }
    }
    return -1;
}

static long find_nal_prefix(const uint8_t *d, size_t n, size_t from, uint8_t *out_type) {
    for (size_t i = from; i + 3 < n; i++) {
        if (d[i] == 0 && d[i + 1] == 0) {
            if (d[i + 2] == 1) {
                if (out_type) *out_type = d[i + 3] & 0x1f;
                return (long)i;
            }
            if (d[i + 2] == 0 && i + 4 < n && d[i + 3] == 1) {
                if (out_type) *out_type = d[i + 4] & 0x1f;
                return (long)i;
            }
        }
    }
    return -1;
}

static void hle_MpegGetAvcAu(void) {
    mpeg_count(1);
    uint32_t au       = psp_arg(2);
    uint32_t out_attr = psp_arg(3);
    if (out_attr) psp_write32(out_attr, 0);

    uint8_t *d = fifo_ptr(&g_vid);
    size_t n = g_vid.len;
    if (n == 0) { mpeg_edge(2, "GetAvcAu empty", 1); psp_ret(SCE_MPEG_ERROR_NO_DATA); return; }

    long s = find_aud(d, n, 0);
    if (s < 0) {
        uint8_t t = 0;
        s = find_nal_prefix(d, n, 0, &t);
    }
    if (s < 0) { psp_ret(SCE_MPEG_ERROR_NO_DATA); return; }
    if (s > 0) {
        fifo_pop(&g_vid, (size_t)s);
        g_vid_consumed += (uint64_t)s;
        d = fifo_ptr(&g_vid);
        n = g_vid.len;
    }

    long e = find_aud(d, n, 4);
    if (e < 0 && g_vts.n >= 2 && g_vts.e[1].off > g_vid_consumed) {
        size_t pes_next = (size_t)(g_vts.e[1].off - g_vid_consumed);
        if (pes_next <= n) e = (long)pes_next;
    }
    if (e < 0) {
        for (size_t i = 4; i + 4 < n; i++) {
            uint8_t t = 0;
            long pos = find_nal_prefix(d, n, i, &t);
            if (pos < 0) break;
            if (t == 9 || t == 7) { e = pos; break; }
            i = (size_t)pos + 3;
        }
    }

    size_t len;
    if (e >= 0) len = (size_t)e;
    else if (g_rb_eof && n) len = n;
    else if (g_stream_size && g_raw_demuxed >= g_stream_size && n) len = n;
    else if (n >= 16384 || rb_free_pkts() == 0) len = n;
    else { psp_ret(SCE_MPEG_ERROR_NO_DATA); return; }

    if (len > g_au_cap) {
        uint8_t *nb = realloc(g_au_buf, len);
        if (!nb) { psp_ret(SCE_MPEG_ERROR_NO_DATA); return; }
        g_au_buf = nb; g_au_cap = len;
    }
    memcpy(g_au_buf, d, len);
    g_au_len = len; g_au_valid = 1;
    uint64_t pts = 0, dts = 0, out_dts = 0;
    ts_take(&g_vts, g_vid_consumed, &pts, &dts);
    uint64_t vpts = ts_interp_next(&g_vts_i, pts, dts, 3003, 1, &out_dts);
    fifo_pop(&g_vid, len);
    g_vid_consumed += len;
    if (!g_atrac_read) g_aus_no_audio++;
    rb_sync_struct();
    au_write(au, vpts, out_dts, (uint32_t)len);
    mpeg_edge(2, "GetAvcAu ok", 0);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegGetAtracAu(void) {
    mpeg_count(4);
    uint32_t au       = psp_arg(2);
    uint32_t out_attr = psp_arg(3);
    if (out_attr) psp_write32(out_attr, 0);
    g_atrac_read = 1;
    if (g_pf_active) {
        /* Drop guest AUs already served from the prefetch FIFO. */
        while (g_pf_skip_guest > 0) {
            uint8_t *d = g_aud.len >= 2 ? fifo_ptr(&g_aud) : NULL;
            while (d && !(d[0] == 0x0F && d[1] == 0xD0)) {
                fifo_pop(&g_aud, 1); g_aud_consumed++;
                d = g_aud.len >= 2 ? fifo_ptr(&g_aud) : NULL;
            }
            if (g_aud.len < AT3_AU_HDR + AT3_BLOCK || !d) break;
            fifo_pop(&g_aud, AT3_AU_HDR + AT3_BLOCK);
            g_aud_consumed += AT3_AU_HDR + AT3_BLOCK;
            g_pf_skip_guest--;
        }
        /* A guest AU already in its FIFO: serve it normally below, and discard its prefetched twin. */
        uint8_t *gd = g_aud.len >= 2 ? fifo_ptr(&g_aud) : NULL;
        while (gd && !(gd[0] == 0x0F && gd[1] == 0xD0)) {
            fifo_pop(&g_aud, 1); g_aud_consumed++;
            gd = g_aud.len >= 2 ? fifo_ptr(&g_aud) : NULL;
        }
        if (g_aud.len >= AT3_AU_HDR + AT3_BLOCK && gd) {
            pthread_mutex_lock(&g_pf_m);
            int dropped = 0;
            while (!dropped && g_pf_aud.len >= 2) {
                uint8_t *pd = fifo_ptr(&g_pf_aud);
                if (!(pd[0] == 0x0F && pd[1] == 0xD0)) { fifo_pop(&g_pf_aud, 1); g_pf_aud_consumed++; continue; }
                if (g_pf_aud.len >= AT3_AU_HDR + AT3_BLOCK) {
                    fifo_pop(&g_pf_aud, AT3_AU_HDR + AT3_BLOCK);
                    g_pf_aud_consumed += AT3_AU_HDR + AT3_BLOCK;
                    dropped = 1;
                } else break;
            }
            if (g_pf_skip_pf > 0) { g_pf_skip_pf--; dropped = 1; }
            if (!dropped) g_pf_skip_pf++;
            pthread_mutex_unlock(&g_pf_m);
        } else {
            /* Guest FIFO short: serve the prefetched AU; the guest copy is skipped when it arrives. */
            pthread_mutex_lock(&g_pf_m);
            while (g_pf_skip_pf > 0 && g_pf_aud.len >= 2) {
                uint8_t *pd = fifo_ptr(&g_pf_aud);
                if (!(pd[0] == 0x0F && pd[1] == 0xD0)) { fifo_pop(&g_pf_aud, 1); g_pf_aud_consumed++; continue; }
                if (g_pf_aud.len >= AT3_AU_HDR + AT3_BLOCK) { fifo_pop(&g_pf_aud, AT3_AU_HDR + AT3_BLOCK); g_pf_aud_consumed += AT3_AU_HDR + AT3_BLOCK; g_pf_skip_pf--; }
                else break;
            }
            while (g_pf_active && !g_pf_done && g_pf_aud.len < AT3_AU_HDR + AT3_BLOCK) {
                struct timespec ts;
                clock_gettime(CLOCK_REALTIME, &ts);
                ts.tv_nsec += 50 * 1000000L;
                if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
                pthread_cond_timedwait(&g_pf_cv, &g_pf_m, &ts);
            }
            while (g_pf_aud.len >= 2) {
                uint8_t *pd = fifo_ptr(&g_pf_aud);
                if (pd[0] == 0x0F && pd[1] == 0xD0) break;
                fifo_pop(&g_pf_aud, 1); g_pf_aud_consumed++;
            }
            if (g_pf_aud.len < AT3_AU_HDR + AT3_BLOCK) {
                pthread_mutex_unlock(&g_pf_m);
                psp_audio_channel_stop(1);   /* movie audio ended: retire the channel instead of counting an end underrun */
                psp_ret(SCE_MPEG_ERROR_NO_DATA);
                return;
            }
            uint8_t *pd = fifo_ptr(&g_pf_aud);
            memcpy(g_afr, pd, AT3_AU_HDR + AT3_BLOCK);
            g_afr_valid = 1;
            uint64_t pts = 0, dts = 0, out_dts = 0;
            ts_take(&g_pf_ats, g_pf_aud_consumed, &pts, &dts);
            uint64_t apts = ts_interp_next(&g_pf_ats_i, pts, dts, 2048ull * 90000ull, 44100ull, &out_dts);
            fifo_pop(&g_pf_aud, AT3_AU_HDR + AT3_BLOCK);
            g_pf_aud_consumed += AT3_AU_HDR + AT3_BLOCK;
            g_pf_skip_guest++;
            pthread_mutex_unlock(&g_pf_m);
            au_write(au, apts, out_dts, AT3_BLOCK);
            psp_ret(SCE_KERNEL_ERROR_OK);
            return;
        }
    }

    for (;;) {
        if (g_aud.len < 2) { psp_ret(SCE_MPEG_ERROR_NO_DATA); return; }
        uint8_t *d = fifo_ptr(&g_aud);
        if (d[0] == 0x0F && d[1] == 0xD0) break;
        fifo_pop(&g_aud, 1); g_aud_consumed++;
    }
    if (g_aud.len < AT3_AU_HDR + AT3_BLOCK) {
        psp_ret(SCE_MPEG_ERROR_NO_DATA); return;
    }
    memcpy(g_afr, fifo_ptr(&g_aud), AT3_AU_HDR + AT3_BLOCK);
    g_afr_valid = 1;
    uint64_t pts = 0, dts = 0, out_dts = 0;
    ts_take(&g_ats, g_aud_consumed, &pts, &dts);
    uint64_t apts = ts_interp_next(&g_ats_i, pts, dts, 2048ull * 90000ull, 44100ull, &out_dts);
    fifo_pop(&g_aud, AT3_AU_HDR + AT3_BLOCK);
    g_aud_consumed += AT3_AU_HDR + AT3_BLOCK;
    rb_sync_struct();
    au_write(au, apts, out_dts, AT3_BLOCK);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegFlushAllStream(void) {
    mpeg_reset_streams();
    rb_sync_struct();
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegAvcDecodeDetail(void) {
    uint32_t detail = psp_arg(1);
    if (detail) {
        pthread_mutex_lock(&g_avc_m);
        int w = g_avc ? avc_width(g_avc) : 480;
        int h = g_avc ? avc_height(g_avc) : 272;
        pthread_mutex_unlock(&g_avc_m);
        if (w <= 0) w = 480;
        if (h <= 0) h = 272;
        psp_write32(detail +  0, 0);
        psp_write32(detail +  4, 1);
        psp_write32(detail +  8, (uint32_t)w);
        psp_write32(detail + 12, (uint32_t)h);
        psp_write32(detail + 16, 0);
        psp_write32(detail + 20, 0);
        psp_write32(detail + 24, 0);
        psp_write32(detail + 28, 0);
    }
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegAvcDecodeYCbCr(void) {
    mpeg_count(2);
    uint32_t init_flag = psp_arg(3);
    int got = 0, aw = 0, ah = 0;
    if (g_au_valid) {
        uint8_t *au = g_au_buf;
        const size_t au_len = g_au_len;
        g_au_buf = NULL; g_au_cap = 0; g_au_valid = 0;
        pthread_mutex_lock(&g_avc_m);
        const int tok = psp_threadman_host_work_begin();
        if (!g_avc) g_avc = avc_open();
        if (g_avc) got = avc_decode(g_avc, au, (int)au_len);
        aw = avc_width(g_avc); ah = avc_height(g_avc);
        pthread_mutex_unlock(&g_avc_m);
        psp_threadman_host_work_end(tok);
        if (!g_au_buf) { g_au_buf = au; g_au_cap = au_len; }
        else free(au);
    }
    mpeg_edge(3, "AvcDecode got", got);
    if (av_trace()) {
        static int c;
        if (c++ < 30) psp_log("av: avc decode got=%d (%dx%d)\n", got, aw, ah);
    }
    if (init_flag) psp_write32(init_flag, 1u);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegAvcDecodeStopYCbCr(void) {
    uint32_t out_status = psp_arg(2);
    if (out_status) psp_write32(out_status, 0);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegAvcQueryYCbCrSize(void) {
    int32_t  w        = (int32_t)psp_arg(2);
    int32_t  h        = (int32_t)psp_arg(3);
    uint32_t out_size = psp_arg(4);
    uint32_t sz       = (uint32_t)(((w + 15) & ~15) * ((h + 15) & ~15) * 3 / 2 + 128);
    if (out_size) psp_write32(out_size, sz);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegAvcCsc(void) {
    mpeg_count(3);
    uint32_t range  = psp_arg(2);
    uint32_t stride = psp_arg(3);
    uint32_t dest   = psp_arg(4);
    if (stride == 0 || stride > 1024) stride = 512;
    int x = 0, y = 0, w = 480, h = 272;
    if (range) {
        x = (int)psp_read32(range + 0); y = (int)psp_read32(range + 4);
        w = (int)psp_read32(range + 8); h = (int)psp_read32(range + 12);
        if (w > 0 && w <= 64) w *= 16;
        if (h > 0 && h <= 64) h *= 16;
        if (w <= 0 || w > 480 || h <= 0 || h > 272 || x < 0 || y < 0) { x = 0; y = 0; w = 480; h = 272; }
    }
    uint32_t *px = (uint32_t *)psp_mem_ptr(dest, stride * (uint32_t)h * 4u);
    int rc = -1;
    if (px) {
        pthread_mutex_lock(&g_avc_m);
        const int tok = psp_threadman_host_work_begin();
        rc = avc_convert(g_avc, px, (int)stride, x, y, w, h);
        if (rc != 0)
            memset(px, 0, stride * (uint32_t)h * 4u);
        pthread_mutex_unlock(&g_avc_m);
        psp_threadman_host_work_end(tok);
        psp_mem_note_write(dest, stride * (uint32_t)h * 4u);
        metro_mpeg_frames++;
    }
    if (av_trace()) {
        static int c;
        if (c++ < 30) psp_log("av: avc csc dest=0x%08X stride=%u range=%dx%d rc=%d\n", dest, stride, w, h, rc);
    }
    psp_ret(SCE_KERNEL_ERROR_OK);
}

static void hle_MpegAtracDecode(void) {
    uint32_t out_buf  = psp_arg(2);
    uint32_t init_flg = psp_arg(3);
    int16_t *dst      = (int16_t *)psp_mem_ptr(out_buf, 8192);
    int n = 0;
    if (dst && g_afr_valid) {
        if (!g_mpeg_at3) g_mpeg_at3 = at3_open(1, 2, 44100, (int)AT3_BLOCK, NULL, 0);
        n = at3_decode(g_mpeg_at3, g_afr + AT3_AU_HDR, (int)AT3_BLOCK, dst, 2048);
        g_afr_valid = 0;
        if (metro_skip_active()) memset(dst, 0, 2048 * 2 * sizeof(int16_t));
    }
    if (dst && n < 2048) memset(dst + (size_t)n * 2, 0, (size_t)(2048 - n) * 4);
    if (dst) psp_mem_note_write(out_buf, 8192);
    if (init_flg) psp_write32(init_flg, 1u);
    psp_ret(SCE_KERNEL_ERROR_OK);
}

/* Library mode: close the decoders the module left open (FFmpeg keeps worker threads per codec context). */
void metro_hle_shutdown(void) {
    pf_stop();
    if (g_avc) { avc_close(g_avc); g_avc = NULL; }
    if (g_mpeg_at3) { at3_close(g_mpeg_at3); g_mpeg_at3 = NULL; }
    for (int i = 0; i < MAX_ATRAC_IDS; i++) if (g_atrac[i].used) atrac_free(&g_atrac[i]);
    free(g_vid.d); free(g_aud.d);
    memset(&g_vid, 0, sizeof g_vid); memset(&g_aud, 0, sizeof g_aud);
    free(g_au_buf); g_au_buf = NULL;
}

void metro_hitch_init(void);
/* Pentavision's pan formula maps center-right pan (+78) to left=-4032, right=+4096.
 * Negative SAS volume inverts L phase by 180 deg, cancelling ~98.5% on mono phone
 * speakers (L+R). Keep the magnitude, drop the phase inversion. */
static psp_hle_fn g_sas_set_volume;
static void hle_SasSetVolume(void) {
    int32_t l = (int32_t)psp_arg(2);
    int32_t r = (int32_t)psp_arg(3);
    if (l < 0) psp_cpu.r[PSP_REG_A2] = (uint32_t)(l == INT32_MIN ? INT32_MAX : -l);
    if (r < 0) psp_cpu.r[PSP_REG_A3] = (uint32_t)(r == INT32_MIN ? INT32_MAX : -r);
    if (g_sas_set_volume) g_sas_set_volume();
}

void metro_hle_register(void) {
    metro_hitch_init();
    /* SysMemUserForUser */
    psp_hle_register(0xF919F628, "SysMemUserForUser", "sceKernelTotalFreeMemSize",             hle_KernelTotalFreeMemSize);
    psp_hle_register(0x1B4217BC, "SysMemUserForUser", "sceKernelSetCompiledSdkVersion603_605", hle_ok);
    psp_hle_register_unnamed(0xEBD5C3E6, "SysMemUserForUser", hle_ok);

    /* scePower (BS-KR): sets the clocks (an SDK 5.x variant of scePowerSetClockFrequency); returns 0 */
    psp_hle_register_unnamed(0xEBD177D6, "scePower", hle_ok);
    psp_hle_register(0xB1A52C83, "scePower", "scePowerGetCpuClockFrequencyFloat", hle_ok); /* not called in the measured routes */

    /* ThreadManForUser */
    psp_hle_register(0xBA6B92E2, "ThreadManForUser", "sceKernelSysClock2USec", hle_KernelSysClock2USec);

    /* ModuleMgrForUser */
    psp_hle_register(0x977DE386, "ModuleMgrForUser", "sceKernelLoadModule", hle_KernelLoadModule);

    /* UtilsForUser */
    psp_hle_register(0x37FB5C42, "UtilsForUser", "sceKernelGetGPI", hle_GetGPI);
    psp_hle_register(0x6AD345D7, "UtilsForUser", "sceKernelSetGPO", hle_ok);

    /* Kernel_Library */
    psp_hle_register(0xA089ECA4, "Kernel_Library", "sceKernelMemset",         hle_KernelMemset);
    psp_hle_register(0x1839852A, "Kernel_Library", "sceKernelMemcpy",         hle_KernelMemcpy);
    psp_hle_register(0xFA835CDE, "Kernel_Library", "sceKernelTryLockLwMutex", hle_ok);

    /* sceUmdUser */
    psp_hle_register(0xC6183D47, "sceUmdUser", "sceUmdActivate",               hle_UmdActivate);
    psp_hle_register(0xE83742BA, "sceUmdUser", "sceUmdDeactivate",             hle_ok);
    psp_hle_register(0x46EBB729, "sceUmdUser", "sceUmdCheckMedium",            hle_UmdCheckMedium);
    psp_hle_register(0x8EF08FCE, "sceUmdUser", "sceUmdWaitDriveStat",          hle_ok);
    psp_hle_register(0x4A9E5E29, "sceUmdUser", "sceUmdWaitDriveStatCB",        hle_ok);
    psp_hle_register(0x6B4A146C, "sceUmdUser", "sceUmdGetDriveStat",           hle_UmdGetDriveStat);
    psp_hle_register(0x56202973, "sceUmdUser", "sceUmdWaitDriveStatWithTimer", hle_ok);
    psp_hle_register(0x6AF9B50A, "sceUmdUser", "sceUmdCancelWaitDriveStat",    hle_ok);
    psp_hle_register(0xAEE7404D, "sceUmdUser", "sceUmdRegisterUMDCallBack",    hle_UmdRegisterUMDCallBack);
    psp_hle_register(0x87533940, "sceUmdUser", "sceUmdReplaceProhibit",        hle_ok);
    psp_hle_register(0xCBE9F02A, "sceUmdUser", "sceUmdReplacePermit",          hle_ok);

    /* scePower */
    psp_hle_register_unnamed(0x469989AD, "scePower", hle_ok);

    /* sceImpose */
    psp_hle_register(0x36AA6E91, "sceImpose", "sceImposeSetLanguageMode", hle_ok);
    psp_hle_register(0x72189C48, "sceImpose", "sceImposeSetUMDPopup",     hle_ok);

    /* sceDisplay */
    psp_hle_register(0xDBA6C4C4, "sceDisplay", "sceDisplayGetFramePerSec",  hle_DisplayGetFramePerSec);
    psp_hle_register(0x984C27E7, "sceDisplay", "sceDisplayWaitVblankStart", hle_DisplayWaitVblankStart);

    /* sceRtc */
    psp_hle_register(0x4CFA57B0, "sceRtc", "sceRtcGetCurrentClock",          hle_RtcGetCurrentClock);
    psp_hle_register(0xE7C27D1B, "sceRtc", "sceRtcGetCurrentClockLocalTime", hle_RtcGetCurrentClockLocalTime);

    /* sceUtility */
    psp_hle_register(0xA5DA2406, "sceUtility", "sceUtilityGetSystemParamInt",            hle_UtilityGetSystemParamInt);
    psp_hle_register(0x2A2B3DE0, "sceUtility", "sceUtilityLoadModule",                   hle_ok);
    psp_hle_register(0xE49BFE92, "sceUtility", "sceUtilityUnloadModule",                 hle_ok);
    psp_hle_register(0x50C4CD57, "sceUtility", "sceUtilitySavedataInitStart",            hle_SavedataInitStart);
    psp_hle_register(0xD4B95FFB, "sceUtility", "sceUtilitySavedataUpdate",               hle_SavedataUpdate);
    psp_hle_register(0x9790B33C, "sceUtility", "sceUtilitySavedataShutdownStart",        hle_SavedataShutdownStart);
    psp_hle_register(0x8874DBE0, "sceUtility", "sceUtilitySavedataGetStatus",            hle_SavedataGetStatus);
    psp_hle_register(0x2AD8E239, "sceUtility", "sceUtilityMsgDialogInitStart",           hle_MsgDialogInitStart);
    psp_hle_register(0x95FC253B, "sceUtility", "sceUtilityMsgDialogUpdate",              hle_MsgDialogUpdate);
    psp_hle_register(0x67AF3428, "sceUtility", "sceUtilityMsgDialogShutdownStart",       hle_MsgDialogShutdownStart);
    psp_hle_register(0x9A1C91D7, "sceUtility", "sceUtilityMsgDialogGetStatus",           hle_MsgDialogGetStatus);
    psp_hle_register(0x24AC31EB, "sceUtility", "sceUtilityGamedataInstallInitStart",     hle_InstallInitStart);
    psp_hle_register(0x4AECD179, "sceUtility", "sceUtilityGamedataInstallUpdate",        hle_InstallUpdate);
    psp_hle_register(0x32E32DCB, "sceUtility", "sceUtilityGamedataInstallShutdownStart", hle_InstallShutdownStart);
    psp_hle_register(0xB57E95D9, "sceUtility", "sceUtilityGamedataInstallGetStatus",     hle_InstallGetStatus);
    psp_hle_register(0x180F7B62, "sceUtility", "sceUtilityGamedataInstallAbort",         hle_ok);
    psp_hle_register(0x4DB1E739, "sceUtility", "sceUtilityNetconfInitStart",             hle_NetconfInitStart);
    psp_hle_register(0x91E70E35, "sceUtility", "sceUtilityNetconfUpdate",                hle_NetconfUpdate);
    psp_hle_register(0xF88155F6, "sceUtility", "sceUtilityNetconfShutdownStart",         hle_NetconfShutdownStart);
    psp_hle_register(0x6332AA39, "sceUtility", "sceUtilityNetconfGetStatus",             hle_NetconfGetStatus);

    /* sceHprm */
    psp_hle_register(0x2BCEC83E, "sceHprm", "sceHprmPeekLatch", hle_HprmLatch);
    psp_hle_register(0x40D2F9F0, "sceHprm", "sceHprmReadLatch", hle_HprmLatch);

    /* sceNet* (safe single-player stubs) */
    psp_hle_register(0x39AF39A6, "sceNet", "sceNetInit",              hle_ok);
    psp_hle_register(0x281928A9, "sceNet", "sceNetTerm",              hle_ok);
    psp_hle_register(0x0BF0A3AE, "sceNet", "sceNetGetLocalEtherAddr", hle_NetGetLocalEtherAddr);
    psp_hle_register(0x89360950, "sceNet", "sceNetEtherNtostr",       hle_NetEtherNtostr);
    psp_hle_register(0xD27961C9, "sceNet", "sceNetEtherStrton",       hle_ok);
    psp_hle_register(0xCC393E48, "sceNet", "sceNetGetMallocStat",     hle_ok);

    psp_hle_register(0xE1D621D7, "sceNetAdhoc", "sceNetAdhocInit",      hle_ok);
    psp_hle_register(0xA62C6F57, "sceNetAdhoc", "sceNetAdhocTerm",      hle_ok);
    psp_hle_register(0x6F92741B, "sceNetAdhoc", "sceNetAdhocPdpCreate", hle_ok);
    psp_hle_register(0x7F27BB5E, "sceNetAdhoc", "sceNetAdhocPdpDelete", hle_ok);
    psp_hle_register(0xABED3790, "sceNetAdhoc", "sceNetAdhocPdpSend",   hle_ok);
    psp_hle_register(0xDFE53E03, "sceNetAdhoc", "sceNetAdhocPdpRecv",   hle_ok);

    psp_hle_register(0xE26F226E, "sceNetAdhocctl", "sceNetAdhocctlInit",        hle_ok);
    psp_hle_register(0x9D689E13, "sceNetAdhocctl", "sceNetAdhocctlTerm",        hle_ok);
    psp_hle_register(0x75ECD386, "sceNetAdhocctl", "sceNetAdhocctlGetState",    hle_NetAdhocctlGetState);
    psp_hle_register(0x20B317A0, "sceNetAdhocctl", "sceNetAdhocctlAddHandler",  hle_ok);
    psp_hle_register(0x6402490B, "sceNetAdhocctl", "sceNetAdhocctlDelHandler",  hle_ok);
    psp_hle_register(0xE162CB14, "sceNetAdhocctl", "sceNetAdhocctlGetPeerList", hle_ok);

    psp_hle_register(0x2A2A1E07, "sceNetAdhocMatching", "sceNetAdhocMatchingInit",         hle_ok);
    psp_hle_register(0x7945ECDA, "sceNetAdhocMatching", "sceNetAdhocMatchingTerm",         hle_ok);
    psp_hle_register(0xCA5EDA6F, "sceNetAdhocMatching", "sceNetAdhocMatchingCreate",       hle_ok);
    psp_hle_register(0xF16EAF4F, "sceNetAdhocMatching", "sceNetAdhocMatchingDelete",       hle_ok);
    psp_hle_register(0x93EF3843, "sceNetAdhocMatching", "sceNetAdhocMatchingStart",        hle_ok);
    psp_hle_register(0x32B156B3, "sceNetAdhocMatching", "sceNetAdhocMatchingStop",         hle_ok);
    psp_hle_register(0x5E3D4B79, "sceNetAdhocMatching", "sceNetAdhocMatchingSelectTarget", hle_ok);
    psp_hle_register(0xEA3C6108, "sceNetAdhocMatching", "sceNetAdhocMatchingCancelTarget", hle_ok);
    psp_hle_register(0xB58E61B7, "sceNetAdhocMatching", "sceNetAdhocMatchingSetHelloOpt",  hle_ok);
    psp_hle_register(0xC58BCD9E, "sceNetAdhocMatching", "sceNetAdhocMatchingGetMembers",   hle_ok);

    /* sceLibFont */
    psp_hle_register(0x67F17ED7, "sceLibFont", "sceFontNewLib",            hle_FontNewLib);
    psp_hle_register(0x574B6FBC, "sceLibFont", "sceFontDoneLib",           hle_ok);
    psp_hle_register(0x099EF33C, "sceLibFont", "sceFontFindOptimumFont",   hle_FontFindOptimumFont);
    psp_hle_register(0xA834319D, "sceLibFont", "sceFontOpen",              hle_FontOpen);
    psp_hle_register(0x3AEA8CB6, "sceLibFont", "sceFontClose",             hle_ok);
    psp_hle_register(0x0DA7535E, "sceLibFont", "sceFontGetFontInfo",       hle_FontGetFontInfo);
    psp_hle_register(0xDCC80C2F, "sceLibFont", "sceFontGetCharInfo",       hle_FontGetCharInfo);
    psp_hle_register(0x980F4895, "sceLibFont", "sceFontGetCharGlyphImage", hle_FontGetCharGlyphImage);

    /* sceVaudio */
    psp_hle_register(0x03B6807D, "sceVaudio", "sceVaudioChReserve",      hle_VaudioChReserve);
    psp_hle_register(0x67585DFD, "sceVaudio", "sceVaudioChRelease",      hle_VaudioChRelease);
    psp_hle_register(0x8986295E, "sceVaudio", "sceVaudioOutputBlocking", hle_VaudioOutputBlocking);
    psp_hle_register(0x346FBE94, "sceVaudio", "sceVaudioSetEffectType",  hle_ok);

    /* sceSasCore */
    psp_hle_register_unnamed(0xE175EF66, "sceSasCore", hle_ok);
    {
        psp_hle_fn prev = psp_hle_get(0x440CA7D8u);
        if (prev && prev != hle_SasSetVolume) g_sas_set_volume = prev;
        if (g_sas_set_volume)
            psp_hle_register(0x440CA7D8u, "sceSasCore", "__sceSasSetVolume", hle_SasSetVolume);
    }

    /* sceAtrac3plus */
    psp_hle_register(0x7A20E7AF, "sceAtrac3plus", "sceAtracSetDataAndGetID",           hle_AtracSetDataAndGetID);
    psp_hle_register(0x61EB33F5, "sceAtrac3plus", "sceAtracReleaseAtracID",            hle_AtracReleaseAtracID);
    psp_hle_register(0x6A8C3CD5, "sceAtrac3plus", "sceAtracDecodeData",                hle_AtracDecodeData);
    psp_hle_register(0x9AE849A7, "sceAtrac3plus", "sceAtracGetRemainFrame",            hle_AtracGetRemainFrame);
    psp_hle_register(0x5D268707, "sceAtrac3plus", "sceAtracGetStreamDataInfo",         hle_AtracGetStreamDataInfo);
    psp_hle_register(0x7DB31251, "sceAtrac3plus", "sceAtracAddStreamData",             hle_AtracAddStreamData);
    psp_hle_register(0x83E85EA0, "sceAtrac3plus", "sceAtracGetSecondBufferInfo",       hle_AtracGetSecondBufferInfo);
    psp_hle_register(0x83BF7AFD, "sceAtrac3plus", "sceAtracSetSecondBuffer",           hle_ok);
    psp_hle_register(0xE23E3A35, "sceAtrac3plus", "sceAtracGetNextDecodePosition",     hle_AtracGetNextDecodePosition);
    psp_hle_register(0xA2BBA8BE, "sceAtrac3plus", "sceAtracGetSoundSample",            hle_AtracGetSoundSample);
    psp_hle_register(0x31668BAA, "sceAtrac3plus", "sceAtracGetChannel",                hle_AtracGetChannel);
    psp_hle_register(0xD6A5F2F7, "sceAtrac3plus", "sceAtracGetMaxSample",              hle_AtracGetMaxSample);
    psp_hle_register(0x36FAABFB, "sceAtrac3plus", "sceAtracGetNextSample",             hle_AtracGetNextSample);
    psp_hle_register(0x868120B5, "sceAtrac3plus", "sceAtracSetLoopNum",                hle_AtracSetLoopNum);
    psp_hle_register(0xCA3CA3D2, "sceAtrac3plus", "sceAtracGetBufferInfoForReseting",  hle_ok);
    psp_hle_register(0x2DD3E298, "sceAtrac3plus", "sceAtracGetBufferInfoForResetting", hle_ok);
    psp_hle_register(0x644E5607, "sceAtrac3plus", "sceAtracResetPlayPosition",         hle_AtracResetPlayPosition);
    psp_hle_register(0xE88F759B, "sceAtrac3plus", "sceAtracGetInternalErrorInfo",      hle_ok);

    /* sceMpeg */
    psp_hle_register(0x682A619B, "sceMpeg", "sceMpegInit",                     hle_ok);
    psp_hle_register(0x874624D6, "sceMpeg", "sceMpegFinish",                   hle_ok);
    psp_hle_register(0x21FF80E4, "sceMpeg", "sceMpegQueryStreamOffset",        hle_MpegQueryStreamOffset);
    psp_hle_register(0x611E9E11, "sceMpeg", "sceMpegQueryStreamSize",          hle_MpegQueryStreamSize);
    psp_hle_register(0xC132E22F, "sceMpeg", "sceMpegQueryMemSize",             hle_MpegQueryMemSize);
    psp_hle_register(0xD7A29F46, "sceMpeg", "sceMpegRingbufferQueryMemSize",   hle_MpegRingbufferQueryMemSize);
    psp_hle_register(0x37295ED8, "sceMpeg", "sceMpegRingbufferConstruct",      hle_MpegRingbufferConstruct);
    psp_hle_register(0x13407F13, "sceMpeg", "sceMpegRingbufferDestruct",       hle_MpegRingbufferDestruct);
    psp_hle_register(0xB5F6DC87, "sceMpeg", "sceMpegRingbufferAvailableSize",  hle_MpegRingbufferAvailableSize);
    psp_hle_register(0xB656A69E, "sceMpeg", "sceMpegRingbufferAvailableSize2", hle_MpegRingbufferAvailableSize);
    psp_hle_register(0xB240A59E, "sceMpeg", "sceMpegRingbufferPut",            hle_MpegRingbufferPut);
    psp_hle_register(0xD8C5F121, "sceMpeg", "sceMpegCreate",                   hle_MpegCreate);
    psp_hle_register(0x606A4649, "sceMpeg", "sceMpegDelete",                   hle_MpegDelete);
    psp_hle_register(0x42560F23, "sceMpeg", "sceMpegRegistStream",             hle_MpegRegistStream);
    psp_hle_register(0x591A4AA2, "sceMpeg", "sceMpegUnRegistStream",           hle_ok);
    psp_hle_register(0xA780CF7E, "sceMpeg", "sceMpegMallocAvcEsBuf",           hle_MpegMallocAvcEsBuf);
    psp_hle_register(0xCEB870B1, "sceMpeg", "sceMpegFreeAvcEsBuf",             hle_ok);
    psp_hle_register(0xF8DCB679, "sceMpeg", "sceMpegQueryAtracEsSize",         hle_MpegQueryAtracEsSize);
    psp_hle_register(0x167AFD9E, "sceMpeg", "sceMpegInitAu",                   hle_MpegInitAu);
    psp_hle_register(0xFE246728, "sceMpeg", "sceMpegGetAvcAu",                 hle_MpegGetAvcAu);
    psp_hle_register(0xE1CE83A7, "sceMpeg", "sceMpegGetAtracAu",               hle_MpegGetAtracAu);
    psp_hle_register(0x707B7629, "sceMpeg", "sceMpegFlushAllStream",           hle_MpegFlushAllStream);
    psp_hle_register(0xA11C7026, "sceMpeg", "sceMpegAvcDecodeMode",            hle_ok);
    psp_hle_register(0x0F6C18D7, "sceMpeg", "sceMpegAvcDecodeDetail",          hle_MpegAvcDecodeDetail);
    psp_hle_register(0x0E3C2E9D, "sceMpeg", "sceMpegAvcDecode",                hle_ok);
    psp_hle_register(0x740FCCD1, "sceMpeg", "sceMpegAvcDecodeStop",            hle_ok);
    psp_hle_register(0x4571CC64, "sceMpeg", "sceMpegAvcDecodeFlush",           hle_ok);
    psp_hle_register(0xF0EB1125, "sceMpeg", "sceMpegAvcDecodeYCbCr",           hle_MpegAvcDecodeYCbCr);
    psp_hle_register(0xF2930C9C, "sceMpeg", "sceMpegAvcDecodeStopYCbCr",       hle_MpegAvcDecodeStopYCbCr);
    psp_hle_register(0x211A057C, "sceMpeg", "sceMpegAvcQueryYCbCrSize",        hle_MpegAvcQueryYCbCrSize);
    psp_hle_register(0x67179B1B, "sceMpeg", "sceMpegAvcInitYCbCr",             hle_ok);
    psp_hle_register(0x31BD0272, "sceMpeg", "sceMpegAvcCsc",                   hle_MpegAvcCsc);
    psp_hle_register(0xD2C782E9, "sceMpeg", "sceMpegAvcCscMode",               hle_MpegAvcCsc);
    psp_hle_register(0x800C44DF, "sceMpeg", "sceMpegAtracDecode",              hle_MpegAtracDecode);
}
