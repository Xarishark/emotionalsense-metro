/* emotionalsense-metro -- host for DJMAX Portable Clazziquai Edition (ULKS-46190),
 * statically recompiled.
 *
 *   emotionalsense-metro [--data <dir>] [--scale N] [--renderer vulkan|software|null]
 *
 * <dir> (default $EMOTIONALSENSE_METRO_DATA, else $XDG_DATA_HOME/emotionalsense-metro,
 * else ~/.local/share/emotionalsense-metro):
 *
 *   <dir>/module/eboot.elf     the decrypted & relocated EBOOT.BIN
 *   <dir>/disc/PSP_GAME/...    disc0:/ and umd0:/
 *   <dir>/disc_lba.txt         disc LBAs generated from the player's own ISO
 *   <dir>/ms/                  ms0:/ (saves)
 */

#include "edition.h"
#include "crash.h"
#include "crash_scrub.h"
#include "host_compat.h"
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
#include <psprecomp/window.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

void psp_recomp_register(void);   /* in generated metro_register.c */
void metro_hle_register(void);    /* in game/hle_djmax.c */

#define MODULE_SPAN 0x03000000u

static void default_data_dir(char *out, size_t cap) {
    const char *env = getenv("EMOTIONALSENSE_METRO_DATA");
    if (env && *env) { snprintf(out, cap, "%s", env); return; }
    host_default_data_dir(out, cap);
}

static int is_file(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

/* Bridge EMOTIONALSENSE_METRO_* env vars to the EMOTIONALSENSE_* names that
 * psprecomp reads internally, keeping the psprecomp submodule untouched. */
static void bridge_psprecomp_env(void) {
    static const struct { const char *metro; const char *psp; } map[] = {
        { "EMOTIONALSENSE_METRO_LOG",         "EMOTIONALSENSE_LOG"         },
        { "EMOTIONALSENSE_METRO_SHOT",        "EMOTIONALSENSE_SHOT"        },
        { "EMOTIONALSENSE_METRO_SHOT_EVERY",  "EMOTIONALSENSE_SHOT_EVERY"  },
        { "EMOTIONALSENSE_METRO_SHOT_DIR",    "EMOTIONALSENSE_SHOT_DIR"    },
        { "EMOTIONALSENSE_METRO_SCRIPT",      "EMOTIONALSENSE_SCRIPT"      },
        { "EMOTIONALSENSE_METRO_CLOCK",       "EMOTIONALSENSE_CLOCK"       },
        { "EMOTIONALSENSE_METRO_GE_ASYNC",    "EMOTIONALSENSE_GE_ASYNC"    },
        { "EMOTIONALSENSE_METRO_PERF",        "EMOTIONALSENSE_PERF"        },
        { "EMOTIONALSENSE_METRO_TRACE_AUDIO", "EMOTIONALSENSE_TRACE_AUDIO" },
        { "EMOTIONALSENSE_METRO_TRACE_FPS",   "EMOTIONALSENSE_TRACE_FPS"   },
        { "EMOTIONALSENSE_METRO_TRACE_SAVE",  "EMOTIONALSENSE_TRACE_SAVE"  },
        { "EMOTIONALSENSE_METRO_DEBUG_FB",    "EMOTIONALSENSE_DEBUG_FB"    },
    };
    for (size_t i = 0; i < sizeof map / sizeof *map; i++) {
        const char *v = getenv(map[i].metro);
        if (v && *v) host_setenv_if_unset(map[i].psp, v);
    }
}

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

int main(int argc, char **argv) {
    static char data[1024], elf[1200], ms[1200];
    host_stdio_init();
    bridge_psprecomp_env();
    setvbuf(stdout, NULL, _IOLBF, 0);

    const char *capture_path = NULL;
    const char *renderer = getenv("EMOTIONALSENSE_METRO_RENDERER");
    const char *fullscreen = getenv("EMOTIONALSENSE_METRO_FULLSCREEN");
    const char *internal_env = getenv("EMOTIONALSENSE_METRO_INTERNAL_SCALE");
    int verbose_flag = 0;
    int scale = 0, max_frames = 0, target_fps = -1, internal_scale = 0;
    if (internal_env && *internal_env) internal_scale = atoi(internal_env);
    {
        const char *lg = getenv("EMOTIONALSENSE_METRO_LOG");
        if (lg && *lg && strcmp(lg, "0")) { psp_log_enable(1); verbose_flag = 1; }
    }

    const char *edition = METRO_EDITION_KEY;
    default_data_dir(data, sizeof data);

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--data") && i + 1 < argc)                snprintf(data, sizeof data, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--edition") && i + 1 < argc)        edition = argv[++i];
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc)          scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--internal-scale") && i + 1 < argc) internal_scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc)         max_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--capture") && i + 1 < argc)        capture_path = argv[++i];
        else if (!strcmp(argv[i], "--renderer") && i + 1 < argc)       renderer = argv[++i];
        else if (!strcmp(argv[i], "--fps") && i + 1 < argc)            target_fps = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--fullscreen") && i + 1 < argc)     fullscreen = argv[++i];
        else if (!strcmp(argv[i], "--verbose") || !strcmp(argv[i], "-v")) { psp_log_enable(1); verbose_flag = 1; }
        else if (!strcmp(argv[i], "--version") || !strcmp(argv[i], "-V")) {
            printf("emotionalsense-metro %s (edition %s, psprecomp %s)\n",
                   EMOTIONALSENSE_METRO_VERSION_FULL, METRO_EDITION_KEY, EMOTIONALSENSE_METRO_PSPRECOMP);
            return 0;
        }
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            printf("usage: %s [--data <dir>] [--edition %s] [--scale N] [--internal-scale N] "
                   "[--renderer vulkan|software|null] [--fps N] [--frames N] [--capture file.ppm] "
                   "[--fullscreen 1|0|auto] [--verbose] [--version]\n", argv[0], METRO_EDITION_KEY);
            return 0;
        }
    }

    if (strcmp(edition, METRO_EDITION_KEY)) {
        psp_fatal("emotionalsense-metro: this build is for edition %s, not %s\n", METRO_EDITION_KEY, edition);
        return 1;
    }
    if (target_fps >= 0) psp_threadman_set_fps_limit(target_fps);

    snprintf(elf, sizeof elf, "%s/module/eboot.elf", data);
    if (!is_file(elf)) {
        psp_fatal("emotionalsense-metro: game data not found in %s (missing module/eboot.elf)\n", data);
        return 1;
    }

    psp_out("emotionalsense-metro %s (edition %s / %s, psprecomp %s)\n",
            EMOTIONALSENSE_METRO_VERSION_FULL, METRO_EDITION_KEY, METRO_DISC_ID, EMOTIONALSENSE_METRO_PSPRECOMP);
    psp_out("data: %s\n", data);

    snprintf(ms, sizeof ms, "%s/ms", data);
    host_mkdir(ms);
    {
        char pd[1100], pp[1200];
        snprintf(pd, sizeof pd, "%s/logs", data);
        host_mkdir(pd);
        snprintf(pp, sizeof pp, "%s/perf.log", pd);
        psp_perf_start(pp, verbose_flag);
    }
    es_crash_init(data);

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
    psp_io_set_root(data);
    psp_recomp_register();
    {
        const char *ww = getenv("EMOTIONALSENSE_METRO_WATCH_W");
        if (ww && *ww) psp_mem_watch_write((uint32_t)strtoul(ww, NULL, 0));
        const char *wr = getenv("EMOTIONALSENSE_METRO_WATCH_R");
        if (wr && *wr) psp_mem_watch_read((uint32_t)strtoul(wr, NULL, 0));
    }

    if (internal_scale < 0) internal_scale = 0;
    if (internal_scale > 8) internal_scale = 8;
    psp_render_scale = internal_scale ? internal_scale : 1;

    if (renderer && *renderer) {
        if (psp_render_select(renderer) != 0)
            psp_log("emotionalsense-metro: unknown renderer '%s', using %s\n",
                    renderer, psp_render_current()->name);
    } else {
        psp_render_select("vulkan");
    }

    {
        static char state[1200];
        snprintf(state, sizeof state, "%s/window-mode", data);
        psp_window_set_state_file(state);
        int fs = -1;
        if (fullscreen && *fullscreen && strcmp(fullscreen, "auto"))
            fs = (!strcmp(fullscreen, "0") || !strcmp(fullscreen, "window")) ? 0 : 1;
        psp_window_set_start_mode(fs);
    }
    if (psp_window_start("EmotionalSense-Metro", scale) != 0) {
        psp_fatal("could not open a window\n");
        return 1;
    }

    {
        const char *asked = renderer && *renderer ? renderer : "auto";
        psp_report_clear();
        if (!strcmp(psp_render_current()->name, "software")) psp_render_scale = 1;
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
    psp_out("module: 0x%08X..0x%08X, entry 0x%08X, gp 0x%08X, %d ctors\n",
            m.base, m.mem_end, m.entry, m.gp, m.nctors);

    double t0 = host_monotonic_seconds();
    psp_module_start(&m);

    while (!psp_window_closed()) {
        psp_threadman_yield();
        es_crash_tick();
        if (max_frames > 0 && psp_display_vblanks() >= (uint64_t)max_frames) {
            if (capture_path) {
                int rc = psp_display_capture(capture_path);
                psp_out("emotionalsense-metro: captured frame %llu (fb=0x%08X, pixels=%llu) -> %s (rc=%d)\n",
                        (unsigned long long)psp_display_vblanks(),
                        psp_display_framebuffer(),
                        (unsigned long long)psp_render_pixels(),
                        capture_path, rc);
            }
            break;
        }
    }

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
    host_exit_now(0);
    return 0;
}
