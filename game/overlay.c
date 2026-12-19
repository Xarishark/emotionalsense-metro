/* overlay.c -- see overlay.h. Clients draw in the order they were added (the later one is on top). */
#include "overlay.h"

#include <string.h>

#include <psprecomp/log.h>
#include <psprecomp/window.h>

typedef int (*draw_fn)(uint32_t *, int, int);
typedef uint64_t (*gen_fn)(void);

static draw_fn g_draw[METRO_OVERLAY_MAX];
static gen_fn g_gen[METRO_OVERLAY_MAX];
static int g_n;

static int dispatch(uint32_t *px, int w, int h) {
    int drew = 0;
    for (int i = 0; i < g_n; i++) drew |= g_draw[i](px, w, h);
    return drew;
}

/* 0 when every client is idle; a client without a gen may draw on any frame, so the answer is 0 ("unknown") whenever one exists */
static uint64_t dispatch_gen(void) {
    uint64_t h = 14695981039346656037ull, any = 0;
    for (int i = 0; i < g_n; i++) {
        if (!g_gen[i]) return 0;
        const uint64_t v = g_gen[i]();
        any |= v;
        h = (h ^ v) * 1099511628211ull;
    }
    return any ? h | 1u : 0;
}

int metro_overlay_add(draw_fn draw, gen_fn gen) {
    if (g_n >= METRO_OVERLAY_MAX) {
        psp_log("overlay: registry full (%d), a client will not be drawn\n", METRO_OVERLAY_MAX);
        return -1;
    }
    g_draw[g_n] = draw; g_gen[g_n] = gen; g_n++;
    psp_window_set_overlay(dispatch);
    psp_window_set_overlay_gen(dispatch_gen);
    return 0;
}

/* A second run in the same library: forget the clients registered by the previous run. */
void metro_overlay_reset(void) {
    memset(g_draw, 0, sizeof g_draw);
    memset(g_gen, 0, sizeof g_gen);
    g_n = 0;
}
