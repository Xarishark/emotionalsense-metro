#include "linkdisc.h"
#include "edition.h"
#include "sosfull.h"
#include <psprecomp/hle.h>
#include "psprecomp/log.h"
#include <psprecomp/mem.h>
#include <stdio.h>
#include <string.h>

#ifdef METRO_LINK_WAIT_CE_RA
static char g_ce[1024];
static char g_bs[1024];      /* this data folder: the Black Square's own disc */
static int g_step;
static int g_drive = -1;    /* -1: not driving; else the step */

void metro_linkdisc_init(const char *data) {
    char probe[1100];
    g_step = 0;
    g_drive = -1;
    snprintf(g_bs, sizeof g_bs, "%s", data);
    if (metro_linkdisc_ce_dir(data, g_ce, sizeof g_ce)) { g_ce[0] = '\0'; return; }
    snprintf(probe, sizeof probe, "%s/disc/PSP_GAME/PARAM.SFO", g_ce);
    FILE *f = fopen(probe, "rb");
    if (!f) g_ce[0] = '\0';
    else fclose(f);
}

uint32_t metro_linkdisc_drive_stat(uint32_t ra) {
    if (ra == METRO_LINK_WAIT_BS_RA && g_step >= 2) {   /* the way back (no shell): the game waits for its own disc */
        if (g_step++ == 2) return 0x01u;   /* not present */
        psp_io_set_disc_root(g_bs);
        metro_sos_full_init();             /* the Black Square's data.tpa edits come back with its disc */
        g_step = 0;
        psp_log("link disc: disc0: is the Black Square disc again\n");
        return 0;
    }
    if (ra != METRO_LINK_WAIT_CE_RA || !g_ce[0] || g_step >= 2) return 0;
    if (g_step++ == 0) return 0x01u;   /* not present */
    metro_sos_full_suspend();
    psp_io_set_disc_root(g_ce);
    psp_log("link disc: disc0: is now the Clazziquai disc\n");
    return 0;
}

int metro_linkdisc_swapped(void) { return g_step >= 2; }

int metro_linkdisc_blocked(void) { return g_ce[0] ? 0 : 1; }

#define TAP 4u              /* vblanks a button is held */
#define PERIOD 45u          /* one retry each three quarters of a second */
static uint64_t g_since;
static uint64_t g_on_item;   /* vblank the carousel reached Link Disc; 0: not there */
static int g_started;        /* START was sent */

void metro_linkdisc_drive_start(void) {
    if (!g_ce[0]) { psp_log("link disc: no Clazziquai disc next to this data\n"); return; }
    g_drive = 0;
    g_since = 0;
    g_on_item = 0;
    g_started = 0;
}
int metro_linkdisc_driving(void) { return g_drive >= 0; }

static void step_to(int step, uint64_t vb) {
    psp_log("link disc: step %d at vblank %llu\n", step, (unsigned long long)vb);
    g_drive = step;
    g_since = vb;
}

/* A screen that is not the expected one, or a step that takes too long: stop pressing and show what the game shows. */
static uint32_t give_up(uint32_t scene, uint64_t vb) {
    psp_log("link disc: gave up at step %d, scene %u, vblank %llu\n", g_drive, scene, (unsigned long long)vb);
    g_drive = -1;
    return 0;
}

uint32_t metro_linkdisc_drive(uint64_t vb, uint32_t scene, int title, uint32_t confirm) {
    if (g_drive < 0) return 0;
    if (!g_since) g_since = vb;
    const uint64_t t = vb - g_since;
    const int tap = t >= PERIOD && t % PERIOD < TAP;
    /* the install is the only long step: the game itself announces "3 minutes" */
    if (t > (g_drive == 4 ? 60u * 60u * 5u : 60u * 20u)) return give_up(scene, vb);
    switch (g_drive) {
    case 0:                              /* wait for the title */
        if (title) step_to(1, vb);
        return 0;
    case 1: {                            /* LEFT until the carousel says Link Disc, then START (the menu can drop a press) */
        if (scene != METRO_SCENE_TITLE) return g_started ? (step_to(2, vb), 0u) : give_up(scene, vb);
        if (psp_read32(psp_read32(METRO_APP_PTR) + METRO_TITLE_ITEM_OFF) != METRO_TITLE_ITEM_LINK) {
            g_on_item = 0;
            return tap ? 0x0080u : 0;
        }
        if (!g_on_item) g_on_item = vb;
        if (vb - g_on_item < PERIOD) return 0;        /* let the slide end */
        if (vb - g_on_item < PERIOD + TAP) { g_started = 1; return 0x0008u; }
        step_to(2, vb);
        return 0;
    }
    case 2:                              /* "insert DJMAX PORTABLE" YES */
        if (scene == METRO_LINK_SCENE_CHOOSE) { step_to(3, vb); return 0; }
        if (scene != METRO_SCENE_TITLE) return give_up(scene, vb);
        return tap ? confirm : 0;
    case 3:                              /* the second entry is Clazziquai */
        if (scene == METRO_LINK_SCENE_INSERT) { step_to(4, vb); return 0; }
        if (scene != METRO_LINK_SCENE_CHOOSE) return give_up(scene, vb);
        /* DOWN three times (the list stops at its end, so a dropped press does not matter), then OK */
        if ((t >= 45 && t < 45 + TAP) || (t >= 75 && t < 75 + TAP) || (t >= 105 && t < 105 + TAP)) return 0x0040u;
        return t >= 3 * PERIOD ? (tap ? confirm : 0) : 0;
    case 4:                              /* "insert Clazziquai" YES, the install, the swap */
        if (metro_linkdisc_swapped()) { step_to(5, vb); return 0; }
        if (scene != METRO_LINK_SCENE_INSERT) return give_up(scene, vb);
        return tap ? confirm : 0;
    default:                             /* "disc verified" OK */
        if (scene == METRO_LINK_SCENE_TITLE) { psp_log("link disc: title reached at vblank %llu\n", (unsigned long long)vb); g_drive = -1; return 0; }
        if (scene != METRO_LINK_SCENE_INSERT) return give_up(scene, vb);
        return tap ? confirm : 0;
    }
}
#else
static int g_has_bs;
void metro_linkdisc_init(const char *data) {
    char probe[1100];
    snprintf(probe, sizeof probe, "%s/editions/bs_kr/disc/PSP_GAME/PARAM.SFO", data);
    FILE *f = fopen(probe, "rb");
    g_has_bs = f != NULL;
    if (f) fclose(f);
}
int metro_linkdisc_blocked(void) { return g_has_bs ? 2 : 1; }
uint32_t metro_linkdisc_drive_stat(uint32_t ra) { (void)ra; return 0; }
int metro_linkdisc_swapped(void) { return 0; }
void metro_linkdisc_drive_start(void) {}
int metro_linkdisc_driving(void) { return 0; }
uint32_t metro_linkdisc_drive(uint64_t vb, uint32_t scene, int title, uint32_t confirm) { (void)vb; (void)scene; (void)title; (void)confirm; return 0; }
#endif
