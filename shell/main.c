/* EmotionalSense-Metro shell (round 36 prototype; Linux, Windows since round 81): one window for the whole session, each game a library that is loaded, run and
 * unloaded. The shell makes the SDL window (Vulkan-capable); a game borrows it (game/shell_api.h) and gives it back.
 *
 *   emotionalsense-metro-shell --game KEY=LIB,DATA[,MS] [--game ...] [--save KEY=FILE ...] [--switch] [--start KEY]
 *                              [--seq KEY,KEY,... [--hold N]] [--auto-switch LOOPS] [--frames N] [--script FILE]
 *                              [--window WxH] [--nowindow] [-- extra game arguments]
 *
 * Without --seq it plays: START KEY first, and with --switch (needs a --save for every game, each file existing) L on a title goes to the
 * Clazziquai Edition (key ce) and R to the Black Square (key bs), the destination's opening skipped by START pulses until its title shows.
 * --seq runs the games one after the other, each ended --hold vblanks after its title (a test of load/unload cycles).
 * --auto-switch LOOPS is the test of the switch: it presses R (the switch button in both games) by script and counts LOOPS round trips.
 * Per run it prints what the process looks like (rss, threads, fds) and how long each phase took. */
#ifdef _WIN32
#  define SDL_MAIN_HANDLED   /* the kit links no SDL2main: main() stays ours */
#endif
#include "shell_api.h"
#include "app_icon.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
#  include <windows.h>
#else
#  include <dlfcn.h>
#  include <dirent.h>
#endif
#ifdef __GLIBC__
#  include <malloc.h>
#  include <mcheck.h>
#endif

#define MAX_GAMES 4
#define MAX_STEPS 64
static struct { char key[32], lib[1024], data[1024], ms[1024], save[1024], *arg[24]; int narg; } g_game[MAX_GAMES];
static int g_ngames;

/* The game stamps start_s/title_s/stop_s with its own clock (host_monotonic_seconds, game/host_compat.h): this one must be the same. */
#ifdef _WIN32
static double now_s(void) {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}

/* The game library: a DLL here, a shared object elsewhere. */
typedef HMODULE lib_t;
static lib_t lib_open(const char *path, char *err, size_t n) {
    char full[1100];
    const DWORD k = GetFullPathNameA(path, sizeof full, full, NULL);
    /* The altered search path looks in the DLL's own folder first (FFmpeg and winpthreads sit beside it); SDL2.dll is already loaded by the
     * shell and the loader reuses a loaded module of the same name, so there is one SDL for the whole process. */
    lib_t h = LoadLibraryExA(k && k < sizeof full ? full : path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!h) snprintf(err, n, "LoadLibrary failed (error %lu)", (unsigned long)GetLastError());
    return h;
}
static void *lib_sym(lib_t h, const char *name) { return (void *)GetProcAddress(h, name); }
static void lib_close(lib_t h) { FreeLibrary(h); }
/* Is the DLL still loaded (the proof FreeLibrary really unloaded it)? */
static int still_mapped(const char *lib) {
    char full[1100];
    const DWORD k = GetFullPathNameA(lib, sizeof full, full, NULL);
    return k && k < sizeof full ? GetModuleHandleA(full) != NULL : -1;
}
static long rss_kb(void) { return 0; }                    /* the leak counters below are Linux diagnostics */
static int count_dir(const char *path) { (void)path; return -1; }
static void list_threads(void) {}
static void list_fds(void) {}
#define setenv(k, v, o) _putenv_s((k), (v))               /* every call here overwrites */
#define unsetenv(k) _putenv_s((k), "")                    /* an empty value removes the variable */
#else
static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}

typedef void *lib_t;
static lib_t lib_open(const char *path, char *err, size_t n) {
    lib_t h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) snprintf(err, n, "%s", dlerror());
    return h;
}
static void *lib_sym(lib_t h, const char *name) { return dlsym(h, name); }
static void lib_close(lib_t h) { dlclose(h); }

static long rss_kb(void) {
    long pages = 0, res = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (f) { if (fscanf(f, "%ld %ld", &pages, &res) != 2) res = 0; fclose(f); }
    return res * (sysconf(_SC_PAGESIZE) / 1024);
}

static int count_dir(const char *path) {
    int n = 0;
    DIR *d = opendir(path);
    if (!d) return -1;
    for (struct dirent *e; (e = readdir(d));) if (e->d_name[0] != '.') n++;
    closedir(d);
    return n > 0 ? n - 1 : 0;   /* the fd of this very listing is one of them */
}

/* What the threads of this process are called (the leaks of a cycle show up here). */
static void list_threads(void) {
    DIR *d = opendir("/proc/self/task");
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        char p[64], nm[64] = "?";
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "/proc/self/task/%s/comm", e->d_name);
        FILE *f = fopen(p, "r");
        if (f) { if (fgets(nm, sizeof nm, f)) nm[strcspn(nm, "\n")] = 0; fclose(f); }
        printf("  task %s %s\n", e->d_name, nm);
    }
    closedir(d);
}

static void list_fds(void) {
    DIR *d = opendir("/proc/self/fd");
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        char p[64], t[256];
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "/proc/self/fd/%s", e->d_name);
        ssize_t n = readlink(p, t, sizeof t - 1);
        t[n > 0 ? n : 0] = 0;
        printf("  fd %s %s\n", e->d_name, t);
    }
    closedir(d);
}

/* Is the file still mapped in this process (the proof dlclose really unloaded it)? */
static int still_mapped(const char *lib) {
    char real[1100], ln[2048];
    if (!realpath(lib, real)) return -1;
    int n = 0;
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return -1;
    while (fgets(ln, sizeof ln, f)) if (strstr(ln, real)) n++;
    fclose(f);
    return n;
}
#endif   /* _WIN32 */

/* glibc's own count of the heap (malloc in use, mmapped); 0 elsewhere. */
static size_t heap_kb(int mmapped) {
#ifdef __GLIBC__
    struct mallinfo2 mi = mallinfo2();
    return (mmapped ? mi.hblkhd : mi.uordblks) / 1024;
#else
    (void)mmapped;
    return 0;
#endif
}

/* SDL_Delay with the events pumped, so the window answers between games. Returns 1 if the user closed it. */
static int g_quit;
static void pump(void) {
    SDL_Event e;
    SDL_PumpEvents();
    while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_QUIT, SDL_QUIT) > 0) g_quit = 1;
}

/* The shell's window: a Vulkan one if asked and possible, else an ordinary one. */
static struct { int w, h, want_vk; Uint32 flags; } g_ws;
static SDL_Window *make_window(void) {
    SDL_Window *win = NULL;
    if (g_ws.want_vk) win = SDL_CreateWindow("EmotionalSense-Metro", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, g_ws.w, g_ws.h, g_ws.flags | SDL_WINDOW_VULKAN);
    if (!win) win = SDL_CreateWindow("EmotionalSense-Metro", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, g_ws.w, g_ws.h, g_ws.flags);
    if (!win) { fprintf(stderr, "window: %s\n", SDL_GetError()); return NULL; }
    SDL_Surface *ico = SDL_CreateRGBSurfaceWithFormatFrom(
        (void *)k_app_icon_rgba, APP_ICON_W, APP_ICON_H, 32, APP_ICON_W * 4, SDL_PIXELFORMAT_ABGR8888);
    if (ico) { SDL_SetWindowIcon(win, ico); SDL_FreeSurface(ico); }
    return win;
}

#ifdef _WIN32
/* A Win32 window belongs to the thread that made it, and changing it from another thread (the game's window thread sets the title, the full
 * screen state, ...) is a message sent to the owner, which must be pumping. The shell's main thread is not: it runs the game and then waits in
 * psp_window_start, so a window made there deadlocks the game at start (seen under Wine: stuck in SDL_SetWindowTitle). A thread of the shell's own
 * makes the window, pumps it for the whole session and destroys it; the game's threads read the events from SDL's queue as before. */
static volatile int g_wt_state, g_wt_stop;   /* 0 starting, 1 window made, -1 failed */
static SDL_Window *g_wt_win;
static int window_owner(void *unused) {
    (void)unused;
    /* What window_main (psprecomp) sets before its own SDL_Init: here the video starts first, and without it Windows scales and blurs the window. */
#ifdef SDL_HINT_WINDOWS_DPI_AWARENESS
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
#endif
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); g_wt_state = -1; return 1; }
    g_wt_win = make_window();
    g_wt_state = g_wt_win ? 1 : -1;
    while (!g_wt_stop) { SDL_PumpEvents(); SDL_Delay(2); }
    if (g_wt_win) SDL_DestroyWindow(g_wt_win);
    SDL_Quit();
    return 0;
}
#endif

/* The flags the in-game options dialog can change, with their environment variables: after "Restart the game" the launcher.json the dialog wrote
 * is the truth, so these are no longer passed (the host's precedence is CLI > env > launcher.json). */
static const char *const k_dlg_flag[] = { "--speed", "--fever", "--score", "--unlock-all", "--buttons", "--confirm", "--key-match", "--green-notes",
                                          "--high-fps", "--vrr", "--tex-pack", "--tex-filter", "--audio-buf", "--audio-offset", "--video-offset", NULL };
static const char *const k_dlg_env[] = { "SPEED", "FEVER", "SCORE", "UNLOCK_ALL", "BUTTONS", "CONFIRM", "KEY_MATCH", "GREEN_NOTES",
                                         "HIGH_FPS", "VRR", "TEX_PACK", "TEX_FILTER", "AUDIO_BUF", "AUDIO_OFFSET", "VIDEO_OFFSET", NULL };
/* The in-game calibration writes these two to launcher.json: they are also dropped on a disc switch, or the other game gets the old value. */
static int av_flag(const char *a) { return !strcmp(a, "--audio-offset") || !strcmp(a, "--video-offset"); }
static int dlg_flag(const char *a) { for (int i = 0; k_dlg_flag[i]; i++) if (!strcmp(a, k_dlg_flag[i])) return 1; return 0; }

int main(int argc, char **argv) {
    const char *seq = NULL, *script = NULL, *start = NULL;
    const char *fullscreen = "off", *config = NULL;
    int hold = 120, frames = 0, ww = 960, wh = 544, want_switch = 0, auto_loops = 0, force_skip = 0, pad_style = 0, nowindow = 0;
    char *extra[64];
    int nextra = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--game") && i + 1 < argc && g_ngames < MAX_GAMES) {
            char *a = argv[++i], *eq = strchr(a, '='), *c1;
            if (!eq) { fprintf(stderr, "--game KEY=LIB,DATA[,MS]\n"); return 2; }
            *eq = 0;
            snprintf(g_game[g_ngames].key, sizeof g_game[0].key, "%s", a);
            char *lib = eq + 1;
            const char sep = strchr(lib, '\x1f') ? '\x1f' : ',';   /* the launcher uses \x1f: a path may hold a comma */
            c1 = strchr(lib, sep);
            if (!c1) { fprintf(stderr, "--game KEY=LIB,DATA[,MS]\n"); return 2; }
            *c1 = 0;
            snprintf(g_game[g_ngames].lib, sizeof g_game[0].lib, "%s", lib);
            char *data = c1 + 1, *c2 = strchr(data, sep);
            if (c2) { *c2 = 0; snprintf(g_game[g_ngames].ms, sizeof g_game[0].ms, "%s", c2 + 1); }
            snprintf(g_game[g_ngames].data, sizeof g_game[0].data, "%s", data);
            g_ngames++;
        }
        else if (!strcmp(argv[i], "--save") && i + 1 < argc) {
            char *a = argv[++i], *eq = strchr(a, '=');
            if (!eq) { fprintf(stderr, "--save KEY=FILE\n"); return 2; }
            *eq = 0;
            for (int g = 0; g < g_ngames; g++) if (!strcmp(g_game[g].key, a)) snprintf(g_game[g].save, sizeof g_game[0].save, "%s", eq + 1);
        }
        else if (!strcmp(argv[i], "--game-arg") && i + 1 < argc) {   /* KEY=ARG: one more argument for that game only (its texture pack, edition) */
            char *a = argv[++i], *eq = strchr(a, '=');
            if (!eq) { fprintf(stderr, "--game-arg KEY=ARG\n"); return 2; }
            *eq = 0;
            for (int g = 0; g < g_ngames; g++) if (!strcmp(g_game[g].key, a) && g_game[g].narg < 24) g_game[g].arg[g_game[g].narg++] = eq + 1;
        }
        else if (!strcmp(argv[i], "--fullscreen") && i + 1 < argc) fullscreen = argv[++i];
        else if (!strcmp(argv[i], "--config") && i + 1 < argc) config = argv[++i];   /* the launcher.json every game reads and the options dialog writes */
        else if (!strcmp(argv[i], "--seq") && i + 1 < argc) seq = argv[++i];
        else if (!strcmp(argv[i], "--start") && i + 1 < argc) start = argv[++i];
        else if (!strcmp(argv[i], "--switch")) want_switch = 1;
        else if (!strcmp(argv[i], "--nowindow")) nowindow = 1;   /* the game makes its own window, as the executable did: tools, routes, texture dump */
        else if (!strcmp(argv[i], "--skip-opening")) force_skip = 1;
        else if (!strcmp(argv[i], "--auto-switch") && i + 1 < argc) { auto_loops = atoi(argv[++i]); want_switch = 1; }
        else if (!strcmp(argv[i], "--hold") && i + 1 < argc) hold = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--script") && i + 1 < argc) script = argv[++i];
        else if (!strcmp(argv[i], "--window") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &ww, &wh);
        else if (!strcmp(argv[i], "--")) { while (++i < argc && nextra < 62) extra[nextra++] = argv[i]; }
    }
    if (!g_ngames || (!seq && !start && !auto_loops)) {
        fprintf(stderr, "usage: %s --game KEY=LIB,DATA[,MS] ... (--seq KEY,KEY,... | --start KEY [--switch] | --auto-switch LOOPS) [--save KEY=FILE ...] [--hold N] [--frames N] [--script FILE]\n", argv[0]);
        return 2;
    }

    /* The switch needs both games and every save in place: a player with one save never leaves that game by accident. */
    int can_switch = want_switch && g_ngames >= 2;
    for (int g = 0; want_switch && g < g_ngames; g++) {
        if (!g_game[g].save[0] || access(g_game[g].save, R_OK) != 0) {
            can_switch = 0;
            printf("shell: switching is off, no save for %s (%s)\n", g_game[g].key, g_game[g].save[0] ? g_game[g].save : "not given");
        }
    }
    if (want_switch && g_ngames < 2) printf("shell: switching is off, one game only\n");

#ifdef __GLIBC__
    if (getenv("MALLOC_TRACE")) mtrace();   /* with LD_PRELOAD=libc_malloc_debug.so.0: a leak hunt */
    mallopt(M_ARENA_MAX, 4);   /* each library load creates threads: 20 switches kept ~29 MB of glibc arenas alive */
#endif
#ifdef _WIN32
    SDL_SetMainReady();
#endif
#ifndef _WIN32
    if (!nowindow && SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
#endif
    /* A Vulkan window only for a renderer that draws with Vulkan; software and null get an ordinary one (the game's SDL renderer shows it).
     * If SDL cannot make a Vulkan window (no driver, the dummy video driver) an ordinary one is made, as the executable did. */
    const char *rend = getenv("EMOTIONALSENSE_METRO_RENDERER");
    for (int i = 0; i < nextra - 1; i++) if (!strcmp(extra[i], "--renderer")) rend = extra[i + 1];
    g_ws.w = ww; g_ws.h = wh;
    g_ws.want_vk = !(rend && (!strcmp(rend, "software") || !strcmp(rend, "null")));
    g_ws.flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                      (!strcmp(fullscreen, "on") || (!strcmp(fullscreen, "auto") && getenv("GAMESCOPE_WAYLAND_DISPLAY")) ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    SDL_Window *win = NULL;
#ifdef _WIN32
    SDL_Thread *owner = NULL;
    if (!nowindow) {
        owner = SDL_CreateThread(window_owner, "shell_window", NULL);
        if (!owner) { fprintf(stderr, "window thread: %s\n", SDL_GetError()); return 1; }
        while (!g_wt_state) SDL_Delay(1);
        if (g_wt_state < 0) return 1;
        win = g_wt_win;
    }
#else
    if (!nowindow && !(win = make_window())) return 1;
#endif
    printf("shell: pid %d, baseline rss %ld kB, threads %d, fds %d\n", getpid(), rss_kb(), count_dir("/proc/self/task"), count_dir("/proc/self/fd"));

    char *steps[MAX_STEPS];
    int nsteps = 0;
    char *seqc = strdup(seq ? seq : "");
    for (char *t = strtok(seqc, ","); t && nsteps < MAX_STEPS; t = strtok(NULL, ",")) steps[nsteps++] = t;

    const char *env_script = getenv("EMOTIONALSENSE_METRO_SCRIPT") ? strdup(getenv("EMOTIONALSENSE_METRO_SCRIPT")) : NULL;
    int last_rc = 0, passthru = 0, fails = 0, switches = 0, arrived_by_switch = 0, restarts = 0, from_json = 0, av_json = 0, link_from = 0;
    double prev_stop = 0;
    const char *cur = seq ? NULL : start ? start : g_game[0].key;
    for (int n = 0; !g_quit; n++) {
        if (seq) { if (n >= nsteps) break; cur = steps[n]; }
        int gi = -1;
        for (int i = 0; i < g_ngames; i++) if (!strcmp(g_game[i].key, cur)) gi = i;
        if (gi < 0) { fprintf(stderr, "unknown game %s\n", cur); return 2; }
        pump();

        /* what the game is told to press: the user's script, the START that skips the opening of a game reached by a switch, the test's R */
        char sc[1200] = "";
        if (script) snprintf(sc, sizeof sc, "@%s", script);
        else {
            if (auto_loops && switches < 2 * auto_loops) snprintf(sc + strlen(sc), sizeof sc - strlen(sc), "%s@3+90:%x:6", *sc ? "," : "0:0:0,", 0x200);
        }
        if (restarts) unsetenv("EMOTIONALSENSE_METRO_SCRIPT");   /* a script is for the first run: the restarted game is played by hand (or by the test's --frames) */
        else if (*sc) setenv("EMOTIONALSENSE_METRO_SCRIPT", sc, 1); else if (env_script) setenv("EMOTIONALSENSE_METRO_SCRIPT", env_script, 1); else unsetenv("EMOTIONALSENSE_METRO_SCRIPT");   /* a script the caller (a test through the launcher) set stays */

        const double t0 = now_s();
        char lerr[256] = "";
        lib_t h = lib_open(g_game[gi].lib, lerr, sizeof lerr);
        if (!h) { fprintf(stderr, "load %s: %s\n", g_game[gi].lib, lerr); return 1; }
        metro_game_run_fn run = (metro_game_run_fn)lib_sym(h, "metro_game_run");
        if (!run) { fprintf(stderr, "metro_game_run not found in %s\n", g_game[gi].lib); return 1; }
        const double t_open = now_s();

        char fr[16];
        snprintf(fr, sizeof fr, "%d", auto_loops && !frames ? 900 : frames);
        char *av[80];
        int ac = 0;
        av[ac++] = "metro";
        av[ac++] = "--data"; av[ac++] = g_game[gi].data;
        if (g_game[gi].ms[0]) { av[ac++] = "--ms"; av[ac++] = g_game[gi].ms; }
        if (frames > 0 || auto_loops) { av[ac++] = "--frames"; av[ac++] = fr; }
        if (config) { av[ac++] = "--config"; av[ac++] = (char *)config; }
        for (int i = 0; i < g_game[gi].narg; i++) { if ((from_json && dlg_flag(g_game[gi].arg[i])) || (av_json && av_flag(g_game[gi].arg[i]))) { i++; continue; } av[ac++] = g_game[gi].arg[i]; }
        for (int i = 0; i < nextra; i++) { if ((from_json && dlg_flag(extra[i])) || (av_json && av_flag(extra[i]))) { i++; continue; } av[ac++] = extra[i]; }
        av[ac] = NULL;
        metro_shell_api api = { .window = win, .title_hold = seq && frames == 0 ? hold : auto_loops && switches >= 2 * auto_loops ? 60 : 0, .switch_enabled = can_switch, .link_from = link_from, .skip_opening = arrived_by_switch || auto_loops || force_skip, .pad_style = pad_style };
        const int rc = run(&api, ac, av);
        last_rc = rc;
        if (rc == METRO_RUN_FAILED) {   /* guest threads may still be inside the library: never unload it */
            fprintf(stderr, "shell: game did not end its guest threads; leaving without dlclose\n");
            fflush(stderr);
            _exit(1);
        }
        if (api.pad_style > 0) pad_style = api.pad_style;   /* the next game starts with the symbols of the pad in use */
        const double t_ret = now_s();
        if (!getenv("SHELL_NO_DLCLOSE")) lib_close(h);
        const double t_close = now_s();
        const int mapped = still_mapped(g_game[gi].lib);
        const int threads = count_dir("/proc/self/task"), fds = count_dir("/proc/self/fd");
        const int sw = rc == METRO_RUN_SWITCH_CE || rc == METRO_RUN_SWITCH_BS || rc == METRO_RUN_SWITCH_LINK;
        const int ok = (rc == METRO_RUN_TITLE || rc == METRO_RUN_FRAMES || sw || rc == METRO_RUN_RESTART || rc == METRO_RUN_QUIT || (rc >= 75 && rc <= 77)) && mapped == 0;
        if (rc >= 75 && rc <= 77) { passthru = rc; g_quit = 1; }   /* the launcher's "open the launcher" / "restart the game" / "update" */
        else if (!ok) fails++;
        printf("run %2d %-3s rc=%d | open %.0f ms, start->title %.0f ms, stop->back %.0f ms, dlclose %.0f ms | switch %.0f ms | rss %ld kB (malloc in use %zu kB, mmapped %zu kB) threads %d fds %d mapped %d video frames %llu %s\n",
               n + 1, cur, rc, (t_open - t0) * 1e3, api.title_s ? (api.title_s - api.start_s) * 1e3 : -1.0,
               (t_ret - api.stop_s) * 1e3, (t_close - t_ret) * 1e3,
               (arrived_by_switch || (seq && n > 0)) && api.title_s && prev_stop > 0 ? (api.title_s - prev_stop) * 1e3 : -1.0,
               rss_kb(), heap_kb(0), heap_kb(1), threads, fds, mapped, api.video_frames, ok ? "ok" : "FAIL");
        if (getenv("SHELL_LIST_THREADS")) list_threads();
        if (getenv("SHELL_LIST_FDS")) list_fds();
        fflush(stdout);
        if (rc == METRO_RUN_QUIT) g_quit = 1;
        if (!seq) {
            arrived_by_switch = 0;
            if (rc == METRO_RUN_RESTART) {   /* the options asked for a restart: the same edition again, in this window, reading the launcher.json the dialog wrote */
                if (!from_json) {
                    from_json = 1;
                    for (int i = 0; k_dlg_env[i]; i++) { char nm[64]; snprintf(nm, sizeof nm, "EMOTIONALSENSE_METRO_%s", k_dlg_env[i]); unsetenv(nm); }
                }
                arrived_by_switch = 1; prev_stop = api.stop_s; restarts++;
                link_from = 0;
                printf("shell: restart %d of %s, stop->back %.0f ms\n", restarts, cur, (t_ret - api.stop_s) * 1e3);
            } else if (sw) {
                const char *to = rc == METRO_RUN_SWITCH_CE ? "ce" : "bs";
                link_from = rc == METRO_RUN_SWITCH_LINK ? (!strcmp(cur, "ce") ? 1 : 2) : 0;
                int known = 0;
                for (int i = 0; i < g_ngames; i++) known |= !strcmp(g_game[i].key, to);
                if (!known) g_quit = 1;
                else {
                    cur = to; arrived_by_switch = 1; prev_stop = api.stop_s; switches++;
                    if (config) { av_json = 1; unsetenv("EMOTIONALSENSE_METRO_AUDIO_OFFSET"); unsetenv("EMOTIONALSENSE_METRO_VIDEO_OFFSET"); }
                }
            } else {
                g_quit = 1;
                if (auto_loops && switches < 2 * auto_loops) printf("shell: no switch happened in run %d (rc %d)\n", n + 1, rc);
            }
        } else prev_stop = api.stop_s;
    }
#ifdef _WIN32
    if (owner) { g_wt_stop = 1; SDL_WaitThread(owner, NULL); }
#else
    if (win) SDL_DestroyWindow(win);
    if (!nowindow) SDL_Quit();
#endif
    printf("shell: %d switch(es), %d restart(s), %d failed run(s)\n", switches, restarts, fails);
    return nowindow ? (last_rc == METRO_RUN_FRAMES || last_rc == METRO_RUN_TITLE ? 0 : last_rc) : passthru ? passthru : fails ? 1 : 0;   /* --nowindow: the game's exit code as the executable gave it (--frames reached is 0) */
}
