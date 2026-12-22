/* emotionalsense-metro -- host for DJMAX Portable Clazziquai Edition (ULKS-46190),
 * statically recompiled.
 *
 *   emotionalsense-metro [--data <dir>] [--scale N] [--renderer vulkan|software|null]
 *
 * <dir> (the launcher always passes --data; run by hand, $EMOTIONALSENSE_METRO_DATA, else $RECOMPLAUNCHER_DATA,
 * else ~/.local/share/emotionalsense-metro):
 *
 *   <dir>/module/eboot.elf     the decrypted & relocated EBOOT.BIN
 *   <dir>/disc/PSP_GAME/...    disc0:/ and umd0:/
 *   <dir>/disc_lba.txt         disc LBAs generated from the player's own ISO
 *   <dir>/ms/                  ms0:/ (saves); --ms <dir> / $EMOTIONALSENSE_METRO_MS replace it (the launcher shares one
 *                              Memory Stick between the editions)
 */

#include "edition.h"
#include "linkcharts.h"
#include "linkdisc.h"
#include "sosfull.h"
#include "av_offset.h"
#include "bsplay.h"
#include "buttons.h"
#include "calibrate.h"
#include "texfix.h"
#include "crash.h"
#include "crash_scrub.h"
#include "fever.h"
#include "hfps.h"
#include "host_compat.h"
#include "shell_api.h"
#include "opt_json.h"
#ifndef __ANDROID__
#include "app_icon.h"
#endif
#include "score.h"
#include "speed.h"
#include "overlay.h"
#include "tribute.h"
#include "cardhold.h"
#include "texqueue.h"
#include "mfont.h"
#include "dialog.h"
#include "unlock.h"
#include "version.h"

#include <psprecomp/audio_hist.h>
#include <psprecomp/cpu.h>
#include <psprecomp/dispatch.h>
#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>
#include <psprecomp/module.h>
#include <psprecomp/perf.h>
#include <psprecomp/render.h>
#include <psprecomp/tex_compress.h>
#include <psprecomp/window.h>

#if defined(__ANDROID__) && defined(PSPRECOMP_SDL2)
#include <SDL_main.h>
#include <SDL_system.h>
#include <SDL_timer.h>
#endif
#if defined(PSPRECOMP_SDL2) && !defined(__ANDROID__)
#define SDL_MAIN_HANDLED
#include <SDL.h>
#endif
#include "autoscale.h"

#ifdef __ANDROID__
#include <jni.h>
JNIEXPORT void JNICALL
Java_com_burnermanx_emotionalsense_metro_GameActivity_nativeSetTouchState(
        JNIEnv *env, jclass cls, jint buttons, jint lx, jint ly, jint triggers) {
    (void)env;
    (void)cls;
    psp_window_set_touch_state((uint32_t)buttons, (uint8_t)lx, (uint8_t)ly, (uint32_t)triggers);
}

JNIEXPORT jboolean JNICALL
Java_com_burnermanx_emotionalsense_metro_GameActivity_nativeOnTitle(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    return metro_dialog_on_title() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_burnermanx_emotionalsense_metro_GameActivity_nativeOpenOptions(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    metro_dialog_request_options();
}

/* Packed touch UI context:
 *   bits 0..3:  sceneKind (0=MENU_GENERAL, 1=BOOT_OR_TITLE, 2=SONG_SELECT, 3=GAMEPLAY_ACTIVE,
 *                          4=GAMEPLAY_PAUSED, 5=HOST_DIALOG_CONFIRM, 6=HOST_DIALOG_OPTIONS, 7=RESULT)
 *   bits 4..6:  pattern (0=2B, 1=4B, 2=5B, 3=6B, 4=4BFX, 5=6BFX)
 *   bit  7:     showManualFever (1 when gameplay active and manual Fever can be triggered)
 *   bits 8..10: btnStyle (METRO_BTN_*)
 *   bit  11:    confirmSwap (1 when O/X swap is active outside active song)
 *   bit  12:    valid (always 1)
 *   bits 13..14: touchHaptics (0=off, 1=low, 2=medium, 3=high) */
JNIEXPORT jint JNICALL
Java_com_burnermanx_emotionalsense_metro_GameActivity_nativeGetTouchContext(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    uint32_t scene_kind = 0u;
    uint32_t pattern = 1u;
    uint32_t show_fever = 0u;
    const int dlg = metro_dialog_active();
    const int cal = metro_calibrate_active();
    if (cal == 3) {
        scene_kind = 8u;
    } else if (cal == 2) {
        scene_kind = 3u;
        pattern = 1u;
        show_fever = 0u;
    } else if (cal == 1 || dlg == 2) {
        scene_kind = 6u;
    } else if (dlg == 1) {
        scene_kind = 5u;
    } else {
#ifdef METRO_SCENE_WORD
        const uint32_t sc = psp_read32(METRO_SCENE_WORD);
#ifdef METRO_SCENE_MAINGAME
        if (sc == METRO_SCENE_MAINGAME) {
            const uint32_t app = psp_read32(METRO_APP_PTR);
            if (app >= 0x08000000u && app < 0x0A000000u) {
                const uint32_t sp_state = psp_read32(app + METRO_MG_OFF_SP_STATE);
                const uint32_t sp_tick = psp_read32(app + METRO_MG_OFF_SP + METRO_SP_OFF_TICK);
                if (sp_state == 2u) {
                    scene_kind = 4u;
                } else if (sp_state == 0u && sp_tick > 0u) {
                    /* Life reached 0 (Game Over menu inside MainGame): show D-pad + Confirm/Back */
                    scene_kind = 0u;
                } else {
                    scene_kind = 3u;
#ifdef METRO_PANEL_OFF_PATTERN
                    uint32_t p = psp_read32(app + METRO_MG_OFF_PANEL + METRO_PANEL_OFF_PATTERN);
                    if (p <= 5u) pattern = p;
#endif
                    {
                        const uint8_t disabled = psp_read8(app + METRO_MG_OFF_FEVER + METRO_FEVER_OFF_DISABLED);
                        const uint8_t native_auto = psp_read8(app + METRO_MG_OFF_FEVER + METRO_FEVER_OFF_AUTO);
                        int club_tour = 0;
#ifdef METRO_GAME_MODE_CLUB_TOUR
                        club_tour = (psp_read8(METRO_GAME_MODE_BYTE) == METRO_GAME_MODE_CLUB_TOUR);
#endif
                        int respect_auto = 0;
#if METRO_HAS_FEVER && METRO_HAS_RESPECT
                        /* the hold-to-charge Fever is never fired for the player (fever.c): keep its button */
                        respect_auto = (metro_fever_respect != 0 && !club_tour && !psp_read8(app + METRO_MG_OFF_FEVER + METRO_FEVER_OFF_TYPE2_HOLD));
#endif
                        if (!disabled && !native_auto && !respect_auto) show_fever = 1u;
                    }
                }
            }
        } else
#endif
        if (sc == METRO_SCENE_SELECT_MUSIC
#ifdef METRO_SCENE_CLUB_TOUR
            || sc == METRO_SCENE_CLUB_TOUR
#endif
        ) {
            scene_kind = 2u;
        } else if (sc == METRO_SCENE_BOOT || metro_dialog_on_title()) {
            scene_kind = 1u;
#ifdef METRO_SCENE_RESULT
        } else if (sc == METRO_SCENE_RESULT
#ifdef METRO_SCENE_TOTAL_RESULT
            || sc == METRO_SCENE_TOTAL_RESULT
#endif
        ) {
            scene_kind = 7u;
#endif
        }
#endif
    }
    uint32_t style = 0u;
    uint32_t swap = 0u;
#if METRO_HAS_BUTTONS
    style = (uint32_t)metro_buttons_effective_style() & 7u;
    swap = metro_buttons_swap_now() ? 1u : 0u;
#endif
    return (jint)((scene_kind & 0xFu)
        | ((pattern & 0x7u) << 4)
        | ((show_fever & 1u) << 7)
        | ((style & 0x7u) << 8)
        | ((swap & 1u) << 11)
        | (1u << 12)
        | (((uint32_t)metro_dialog_touch_haptics() & 3u) << 13));
}

/* "Open the launcher" and "Restart the game" in the in-game options dialog: GameActivity starts the launcher or
 * the game activity again (a new process, same extras); this one then ends with its exit code. */
static void metro_android_leave(const char *method) {
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    jobject act = (jobject)SDL_AndroidGetActivity();
    if (!env || !act) return;
    jclass cls = (*env)->GetObjectClass(env, act);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, method, "()V") : NULL;
    if (mid) (*env)->CallVoidMethod(env, act, mid);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    SDL_Delay(150);                      /* let the system take the intent before the process goes */
}
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>

#ifdef __ANDROID__
#define MAX_INTERNAL_SCALE 4   /* phones: memory and fill rate, as in the P3 host */
#define MAX_AUTO_SCALE 2       /* what `auto` picks on a phone at most */
#else
#define MAX_INTERNAL_SCALE 8
#define MAX_AUTO_SCALE 4       /* a 4K screen would ask for 8x; 5x to 8x stay a manual choice */
#endif

/* --internal-scale 0: by the screen's resolution. No screen to ask: 1. */
/* shortcut: the first monitor only; ask the window's display if that ever picks wrong. */
static int metro_auto_scale(void) {
#ifdef __ANDROID__
    return MAX_AUTO_SCALE;      /* any phone screen is past 960x544; no SDL video cycle before the window */
#else
    int scale = 1;
#ifdef PSPRECOMP_SDL2
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) == 0) {
        SDL_DisplayMode m;
        if (SDL_GetDesktopDisplayMode(0, &m) == 0) {
            scale = metro_scale_for(m.w > m.h ? m.w : m.h, m.w > m.h ? m.h : m.w, MAX_AUTO_SCALE);
            psp_log("emotionalsense-metro: internal scale auto: %dx for a %dx%d screen\n", scale, m.w, m.h);
        }
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
#endif
    return scale;
#endif
}

void psp_recomp_register(void);   /* in generated metro_register.c */
void metro_hle_register(void);    /* in game/hle_djmax.c */
void metro_hle_shutdown(void);    /* in game/hle_djmax.c, library mode */

#define MODULE_SPAN 0x03000000u

static void default_data_dir(char *out, size_t cap) {
    const char *env = getenv("EMOTIONALSENSE_METRO_DATA");
    if (!env || !*env) env = getenv("RECOMPLAUNCHER_DATA");
    if (env && *env) { snprintf(out, cap, "%s", env); return; }
    host_default_data_dir(out, cap);
}

static int is_file(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static void read_small_file(const char *path, char *out, size_t cap) {
    FILE *f = fopen(path, "rb");
    const size_t n = f ? fread(out, 1, cap - 1, f) : 0;
    out[n] = 0;
    if (f) fclose(f);
}

/* launcher/metro_texpack.py pack_dir: texpack-<model>/ if there is one, else texpack/ unless another model made it. */
static void metro_pack_dir(const char *data, const char *model, char *out, size_t cap) {
    char path[1300], meta[512];
    const char *other = model;
    snprintf(out, cap, "%s/texpack-%s", data, model);
    DIR *own = opendir(out);
    if (own) { closedir(own); return; }
    snprintf(path, sizeof path, "%s/texpack/.metro-complete", data);
    read_small_file(path, meta, sizeof meta);
    if (meta[0]) {
        const int dat2 = strstr(meta, "\"dat2\"") != NULL;
        if (!strstr(meta, "\"own\": true")) other = dat2 ? "dat2" : "avideo4";
    } else {
        snprintf(path, sizeof path, "%s/texpack/.metro-building", data);
        read_small_file(path, meta, sizeof meta);
        if (meta[0]) other = meta;
    }
    if (!strcmp(other, model)) snprintf(out, cap, "%s/texpack", data);
}

/* A texture file in the pack folder and no half-made build (launcher/metro_texpack.py pack_ready). */
static int metro_pack_ready(const char *dir) {
    char path[1300];
    snprintf(path, sizeof path, "%s/.metro-building", dir);
    if (is_file(path)) return 0;
    DIR *d = opendir(dir);
    if (!d) return 0;
    int found = 0;
    for (struct dirent *e; !found && (e = readdir(d));) {
        const char *x = strrchr(e->d_name, '.');
        found = x && (!strcmp(x, ".png") || !strcmp(x, ".estx"));
    }
    closedir(d);
    return found;
}

/* Bridge EMOTIONALSENSE_METRO_* env vars to the EMOTIONALSENSE_* names that
 * psprecomp reads internally, keeping the psprecomp submodule untouched. */
static const struct { const char *metro; const char *psp; } g_bridge_map[] = {
        { "EMOTIONALSENSE_METRO_LOG",         "EMOTIONALSENSE_LOG"         },
        { "EMOTIONALSENSE_METRO_SHOT",        "EMOTIONALSENSE_SHOT"        },
        { "EMOTIONALSENSE_METRO_SHOT_EVERY",  "EMOTIONALSENSE_SHOT_EVERY"  },
        { "EMOTIONALSENSE_METRO_SHOT_DIR",    "EMOTIONALSENSE_SHOT_DIR"    },
        { "EMOTIONALSENSE_METRO_SCRIPT",      "EMOTIONALSENSE_SCRIPT"      },
        { "EMOTIONALSENSE_METRO_CLOCK",       "EMOTIONALSENSE_CLOCK"       },
        { "EMOTIONALSENSE_METRO_GE_ASYNC",    "EMOTIONALSENSE_GE_ASYNC"    },
        { "EMOTIONALSENSE_METRO_PERF",        "EMOTIONALSENSE_PERF"        },
        { "EMOTIONALSENSE_METRO_TRACE_AUDIO", "EMOTIONALSENSE_TRACE_AUDIO" },
        { "EMOTIONALSENSE_METRO_HIGH_FPS_RATE", "EMOTIONALSENSE_HIGH_FPS_RATE" },
        { "EMOTIONALSENSE_METRO_TEX_DUMP",      "EMOTIONALSENSE_TEX_DUMP"      },
        { "EMOTIONALSENSE_METRO_TEX_QUEUE",     "EMOTIONALSENSE_TEX_QUEUE"     },
        { "EMOTIONALSENSE_METRO_TEX_PACK_MAX",  "EMOTIONALSENSE_TEX_PACK_MAX"  },
        { "EMOTIONALSENSE_METRO_TEX_TRACE",     "EMOTIONALSENSE_TEX_TRACE"     },
        { "EMOTIONALSENSE_METRO_TRACE_FPS",   "EMOTIONALSENSE_TRACE_FPS"   },
        { "EMOTIONALSENSE_METRO_TRACE_SAVE",  "EMOTIONALSENSE_TRACE_SAVE"  },
        { "EMOTIONALSENSE_METRO_DEBUG_FB",    "EMOTIONALSENSE_DEBUG_FB"    },
    };
static char g_env_owned[64][64];
static int g_env_owned_n;
static void env_own(const char *k) { if (k && g_env_owned_n < 64) snprintf(g_env_owned[g_env_owned_n++], sizeof g_env_owned[0], "%s", k); }
/* Like host_setenv_if_unset, and remembers only the keys this host actually set (never a user's own variable). */
static void env_set_if_unset(const char *k, const char *v) {
    if (!v || !*v || getenv(k)) return;
    host_setenv_if_unset(k, v);
    env_own(k);
}
static void bridge_psprecomp_env(void) {
    /* face buttons by position, even under Steam (which asks SDL to go by label): "confirm auto" decides by the controller's family */
#ifdef _WIN32
    _putenv_s("SDL_GAMECONTROLLER_USE_BUTTON_LABELS", "0");
#else
    setenv("SDL_GAMECONTROLLER_USE_BUTTON_LABELS", "0", 1);
#endif
    for (size_t i = 0; i < sizeof g_bridge_map / sizeof *g_bridge_map; i++) {
        const char *v = getenv(g_bridge_map[i].metro);
        if (v && *v) env_set_if_unset(g_bridge_map[i].psp, v);
    }
    env_set_if_unset("EMOTIONALSENSE_HOST_TICK_US", "2000");   /* Metro: 2 ms host tick; P3 keeps its 400 us default */
}

/* Library mode: undo only the variables this host set, so another game starts clean without dropping the user's environment. */
#ifdef METRO_SHELL_LIB
static void host_unsetenv_bridged(void) {
    for (int i = 0; i < g_env_owned_n; i++) host_unsetenv(g_env_owned[i]);
    g_env_owned_n = 0;
}
#endif

/* ---- Renderer report (<data>/logs/renderer.log) ---- */

static char g_rep_home[512];

static void rep_emit(char c, void *ctx) {
    char **p = (char **)ctx;
    if (p[0] < p[1]) *p[0]++ = c;
}

static size_t rep_append(char *buf, size_t cap, size_t n, const char *s) {
    while (*s && n + 1 < cap) {
        size_t len = strcspn(s, "\n");
        char *p[2] = { buf + n, buf + cap - 1 };
        es_scrub(s, len, g_rep_home, rep_emit, p);
        if (p[0] < p[1] && s[len] == '\n') *p[0]++ = '\n';
        *p[0] = 0;
        n = (size_t)(p[0] - buf);
        s += len + (s[len] == '\n');
    }
    return n;
}

static void write_renderer_report(const char *data, const char *requested, const char *result) {
    static char buf[32768];
    const char *home =
#ifdef _WIN32
        getenv("USERPROFILE");
#else
        getenv("HOME");
#endif
    if (home && strlen(home) > 2 && strlen(home) < sizeof g_rep_home)
        snprintf(g_rep_home, sizeof g_rep_home, "%s", home);
    time_t t = time(NULL);
    char ts[64] = "?";
    struct tm *tm = localtime(&t);
    if (tm) strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", tm);
    char head[512];
    snprintf(head, sizeof head,
             "EmotionalSense-Metro renderer report\n"
             "edition: %s (%s)\n"
             "version: %s (psprecomp %s)\n"
             "time: %s\n"
             "requested: %s\n"
             "result: %s\n",
             METRO_EDITION_KEY, METRO_DISC_ID,
             EMOTIONALSENSE_METRO_VERSION_FULL, EMOTIONALSENSE_METRO_PSPRECOMP,
             ts, requested, result);
    size_t n = rep_append(buf, sizeof buf, 0, head);
    n = rep_append(buf, sizeof buf, n, psp_report_text());
    char dir[1100], path[1200];
    snprintf(dir, sizeof dir, "%s/logs", data);
    host_mkdir(dir);
    snprintf(path, sizeof path, "%s/renderer.log", dir);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(buf, 1, n, f); fclose(f); }
}

/* EMOTIONALSENSE_METRO_TRACE_SCENE=1: logs every change of the scene word (bring-up of an edition); =2 also logs the scene object's
 * vtable and its bytes +0x80..+0xDF whenever they change (to find the byte that tells the title proper from the mode list). */
static void trace_scene_tick(uint64_t vb) {
#ifdef METRO_SCENE_WORD
    static int enabled = -1;
    static uint32_t last = ~0u;
    if (enabled < 0) {
        const char *e = getenv("EMOTIONALSENSE_METRO_TRACE_SCENE");
        enabled = (e && *e && strcmp(e, "0") != 0) ? (atoi(e) >= 2 ? 2 : 1) : 0;
    }
    if (!enabled) return;
    if (enabled == 2) {
        enum { N = 0x400 };
        static uint8_t prev[N];
        static uint32_t prev_app;
        uint32_t app = psp_read32(METRO_APP_PTR);
        if (app >= 0x08000000u && app < 0x0A000000u && psp_mem_ptr(app, N)) {
            char d[1024];
            int n = 0, k = 0;
            for (int i = 0; i < N; i++) {
                uint8_t c = psp_read8(app + (uint32_t)i);
                if (app == prev_app && c != prev[i] && k < 12) { n += snprintf(d + n, sizeof d - (size_t)n, " +0x%X:%02x>%02x", i, prev[i], c); k++; }
                prev[i] = c;
            }
            if (app != prev_app || k)
                psp_log("scene-obj: vb=%llu app=0x%08X vtable=0x%08X%s\n", (unsigned long long)vb, app, psp_read32(app), app != prev_app ? " (new)" : (k ? d : ""));
            prev_app = app;
        }
    }
    uint32_t sc = psp_read32(METRO_SCENE_WORD);
    if (sc != last) {
        psp_log("scene: vb=%llu %u -> %u (app 0x%08X)\n", (unsigned long long)vb, last, sc, psp_read32(METRO_APP_PTR));
        last = sc;
    }
#else
    (void)vb;
#endif
}

/* EMOTIONALSENSE_METRO_PEEK="<item>,<item>,...": every 30 vblanks logs `peek:` with the u32 at each item (bring-up of an edition, to
 * find and check offsets). An item is a hex guest address "1403E4" or a pointer chain "*1403D8+2E7B8+256C" (read32 at the first
 * address, then add each offset; the u32 at the final address is logged). */
/* EMOTIONALSENSE_METRO_COUNT_FN="<hex fn>,<hex fn>": (trace build only) entries of each guest function per 30 vblanks, logged with the peeks. */
static uint32_t g_cnt_fn[4];
static unsigned g_cnt_n[4];
static void count_fn_hit(uint32_t addr) { for (int i = 0; i < 4; i++) if (g_cnt_fn[i] == addr) g_cnt_n[i]++; }
static void count_fn_init(void) {
    const char *c = getenv("EMOTIONALSENSE_METRO_COUNT_FN");
    for (int i = 0; c && *c && i < 4; i++) {
        char *e;
        g_cnt_fn[i] = (uint32_t)strtoul(c, &e, 16);
        psp_trace_watch_add(g_cnt_fn[i], count_fn_hit);
        c = *e == ',' ? e + 1 : e;
    }
}
static void count_fn_log(uint64_t vb) {
    if (!g_cnt_fn[0] || vb % 30) return;
    psp_log("count: vb=%llu", (unsigned long long)vb);
    for (int i = 0; i < 4 && g_cnt_fn[i]; i++) { psp_log(" %X=%u", g_cnt_fn[i], g_cnt_n[i]); g_cnt_n[i] = 0; }
    psp_log("\n");
}

/* EMOTIONALSENSE_METRO_HLE_THREAD=<uid dec>: the firmware calls of that guest thread by name, per 30 vblanks (study aid, R50). */
static unsigned g_hle_uid; static struct { const char *n; unsigned u, c; } g_hle_tab[160];
static void hle_thread_hook(uint32_t nid, const char *name) {
    (void)nid;
    unsigned u = psp_threadman_current_uid();
    if (!name || (g_hle_uid != 1 && u != g_hle_uid)) return; /* uid 1 = every thread */
    for (int i = 0; i < 160; i++) { if (g_hle_tab[i].n == name && g_hle_tab[i].u == u) { g_hle_tab[i].c++; return; } if (!g_hle_tab[i].n) { g_hle_tab[i].n = name; g_hle_tab[i].u = u; g_hle_tab[i].c = 1; return; } }
}
static void hle_thread_log(uint64_t vb) {
    if (!g_hle_uid || vb % 30) return;
    psp_log("hlethread: vb=%llu", (unsigned long long)vb);
    for (int i = 0; i < 160 && g_hle_tab[i].n; i++) { if (g_hle_tab[i].c) psp_log(" %s@%x=%u", g_hle_tab[i].n, g_hle_tab[i].u, g_hle_tab[i].c); g_hle_tab[i].c = 0; }
    psp_log("\n");
}

static void trace_peek_tick(uint64_t vb) {
    count_fn_log(vb);
    hle_thread_log(vb);
    /* EMOTIONALSENSE_METRO_POKE="<hex addr>:<hex u32>:<vblank>": writes that word once at that vblank (to test an option without the menu; several specs separated by ";"). */
    static const char *poke = (const char *)-1;
    if (poke == (const char *)-1) poke = getenv("EMOTIONALSENSE_METRO_POKE");
    unsigned long pa, pv, pb;
    for (const char *q = poke; q && *q; q = strchr(q, ';') ? strchr(q, ';') + 1 : NULL) /* several, separated by ';' */
        if (sscanf(q, "%lx:%lx:%lu", &pa, &pv, &pb) == 3 && (vb == pb || (vb > pb && strstr(q, ":*") && strstr(q, ":*") < (strchr(q, ';') ? strchr(q, ';') : q + strlen(q)))) && psp_mem_ptr((uint32_t)pa, 4)) psp_write32((uint32_t)pa, (uint32_t)pv);
    /* EMOTIONALSENSE_METRO_MEMDUMP="<hex addr>:<hex len>:<vblank>:<file>": writes that guest range to the file once, at that vblank. */
    static const char *dump = (const char *)-1;
    if (dump == (const char *)-1) dump = getenv("EMOTIONALSENSE_METRO_MEMDUMP");
    unsigned long da, dl, dv;
    int dp = 0;
    if (dump && sscanf(dump, "%lx:%lx:%lu:%n", &da, &dl, &dv, &dp) == 3 && dp && vb == dv && psp_mem_ptr((uint32_t)da, (uint32_t)dl)) {
        FILE *f = fopen(dump + dp, "wb");
        if (f) { fwrite(psp_mem_ptr((uint32_t)da, (uint32_t)dl), 1, dl, f); fclose(f); }
    }
    /* EMOTIONALSENSE_METRO_MEMDUMP_EVERY="<hex addr>:<hex len>:<first vb>:<last vb>:<step>:<file prefix>": the same range every <step> vblanks, to <prefix>_<vb>.bin (study aid). */
    static const char *every = (const char *)-1;
    if (every == (const char *)-1) every = getenv("EMOTIONALSENSE_METRO_MEMDUMP_EVERY");
    unsigned long ea, el, ev0, ev1, es;
    int ep = 0;
    if (every && sscanf(every, "%lx:%lx:%lu:%lu:%lu:%n", &ea, &el, &ev0, &ev1, &es, &ep) == 5 && ep && es && vb >= ev0 && vb <= ev1 && (vb - ev0) % es == 0 && psp_mem_ptr((uint32_t)ea, (uint32_t)el)) {
        char fn[512];
        snprintf(fn, sizeof fn, "%s_%llu.bin", every + ep, (unsigned long long)vb);
        FILE *f = fopen(fn, "wb");
        if (f) { fwrite(psp_mem_ptr((uint32_t)ea, (uint32_t)el), 1, el, f); fclose(f); }
    }
    static const char *spec = (const char *)-1;
    if (spec == (const char *)-1) spec = getenv("EMOTIONALSENSE_METRO_PEEK");
    if (!spec || !*spec || vb % 30) return;
    char line[512];
    int n = snprintf(line, sizeof line, "peek: vb=%llu", (unsigned long long)vb);
    for (const char *p = spec; *p && n < (int)sizeof line - 24;) {
        int deref = *p == '*';
        p += deref;
        char *end;
        uint32_t a = (uint32_t)strtoul(p, &end, 16);
        const char *item = p;
        if (deref) a = psp_mem_ptr(a, 4) ? psp_read32(a) : 0;
        for (p = end; *p == '+'; p = end) a += (uint32_t)strtoul(p + 1, &end, 16);
        n += snprintf(line + n, sizeof line - (size_t)n, " %.*s=%08X", (int)(end - item), item, psp_mem_ptr(a, 4) ? psp_read32(a) : 0xFFFFFFFFu);
        p = *end == ',' ? end + 1 : end;
    }
    psp_log("%s\n", line);
}

#if METRO_HAS_RESPECT
static void trace_respect_tick(uint64_t vb) {
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("EMOTIONALSENSE_METRO_TRACE_RESPECT");
        enabled = (e && *e && strcmp(e, "0") != 0) ? 1 : 0;
    }
    if (!enabled) return;

    uint32_t scene = psp_read32(METRO_SCENE_WORD);
    if (scene != METRO_SCENE_MAINGAME) return;
    uint32_t app = psp_read32(METRO_APP_PTR);
    if (app < 0x08000000u || app >= 0x0A000000u) return;

    uint32_t panel = app + METRO_MG_OFF_PANEL;
    uint32_t fever = app + METRO_MG_OFF_FEVER;
    uint32_t judge = app + METRO_MG_OFF_JUDGE;
    uint32_t sp_state = psp_read32(app + METRO_MG_OFF_SP_STATE);
    uint8_t  mode = psp_read8(METRO_GAME_MODE_BYTE);
    uint8_t  opt_spd = psp_read8(METRO_OPT_SPEED_BYTE);
    uint32_t panel_idx = psp_read32(panel + METRO_PANEL_OFF_SPEED_IDX);
    uint32_t tgt_bits = psp_read32(panel + METRO_PANEL_OFF_TGT_SPEED);
    uint32_t cur_bits = psp_read32(panel + METRO_PANEL_OFF_CUR_SPEED);
    uint32_t bpm_bits = psp_read32(app + METRO_MG_OFF_BPM_BASE);
    float tgt = 0.f, cur = 0.f, bpm = 0.f;
    memcpy(&tgt, &tgt_bits, 4);
    memcpy(&cur, &cur_bits, 4);
    memcpy(&bpm, &bpm_bits, 4);

    uint8_t f_dis = psp_read8(fever + METRO_FEVER_OFF_DISABLED);
    uint8_t f_auto = psp_read8(fever + METRO_FEVER_OFF_AUTO);
    uint8_t f_nos = psp_read8(fever + METRO_FEVER_OFF_NO_SPEEDUP);
    uint8_t f_rdy = psp_read8(fever + METRO_FEVER_OFF_READY);
    uint8_t f_act = psp_read8(fever + METRO_FEVER_OFF_ACTIVE);
    uint8_t f_lvl = psp_read8(fever + METRO_FEVER_OFF_LEVEL);
    uint16_t f_cur = psp_read16(fever + METRO_FEVER_OFF_GAUGE_CUR);
    uint16_t f_max = psp_read16(fever + METRO_FEVER_OFF_GAUGE_MAX);

    uint32_t j_score = psp_read32(judge + METRO_JUDGE_OFF_SCORE);
    uint32_t counts[14];
    for (int i = 0; i < 14; i++) counts[i] = psp_read32(judge + METRO_JUDGE_OFF_COUNTS + (uint32_t)(i * 4));
    uint64_t j_sum = 0;
    uint32_t j_tot = 0;
    uint32_t r_score = metro_score_calc_counts(counts, &j_sum, &j_tot);

    static uint32_t p_sp = ~0u, p_pidx = ~0u, p_tgt = ~0u, p_jscore = ~0u, p_jtot = ~0u;
    static uint8_t  p_opt = 0xFF, p_fauto = 0xFF, p_fnos = 0xFF, p_frdy = 0xFF, p_fact = 0xFF, p_flvl = 0xFF;
    if (sp_state != p_sp || opt_spd != p_opt || panel_idx != p_pidx || tgt_bits != p_tgt ||
        f_auto != p_fauto || f_nos != p_fnos || f_rdy != p_frdy || f_act != p_fact || f_lvl != p_flvl ||
        j_score != p_jscore || j_tot != p_jtot) {
        psp_log("respect_trace: vb=%llu mode=%u sp=%u bpm=%.2f opt=%u pidx=%u tgt=%.4f cur=%.4f "
                "fev(dis=%u auto=%u nos=%u rdy=%u act=%u lvl=%u %u/%u) score(judge=%u respect=%u tot=%u)\n",
                (unsigned long long)vb, (unsigned)mode, sp_state, (double)bpm,
                (unsigned)opt_spd, panel_idx, (double)tgt, (double)cur,
                (unsigned)f_dis, (unsigned)f_auto, (unsigned)f_nos, (unsigned)f_rdy,
                (unsigned)f_act, (unsigned)f_lvl, (unsigned)f_cur, (unsigned)f_max,
                j_score, r_score, j_tot);
        p_sp = sp_state; p_opt = opt_spd; p_pidx = panel_idx; p_tgt = tgt_bits;
        p_fauto = f_auto; p_fnos = f_nos; p_frdy = f_rdy; p_fact = f_act; p_flvl = f_lvl;
        p_jscore = j_score; p_jtot = j_tot;
    }
}

#else
static void trace_respect_tick(uint64_t vb) { (void)vb; }
#endif

static int parse_mode_respect(const char *v, const char *opt_name, int *out) {
    if (!v || !*v) return 0;
    if (!strcmp(v, "original")) { *out = 0; return 1; }
    if (!strcmp(v, "respect"))  { *out = 1; return 1; }
    psp_log("emotionalsense-metro: ignoring invalid %s value '%s' (expected original|respect)\n", opt_name, v);
    return 0;
}

static const char *const judgment_names[] = { "original", "portable3", "respect" };

static int parse_judgment(const char *v, const char *opt_name, int *out) {
    if (!v || !*v) return 0;
    for (int i = 0; i < 3; i++)
        if (!strcmp(v, judgment_names[i])) { *out = i; return 1; }
    psp_log("emotionalsense-metro: ignoring invalid %s value '%s' (expected original|portable3|respect)\n", opt_name, v);
    return 0;
}

static int parse_on_off(const char *v, const char *opt_name, int *out) {
    if (!v || !*v) return 0;
    if (!strcmp(v, "on")  || !strcmp(v, "1") || !strcmp(v, "true"))  { *out = 1; return 1; }
    if (!strcmp(v, "off") || !strcmp(v, "0") || !strcmp(v, "false")) { *out = 0; return 1; }
    psp_log("emotionalsense-metro: ignoring invalid %s value '%s' (expected on|off)\n", opt_name, v);
    return 0;
}

static int parse_button_style(const char *v, const char *opt_name, int *out) {
    if (!v || !*v) return 0;
    if (!strcmp(v, "auto"))        { *out = METRO_BTN_AUTO; return 1; }
    if (!strcmp(v, "playstation")) { *out = METRO_BTN_PLAYSTATION; return 1; }
    if (!strcmp(v, "xbox"))        { *out = METRO_BTN_XBOX; return 1; }
    if (!strcmp(v, "steamdeck"))   { *out = METRO_BTN_STEAMDECK; return 1; }
    if (!strcmp(v, "nintendo"))    { *out = METRO_BTN_NINTENDO; return 1; }
    if (!strcmp(v, "keyboard"))    { *out = METRO_BTN_KEYBOARD; return 1; }
    psp_log("emotionalsense-metro: ignoring invalid %s value '%s' (expected auto|playstation|xbox|steamdeck|nintendo|keyboard)\n", opt_name, v);
    return 0;
}

/* Black Square play options: "original" (0) or the one alternative (1). */
static int parse_alt(const char *v, const char *opt_name, const char *alt, int *out) {
    if (!v || !*v) return 0;
    if (!strcmp(v, "original")) { *out = 0; return 1; }
    if (!strcmp(v, alt))        { *out = 1; return 1; }
    psp_log("emotionalsense-metro: ignoring invalid %s value '%s' (expected original|%s)\n", opt_name, v, alt);
    return 0;
}

static int parse_confirm_mode(const char *v, const char *opt_name, int *out) {
    if (!v || !*v) return 0;
    if (!strcmp(v, "circle")) { *out = 0; return 1; }
    if (!strcmp(v, "cross"))  { *out = 1; return 1; }
    /* "original" was the default an older launcher saved: it is not a choice of the player's */
    if (!strcmp(v, "auto") || !strcmp(v, "original")) { *out = 2; return 1; }
    psp_log("emotionalsense-metro: ignoring invalid %s value '%s' (expected auto|cross|circle)\n", opt_name, v);
    return 0;
}

static int parse_tex_filter(const char *v, const char *opt_name, int *out) {
    if (!v || !*v) return 0;
    if (!strcmp(v, "off") || !strcmp(v, "0")) { *out = 0; return 1; }
    if (!strcmp(v, "lanczos"))                { *out = 1; return 1; }
    psp_log("emotionalsense-metro: ignoring invalid %s value '%s' (expected off|lanczos)\n", opt_name, v);
    return 0;
}

/* --compress-textures: files the button rules repaint (buttons.c) stay PNG; EMOTIONALSENSE_KEEP_PNG adds more keys (one hex key a line). */
static uint64_t g_keep_png[512];
static int g_keep_png_n;
static void keep_png_load(const char *path) {
    FILE *f = path && *path ? fopen(path, "rb") : NULL;
    char ln[64];
    while (f && g_keep_png_n < 512 && fgets(ln, sizeof ln, f)) {
        char *end;
        unsigned long long k = strtoull(ln, &end, 16);
        if (end != ln) g_keep_png[g_keep_png_n++] = (uint64_t)k;
    }
    if (f) fclose(f);
}
static int keep_png_skip(uint64_t key) {
    for (int i = 0; i < g_keep_png_n; i++) if (g_keep_png[i] == key) return 1;
    return psp_render_glyph_key(key);
}

#ifdef METRO_SHELL_LIB
METRO_EXPORT int metro_game_run(metro_shell_api *shell, int argc, char **argv) {
#else
static int metro_run(metro_shell_api *shell, int argc, char **argv);
int main(int argc, char **argv) { return metro_run(NULL, argc, argv); }
static int metro_run(metro_shell_api *shell, int argc, char **argv) {
#endif
    static char data[1024], cfgdir[1024], elf[1200], ms[1200];
    const char *cfg_arg = NULL;
    int ended_by_frames = 0, ended_by_title = 0, ended_by_switch = 0;
    metro_switch_enabled = shell ? shell->switch_enabled : 0;
    metro_link_from = shell ? shell->link_from : 0;
    {
        const char *skip_env = getenv("EMOTIONALSENSE_METRO_SKIP_OPENING");
        metro_skip_opening = shell ? shell->skip_opening : (skip_env && !strcmp(skip_env, "1"));
    }
    metro_shell_mode = shell != NULL && shell->window != NULL;   /* --nowindow (tools, routes): the executable's behaviour, restart leaves with 76 */
    uint64_t title_vb = 0;
    if (shell) shell->start_s = host_monotonic_seconds();
    host_stdio_init();
    g_keep_png_n = 0;
    memset(g_cnt_fn, 0, sizeof g_cnt_fn);
    memset(g_cnt_n, 0, sizeof g_cnt_n);
    g_hle_uid = 0;
    memset(g_hle_tab, 0, sizeof g_hle_tab);
    g_env_owned_n = 0;
    bridge_psprecomp_env();
    setvbuf(stdout, NULL, _IOLBF, 0);

    const char *capture_path = NULL;
    const char *renderer = getenv("EMOTIONALSENSE_METRO_RENDERER");
    const char *fullscreen = getenv("EMOTIONALSENSE_METRO_FULLSCREEN");
    const char *internal_env = getenv("EMOTIONALSENSE_METRO_INTERNAL_SCALE");
    const char *speed_arg = getenv("EMOTIONALSENSE_METRO_SPEED");
    const char *fever_arg = getenv("EMOTIONALSENSE_METRO_FEVER");
    const char *score_arg = getenv("EMOTIONALSENSE_METRO_SCORE");
    const char *judgment_arg = getenv("EMOTIONALSENSE_METRO_JUDGMENT");
    const char *unlock_arg = getenv("EMOTIONALSENSE_METRO_UNLOCK_ALL");
    const char *buttons_arg = getenv("EMOTIONALSENSE_METRO_BUTTONS");
    const char *confirm_arg = getenv("EMOTIONALSENSE_METRO_CONFIRM");
    const char *analog_arg = getenv("EMOTIONALSENSE_METRO_ANALOG_INTRO");
    const char *keymatch_arg = getenv("EMOTIONALSENSE_METRO_KEY_MATCH");
    const char *green_arg = getenv("EMOTIONALSENSE_METRO_GREEN_NOTES");
    const char *hfps_arg = getenv("EMOTIONALSENSE_METRO_HIGH_FPS");
    const char *vrr_arg = getenv("EMOTIONALSENSE_METRO_VRR");
    if (!vrr_arg || !*vrr_arg) vrr_arg = getenv("EMOTIONALSENSE_VRR");
    const char *tex_pack_arg = getenv("EMOTIONALSENSE_METRO_TEX_PACK");
    const char *tex_dump_arg = getenv("EMOTIONALSENSE_METRO_TEX_DUMP");
    const char *tex_filter_arg = getenv("EMOTIONALSENSE_METRO_TEX_FILTER");
    const char *audio_buf_arg = getenv("EMOTIONALSENSE_METRO_AUDIO_BUF");
    const char *audio_offset_arg = getenv("EMOTIONALSENSE_METRO_AUDIO_OFFSET");
    const char *video_offset_arg = getenv("EMOTIONALSENSE_METRO_VIDEO_OFFSET");
    const char *cal_env = getenv("EMOTIONALSENSE_METRO_CALIBRATE");
    int calibrate_flag = (cal_env && *cal_env && strcmp(cal_env, "0") != 0) ? 1 : 0;
    const char *compress_dir = NULL;
    int verbose_flag = 0;
    int scale = 0, max_frames = 0, target_fps = -1, internal_scale = -1;   /* -1 unset: 1x; 0: auto */
    if (internal_env && *internal_env) internal_scale = atoi(internal_env);
    {
        const char *lg = getenv("EMOTIONALSENSE_METRO_LOG");
        if (lg && *lg && strcmp(lg, "0")) { psp_log_enable(1); verbose_flag = 1; }
    }

    const char *edition = METRO_EDITION_KEY;
    const char *ms_arg = getenv("EMOTIONALSENSE_METRO_MS");
    default_data_dir(data, sizeof data);

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--data") && i + 1 < argc)                snprintf(data, sizeof data, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--config") && i + 1 < argc)         cfg_arg = argv[++i];   /* where launcher.json lives (the launcher's root; default: --data) */
        else if (!strcmp(argv[i], "--edition") && i + 1 < argc)        edition = argv[++i];
        else if (!strcmp(argv[i], "--ms") && i + 1 < argc)             ms_arg = argv[++i];
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc)          scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--internal-scale") && i + 1 < argc) internal_scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc)         max_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--capture") && i + 1 < argc)        capture_path = argv[++i];
        else if (!strcmp(argv[i], "--renderer") && i + 1 < argc)       renderer = argv[++i];
        else if (!strcmp(argv[i], "--fps") && i + 1 < argc)            target_fps = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--fullscreen") && i + 1 < argc)     fullscreen = argv[++i];
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc)          speed_arg = argv[++i];
        else if (!strcmp(argv[i], "--fever") && i + 1 < argc)          fever_arg = argv[++i];
        else if (!strcmp(argv[i], "--score") && i + 1 < argc)          score_arg = argv[++i];
        else if (!strcmp(argv[i], "--judgment") && i + 1 < argc)       judgment_arg = argv[++i];
        else if (!strcmp(argv[i], "--unlock-all") && i + 1 < argc)     unlock_arg = argv[++i];
        else if (!strcmp(argv[i], "--buttons") && i + 1 < argc)        buttons_arg = argv[++i];
        else if (!strcmp(argv[i], "--confirm") && i + 1 < argc)        confirm_arg = argv[++i];
        else if (!strcmp(argv[i], "--analog-intro") && i + 1 < argc)   analog_arg = argv[++i];
        else if (!strcmp(argv[i], "--key-match") && i + 1 < argc)      keymatch_arg = argv[++i];
        else if (!strcmp(argv[i], "--green-notes") && i + 1 < argc)    green_arg = argv[++i];
        else if (!strcmp(argv[i], "--high-fps") && i + 1 < argc)       hfps_arg = argv[++i];
        else if (!strcmp(argv[i], "--vrr") && i + 1 < argc)            vrr_arg = argv[++i];
        else if (!strcmp(argv[i], "--tex-pack") && i + 1 < argc)       tex_pack_arg = argv[++i];
        else if (!strcmp(argv[i], "--tex-dump") && i + 1 < argc)       tex_dump_arg = argv[++i];
        else if (!strcmp(argv[i], "--tex-filter") && i + 1 < argc)     tex_filter_arg = argv[++i];
        else if (!strcmp(argv[i], "--compress-textures") && i + 1 < argc) compress_dir = argv[++i];
        else if (!strcmp(argv[i], "--audio-buf") && i + 1 < argc)      audio_buf_arg = argv[++i];
        else if (!strcmp(argv[i], "--audio-offset") && i + 1 < argc)   audio_offset_arg = argv[++i];
        else if (!strcmp(argv[i], "--video-offset") && i + 1 < argc)   video_offset_arg = argv[++i];
        else if (!strcmp(argv[i], "--calibrate"))                      calibrate_flag = 1;
        else if (!strcmp(argv[i], "--verbose") || !strcmp(argv[i], "-v")) { psp_log_enable(1); verbose_flag = 1; }
        else if (!strcmp(argv[i], "--version") || !strcmp(argv[i], "-V")) {
            printf("emotionalsense-metro %s (edition %s, psprecomp %s)\n",
                   EMOTIONALSENSE_METRO_VERSION_FULL, METRO_EDITION_KEY, EMOTIONALSENSE_METRO_PSPRECOMP);
            return 0;
        }
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            printf("usage: %s [--data <dir>] [--ms <dir>] [--edition %s] [--config <dir>] [--scale N] [--internal-scale N|0=auto] "
                   "[--renderer vulkan|software|null] [--fps N] [--frames N] [--capture file.ppm] "
                   "[--fullscreen 1|0|auto] [--speed original|respect] [--fever original|respect] "
                   "[--score original|respect] [--judgment original|portable3|respect] [--unlock-all on|off] "
                   "[--buttons auto|playstation|xbox|steamdeck|nintendo|keyboard] [--confirm auto|cross|circle] "
                   "[--analog-intro original|skip] [--key-match original|strict] [--green-notes original|normal] (Black Square) "
                   "[--high-fps auto|off|on|75|90|120|144|...] [--vrr auto|on|off] "
                   "[--tex-pack off|on|dir] [--tex-dump dir] [--tex-filter off|lanczos] [--compress-textures <dir>] "
                   "[--audio-buf auto|low|normal|high|ms] [--audio-offset -200..300] [--video-offset -200..200] [--calibrate] [--verbose] [--version]\n",
                   argv[0], METRO_EDITION_KEY);
            return 0;
        }
    }

    if (strcmp(edition, METRO_EDITION_KEY)) {
        psp_fatal("emotionalsense-metro: this build is for edition %s, not %s\n", METRO_EDITION_KEY, edition);
        return 1;
    }

    if (compress_dir) {
        metro_buttons_init();
        int failed = 0;
        keep_png_load(getenv("EMOTIONALSENSE_KEEP_PNG"));
        const int n = psp_tex_compress_dir(compress_dir, PSP_TEXFMT_BC7, 0, keep_png_skip, &failed);
        printf("compressed %d, failed %d\n", n, failed);
        return n < 0 || failed ? 1 : 0;
    }

    snprintf(cfgdir, sizeof cfgdir, "%s", cfg_arg ? cfg_arg : data);

    /* Optional Respect features: default original; precedence CLI > env > launcher.json > original. */
    const char *tex_model = "avideo4";
    int hfps_mode = -1, hfps_rate = 0; /* default: auto */
    int tex_filter = 0;
    static char hfps_str[32];       /* the high_fps text the game started with, for the options dialog */
    static char tex_pack_val[1024] = "off";
    static char tex_pack_json[8];
    static char vrr_val[8] = "auto";
    static char audio_buf_val[32] = "auto";
    hfps_str[0] = 0; snprintf(tex_pack_val, sizeof tex_pack_val, "off"); snprintf(audio_buf_val, sizeof audio_buf_val, "auto");
    {
        char jval[1024];
        metro_speed_respect = 0;
        metro_fever_respect = 0;
        metro_score_respect = 0;
        metro_judgment = 0;
        metro_unlock_all = 1;
        metro_buttons_style = METRO_BTN_AUTO;
        metro_confirm_mode = 2;
        metro_bs_analog_skip = metro_bs_key_strict = metro_bs_green_normal = 0;
        if (es_json_get(cfgdir, "speed", jval, (int)sizeof jval)) parse_mode_respect(jval, "launcher.json:speed", &metro_speed_respect);
        if (es_json_get(cfgdir, "fever", jval, (int)sizeof jval)) parse_mode_respect(jval, "launcher.json:fever", &metro_fever_respect);
        if (es_json_get(cfgdir, "score", jval, (int)sizeof jval)) parse_mode_respect(jval, "launcher.json:score", &metro_score_respect);
        if (es_json_get(cfgdir, "judgment", jval, (int)sizeof jval)) parse_judgment(jval, "launcher.json:judgment", &metro_judgment);
        if (es_json_get(cfgdir, "unlock_all", jval, (int)sizeof jval)) parse_on_off(jval, "launcher.json:unlock_all", &metro_unlock_all);
        if (es_json_get(cfgdir, "buttons", jval, (int)sizeof jval)) parse_button_style(jval, "launcher.json:buttons", &metro_buttons_style);
        if (es_json_get(cfgdir, "confirm", jval, (int)sizeof jval)) parse_confirm_mode(jval, "launcher.json:confirm", &metro_confirm_mode);
        if (es_json_get(cfgdir, "key_match", jval, (int)sizeof jval)) parse_alt(jval, "launcher.json:key_match", "strict", &metro_bs_key_strict);
        if (es_json_get(cfgdir, "green_notes", jval, (int)sizeof jval)) parse_alt(jval, "launcher.json:green_notes", "normal", &metro_bs_green_normal);
        if (es_json_get(cfgdir, "high_fps", jval, (int)sizeof jval) && !metro_hfps_parse(jval, &hfps_mode, &hfps_rate)) {
            psp_log("emotionalsense-metro: ignoring invalid launcher.json:high_fps value '%s'\n", jval);
        } else if (jval[0]) snprintf(hfps_str, sizeof hfps_str, "%s", jval);
        if (es_json_get(cfgdir, "vrr", jval, (int)sizeof jval) && jval[0]) snprintf(vrr_val, sizeof vrr_val, "%s", jval);
        if (es_json_get(cfgdir, "tex_pack", jval, (int)sizeof jval) && jval[0]) {
            snprintf(tex_pack_val, sizeof tex_pack_val, "%s", jval);
            if (!strcmp(jval, "auto") || !strcmp(jval, "on") || !strcmp(jval, "off"))
                snprintf(tex_pack_json, sizeof tex_pack_json, "%s", jval);
        }
        if (es_json_get(cfgdir, "tex_model", jval, (int)sizeof jval) && !strcmp(jval, "dat2")) tex_model = "dat2";
        if (es_json_get(cfgdir, "tex_filter", jval, (int)sizeof jval)) parse_tex_filter(jval, "launcher.json:tex_filter", &tex_filter);
        if (es_json_get(cfgdir, "audio_buf", jval, (int)sizeof jval) && jval[0]) {
            snprintf(audio_buf_val, sizeof audio_buf_val, "%s", jval);
        }
        parse_mode_respect(speed_arg, "--speed", &metro_speed_respect);
        parse_mode_respect(fever_arg, "--fever", &metro_fever_respect);
        parse_mode_respect(score_arg, "--score", &metro_score_respect);
        parse_judgment(judgment_arg, "--judgment", &metro_judgment);
        parse_on_off(unlock_arg, "--unlock-all", &metro_unlock_all);
        parse_button_style(buttons_arg, "--buttons", &metro_buttons_style);
        parse_confirm_mode(confirm_arg, "--confirm", &metro_confirm_mode);
        metro_confirm_cross = metro_confirm_mode != 0;    /* auto: until the controller is known (buttons.c) */
        /* shortcut: the analog-opening skip is hidden until stable (Round 44): only the CLI/env test aid, never launcher.json or the dialog */
        parse_alt(analog_arg, "--analog-intro", "skip", &metro_bs_analog_skip);
        parse_alt(keymatch_arg, "--key-match", "strict", &metro_bs_key_strict);
        parse_alt(green_arg, "--green-notes", "normal", &metro_bs_green_normal);
        if (hfps_arg && *hfps_arg && !metro_hfps_parse(hfps_arg, &hfps_mode, &hfps_rate)) {
            psp_log("emotionalsense-metro: ignoring invalid --high-fps value '%s'\n", hfps_arg);
        } else if (hfps_arg && *hfps_arg) snprintf(hfps_str, sizeof hfps_str, "%s", hfps_arg);
        if (vrr_arg && *vrr_arg) snprintf(vrr_val, sizeof vrr_val, "%s", vrr_arg);
        if (tex_pack_arg && *tex_pack_arg) {
            snprintf(tex_pack_val, sizeof tex_pack_val, "%s", tex_pack_arg);
        }
        parse_tex_filter(tex_filter_arg, "--tex-filter", &tex_filter);
        if (audio_buf_arg && *audio_buf_arg) {
            snprintf(audio_buf_val, sizeof audio_buf_val, "%s", audio_buf_arg);
        }
        metro_audio_offset_ms = 0;
        if (es_json_get(cfgdir, "audio_offset", jval, (int)sizeof jval) && !metro_audio_offset_parse(jval, &metro_audio_offset_ms))
            psp_log("emotionalsense-metro: ignoring invalid launcher.json:audio_offset value '%s'\n", jval);
        if (audio_offset_arg && *audio_offset_arg && !metro_audio_offset_parse(audio_offset_arg, &metro_audio_offset_ms)) {
            metro_audio_offset_ms = 0;
            psp_log("emotionalsense-metro: ignoring invalid --audio-offset value '%s', using 0\n", audio_offset_arg);
        }
        metro_video_offset_ms = 0;
        if (es_json_get(cfgdir, "video_offset", jval, (int)sizeof jval) && !metro_video_offset_parse(jval, &metro_video_offset_ms))
            psp_log("emotionalsense-metro: ignoring invalid launcher.json:video_offset value '%s'\n", jval);
        if (video_offset_arg && *video_offset_arg && !metro_video_offset_parse(video_offset_arg, &metro_video_offset_ms)) {
            metro_video_offset_ms = 0;
            psp_log("emotionalsense-metro: ignoring invalid --video-offset value '%s', using 0\n", video_offset_arg);
        }
    }
#if !METRO_HAS_FEVER
    metro_fever_respect = 0;   /* the BS native Auto Fever is unreliable: accepted but inert here (launcher, shell extras, CLI/env) */
#endif
    env_set_if_unset("EMOTIONALSENSE_AUDIO_BUF_MS", audio_buf_val);
    psp_render_tex_upscale = tex_filter;
    if (tex_dump_arg && *tex_dump_arg) {
        host_mkdir(tex_dump_arg);
        env_set_if_unset("EMOTIONALSENSE_TEX_DUMP", tex_dump_arg);
    }
    /* "auto": the pack of the chosen model is used when it has textures and no build was left half way */
    char model_dir[1200];
    metro_pack_dir(data, tex_model, model_dir, sizeof model_dir);
    if (!strcmp(tex_pack_val, "auto"))
        snprintf(tex_pack_val, sizeof tex_pack_val, "%s", metro_pack_ready(model_dir) ? "on" : "off");
    {
        static char pack_dir[1200], queue_dir[1200];
        if (!strcmp(tex_pack_val, "off") || !strcmp(tex_pack_val, "0")) {
            snprintf(pack_dir, sizeof pack_dir, "%s/.tex_pack_off", data);
            env_set_if_unset("EMOTIONALSENSE_TEX_PACK", pack_dir);
        } else {
            if (!strcmp(tex_pack_val, "on") || !strcmp(tex_pack_val, "1")) {
                snprintf(pack_dir, sizeof pack_dir, "%s", model_dir);
            } else {
                snprintf(pack_dir, sizeof pack_dir, "%s", tex_pack_val);
            }
            host_mkdir(pack_dir);
            env_set_if_unset("EMOTIONALSENSE_TEX_PACK", pack_dir);
            env_set_if_unset("EMOTIONALSENSE_PACK_MIPS", "1");   /* mip chain for the 4x textures (the P3 leaves it off) */
            snprintf(queue_dir, sizeof queue_dir, "%s/texqueue", data);
            host_mkdir(queue_dir);
            env_set_if_unset("EMOTIONALSENSE_TEX_QUEUE", queue_dir);
        }
    }
    {
        const int had_hfps_rate = getenv("EMOTIONALSENSE_HIGH_FPS_RATE") != NULL;
        metro_hfps_apply(hfps_mode, hfps_rate);
        /* variable refresh (G-Sync, FreeSync): before the window exists, high fps "auto" depends on it */
        if (!strcmp(vrr_val, "on")) psp_render_vrr = 1;
        else if (!strcmp(vrr_val, "off")) psp_render_vrr = 0;
        else if (strcmp(vrr_val, "auto")) {
            psp_log("emotionalsense-metro: ignoring invalid vrr value '%s'\n", vrr_val);
            snprintf(vrr_val, sizeof vrr_val, "auto");
        }
        if (!had_hfps_rate && getenv("EMOTIONALSENSE_HIGH_FPS_RATE")) env_own("EMOTIONALSENSE_HIGH_FPS_RATE");
    }
    metro_speed_set_dir(data);
    metro_score_set_dir(data);

    if (target_fps >= 0) psp_threadman_set_fps_limit(target_fps);

    snprintf(elf, sizeof elf, "%s/module/eboot.elf", data);
    if (!is_file(elf)) {
        psp_fatal("emotionalsense-metro: game data not found in %s (missing module/eboot.elf)\n", data);
        return 1;
    }

    psp_out("emotionalsense-metro %s (edition %s / %s, psprecomp %s)\n",
            EMOTIONALSENSE_METRO_VERSION_FULL, METRO_EDITION_KEY, METRO_DISC_ID, EMOTIONALSENSE_METRO_PSPRECOMP);
    psp_out("data: %s\n", data);

    /* The I/O layer maps ms0: to <root>/ms, so a shared Memory Stick is a root whose "ms" folder it is (disc0: stays in <data>). */
    static char io_root[1200];
    snprintf(io_root, sizeof io_root, "%s", data);
    if (ms_arg && *ms_arg) {
        size_t n = snprintf(ms, sizeof ms, "%s", ms_arg);
        while (n > 1 && (ms[n - 1] == '/' || ms[n - 1] == '\\')) ms[--n] = '\0';
        if (n < 3 || strcmp(ms + n - 2, "ms") || (ms[n - 3] != '/' && ms[n - 3] != '\\')) {
            fprintf(stderr, "error: --ms must name a folder called \"ms\" (got %s)\n", ms_arg);
            return 1;
        }
        snprintf(io_root, sizeof io_root, "%.*s", (int)(n - 3 ? n - 3 : 1), ms);
    } else {
        snprintf(ms, sizeof ms, "%s/ms", data);
    }
    host_mkdir(ms);
    psp_out("ms0: %s\n", ms);
    {
        char pd[1100], pp[1200];
        snprintf(pd, sizeof pd, "%s/logs", data);
        host_mkdir(pd);
        snprintf(pp, sizeof pp, "%s/perf.log", pd);
        psp_perf_start(pp, verbose_flag);
    }
    es_crash_init(data, shell != NULL);

    if (psp_mem_init() != 0) { psp_fatal("memory init failed\n"); return 1; }
    psp_module m;
    if (psp_module_load(elf, MODULE_SPAN, &m) != 0) return 1;
#if METRO_SKIP_CTORS
    if (m.ctors || m.nctors) {
        psp_out("emotionalsense-metro: skipping heuristic ctors (0x%08X, %d) for %s\n",
                m.ctors, m.nctors, METRO_EDITION_KEY);
        m.ctors = 0;
        m.nctors = 0;
    }
#endif
    psp_cpu_reset();
    psp_hle_init();
    metro_hle_register();
    psp_io_set_root(io_root);
    if (strcmp(io_root, data)) psp_io_set_disc_root(data);
    psp_recomp_register();
    metro_link_charts_init(data);
    metro_sos_full_init();
    metro_linkdisc_init(data);
    if (metro_link_from) metro_linkdisc_drive_start();
#ifdef METRO_SCENE_WORD
    psp_set_scene_source_ptr(0, 0, METRO_SCENE_WORD);
#ifdef METRO_SCENE_MAINGAME
    psp_set_scene_gameplay_id(METRO_SCENE_MAINGAME);
#endif
#endif
    {
        const char *ww = getenv("EMOTIONALSENSE_METRO_WATCH_W");
        if (ww && *ww) psp_mem_watch_write((uint32_t)strtoul(ww, NULL, 0));
        const char *wr = getenv("EMOTIONALSENSE_METRO_WATCH_R");
        if (wr && *wr) psp_mem_watch_read((uint32_t)strtoul(wr, NULL, 0));
        count_fn_init();
#ifdef METRO_CTRL_READ_BLOCKS
        { const char *cb = getenv("EMOTIONALSENSE_METRO_CTRL_BLOCK"); psp_ctrl_read_blocks(!(cb && *cb == '0')); }
#endif
        { const char *ht = getenv("EMOTIONALSENSE_METRO_HLE_THREAD"); if (ht && *ht) { g_hle_uid = (unsigned)atoi(ht); psp_hle_trace_hook = hle_thread_hook; } }
    }

    if (internal_scale == 0) internal_scale = metro_auto_scale();
    if (internal_scale > MAX_INTERNAL_SCALE) internal_scale = MAX_INTERNAL_SCALE;
    psp_render_scale = internal_scale > 0 ? internal_scale : 1;

    if (renderer && *renderer) {
        if (psp_render_select(renderer) != 0)
            psp_log("emotionalsense-metro: unknown renderer '%s', using %s\n",
                    renderer, psp_render_current()->name);
    } else {
        psp_render_select("vulkan");
    }
    env_set_if_unset("EMOTIONALSENSE_VK_PRESENT", "direct");

    {
        static char state[1200];
        snprintf(state, sizeof state, "%s/window-mode", data);
        psp_window_set_state_file(state);
        int fs = -1;
        if (fullscreen && *fullscreen && strcmp(fullscreen, "auto"))
            fs = (!strcmp(fullscreen, "0") || !strcmp(fullscreen, "window")) ? 0 : 1;
        psp_window_set_start_mode(fs);
    }
    if (shell && shell->window) psp_window_adopt(shell->window);
#ifndef __ANDROID__
    if (!(shell && shell->window)) psp_window_set_icon(k_app_icon_rgba, APP_ICON_W, APP_ICON_H);
#endif
    if (psp_window_start("EmotionalSense-Metro", scale) != 0) {
        psp_fatal("could not open a window\n");
        return 1;
    }

    {
        const char *asked = renderer && *renderer ? renderer : "auto";
        psp_report_clear();
        if (!strcmp(psp_render_current()->name, "software")) psp_render_scale = 1;
        psp_window_report_modes();
        psp_ge_set_async(1);
        if (psp_render_current()->init(480, 272) != 0) {
            const char *failed = psp_render_current()->name;
            psp_report("render: %s init failed\n", failed);
            if (!strcmp(failed, "vulkan") && !strcmp(asked, "vulkan")) {
                write_renderer_report(data, asked, "failed (vulkan requested, no fallback)");
                psp_fatal("emotionalsense-metro: Vulkan renderer did not start; see %s/logs/renderer.log\n", data);
                return 3;
            }
            psp_render_select("software");
            psp_render_scale = 1;
            psp_render_current()->init(480, 272);
            write_renderer_report(data, asked, "software-fallback");
        } else {
            write_renderer_report(data, asked, psp_render_current()->name);
        }
    }

    psp_out("render: %s, internal scale %d\n", psp_render_current()->name, psp_render_scale);
    {   /* after the window: a key's name is read with the player's layout. Always set, so a reused library starts clean */
        char keys[1100];
        es_json_get(cfgdir, "keymap", keys, (int)sizeof keys);
        const int bad = psp_window_set_keymap(keys);
        if (keys[0]) psp_log("keymap: '%s' (%d refused)\n", keys, bad);
    }
    psp_out("options: speed=%s fever=%s score=%s unlock_all=%s buttons=%s confirm=%s high_fps=%s tex_pack=%s tex_filter=%s audio_buf=%s audio_offset=%d video_offset=%d analog_intro=%s key_match=%s green_notes=%s\n",
            metro_speed_respect ? "respect" : "original",
            metro_fever_respect ? "respect" : "original",
            metro_score_respect ? "respect" : "original",
            metro_unlock_all ? "on" : "off",
            metro_buttons_style_name(metro_buttons_style),
            metro_confirm_mode == 2 ? "auto" : metro_confirm_mode ? "cross" : "circle",
            psp_render_high_fps > 0 ? "on" : "off",
            (!strcmp(tex_pack_val, "off") || !strcmp(tex_pack_val, "0")) ? "off" : tex_pack_val,
            psp_render_tex_upscale ? "lanczos" : "off",
            audio_buf_val, metro_audio_offset_ms, metro_video_offset_ms,
            metro_bs_analog_skip ? "skip" : "original", metro_bs_key_strict ? "strict" : "original",
            metro_bs_green_normal ? "normal" : "original");
    psp_out("module: 0x%08X..0x%08X, entry 0x%08X, gp 0x%08X, %d ctors\n",
            m.base, m.mem_end, m.entry, m.gp, m.nctors);

    if (shell && shell->pad_style > 0) { metro_buttons_auto = shell->pad_style - 1; psp_log("buttons: auto starts as %s (from the previous game)\n", metro_buttons_style_name(metro_buttons_auto)); }
    metro_overlay_reset();
    metro_buttons_init();
    metro_texfix_init();
    metro_tribute_init();
    metro_speed_init();
    metro_texqueue_init();      /* before the dialog: the options box is drawn over the notice */
    metro_dialog_init(cfgdir);
    metro_calibrate_init(cfgdir);
    if (calibrate_flag) {
        metro_skip_opening = 1;
        metro_calibrate_request_auto();
    }
    metro_dialog_seed("speed", metro_speed_respect ? "respect" : "original");
    metro_dialog_seed("fever", metro_fever_respect ? "respect" : "original");
    metro_dialog_seed("score", metro_score_respect ? "respect" : "original");
    metro_dialog_seed("judgment", judgment_names[metro_judgment]);
    metro_dialog_seed("unlock_all", metro_unlock_all ? "on" : "off");
    metro_dialog_seed("buttons", metro_buttons_style_name(metro_buttons_style));
    metro_dialog_seed("confirm", metro_confirm_mode == 2 ? "auto" : metro_confirm_mode ? "cross" : "circle");
    metro_dialog_seed("key_match", metro_bs_key_strict ? "strict" : "original");
    metro_dialog_seed("green_notes", metro_bs_green_normal ? "normal" : "original");
    metro_dialog_seed("high_fps", hfps_str);
    metro_dialog_seed("vrr", vrr_val);
    metro_dialog_seed("tex_pack", tex_pack_json[0] ? tex_pack_json : (!strcmp(tex_pack_val, "off") || !strcmp(tex_pack_val, "0")) ? "off" : "on");
    metro_dialog_seed("tex_model", tex_model);
    metro_dialog_seed("tex_filter", psp_render_tex_upscale ? "lanczos" : "off");
    metro_dialog_seed("audio_buf", audio_buf_val);
    double t0 = host_monotonic_seconds();
    psp_module_start(&m);

    uint64_t last_opt_vb = ~0ULL;
    while (!psp_window_closed()) {
        psp_threadman_yield();
        es_crash_tick();
        uint64_t vb_now = psp_display_vblanks();
        if (vb_now != last_opt_vb) {
            last_opt_vb = vb_now;
            metro_speed_tick();
            metro_fever_tick();
            metro_score_tick();
            metro_judge_tick();
            metro_unlock_tick();
            metro_sos_full_tick();
            metro_buttons_tick();
            metro_tribute_tick();
            metro_card_tick();
            metro_texqueue_tick();
            trace_respect_tick(vb_now);
            trace_scene_tick(vb_now);
            trace_peek_tick(vb_now);
            if (metro_switch_request()) { ended_by_switch = metro_switch_request(); break; }
            if (shell) {
                if (!title_vb && psp_read32(METRO_SCENE_WORD) == METRO_SCENE_TITLE) { title_vb = vb_now; shell->title_s = host_monotonic_seconds(); }
                if (shell->title_hold > 0 && title_vb && vb_now >= title_vb + (uint64_t)shell->title_hold) { ended_by_title = 1; break; }
            }
        }
        if (max_frames > 0 && vb_now >= (uint64_t)max_frames) {
            if (capture_path) {
                int rc = psp_display_capture(capture_path);
                psp_out("emotionalsense-metro: captured frame %llu (fb=0x%08X, pixels=%llu) -> %s (rc=%d)\n",
                        (unsigned long long)vb_now,
                        psp_display_framebuffer(),
                        (unsigned long long)psp_render_pixels(),
                        capture_path, rc);
            }
            ended_by_frames = 1;
            break;
        }
    }

    metro_speed_flush();
    mfont_report();

    double elapsed = host_monotonic_seconds() - t0;
    uint64_t vblanks = psp_display_vblanks();
    psp_out("summary: vblanks=%llu elapsed=%.2fs fps=%.1f bad_mem=%llu dispatch_misses=%llu\n",
            (unsigned long long)vblanks, elapsed, elapsed > 0.0 ? (double)vblanks / elapsed : 0.0,
            (unsigned long long)psp_mem_bad_access, (unsigned long long)psp_dispatch_misses());

    fflush(stdout);
    psp_perf_stop();
    psprecomp_audio_report();
    psp_ge_dump_stats(psp_log_stream());
    psp_hle_dump_counts(psp_log_stream(), 60);
    es_crash_flush();
    if (shell) es_crash_shutdown();
    if (!shell) {
#ifdef __ANDROID__
        {
            const int code = metro_dialog_exit_code();
            if (code >= 75 && code <= 77)
                metro_android_leave(code == 76 ? "restartFromGame" : code == 77 ? "updateFromGame" : "openLauncherFromGame");
        }
#endif
        host_exit_now(metro_dialog_exit_code());
        return 0;
    }
    /* Library mode: give everything back, so the shell can unload this game and load another in the same process. */
    shell->stop_s = host_monotonic_seconds();
    shell->pad_style = metro_buttons_auto + 1;
    shell->video_frames = metro_mpeg_frames;
    const int stuck = psp_runtime_shutdown();
    if (stuck) {
        psp_out("emotionalsense-metro: %d guest thread(s) would not end\n", stuck);
        fflush(stdout);
        return METRO_RUN_FAILED;
    }
    metro_hle_shutdown();
    metro_link_charts_shutdown();
    metro_sos_full_shutdown();
    metro_tribute_shutdown();
    metro_calibrate_reset();
#ifdef METRO_SHELL_LIB
    host_unsetenv_bridged();
#endif
    fflush(stdout);
    return metro_dialog_exit_code() ? metro_dialog_exit_code() : ended_by_switch == METRO_SWITCH_RESTART ? METRO_RUN_RESTART : ended_by_switch == METRO_SWITCH_CE ? METRO_RUN_SWITCH_CE : ended_by_switch == METRO_SWITCH_BS ? METRO_RUN_SWITCH_BS : ended_by_switch == METRO_SWITCH_LINK ? METRO_RUN_SWITCH_LINK : ended_by_title ? METRO_RUN_TITLE : ended_by_frames ? METRO_RUN_FRAMES : METRO_RUN_QUIT;
}
