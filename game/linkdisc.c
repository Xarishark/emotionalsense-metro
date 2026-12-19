#include "linkdisc.h"
#include "edition.h"
#include "sosfull.h"
#include <psprecomp/hle.h>
#include "psprecomp/log.h"
#include <stdio.h>
#include <string.h>

#ifdef METRO_LINK_WAIT_CE_RA
static char g_ce[1024];
static int g_step;
static int g_drive = -1;    /* -1: not driving; else the step */

void metro_linkdisc_init(const char *data) {
    char probe[1100];
    g_step = 0;
    g_drive = -1;
    if (metro_linkdisc_ce_dir(data, g_ce, sizeof g_ce)) { g_ce[0] = '\0'; return; }
    snprintf(probe, sizeof probe, "%s/disc/PSP_GAME/PARAM.SFO", g_ce);
    FILE *f = fopen(probe, "rb");
    if (!f) g_ce[0] = '\0';
    else fclose(f);
}

uint32_t metro_linkdisc_drive_stat(uint32_t ra) {
    if (ra != METRO_LINK_WAIT_CE_RA || !g_ce[0] || g_step >= 2) return 0;
    if (g_step++ == 0) return 0x01u;   /* not present */
    metro_sos_full_suspend();
    psp_io_set_disc_root(g_ce);
    psp_log("link disc: disc0: is now the Clazziquai disc\n");
    return 0;
}

int metro_linkdisc_swapped(void) { return g_step >= 2; }

#define TAP 4u              /* vblanks a button is held */
#define PERIOD 45u          /* one retry each three quarters of a second */
static uint64_t g_since;

void metro_linkdisc_drive_start(void) {
    if (!g_ce[0]) { psp_log("link disc: no Clazziquai disc next to this data\n"); return; }
    g_drive = 0;
    g_since = 0;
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
    case 1:                              /* CLUB TOUR -> two LEFTs -> Link Disc -> START; the menu drops presses made too soon */
        if (scene != METRO_SCENE_TITLE) return give_up(scene, vb);
        if ((t >= 40 && t < 40 + TAP) || (t >= 80 && t < 80 + TAP)) return 0x0080u;
        if (t >= 130 && t < 130 + TAP) return 0x0008u;
        if (t >= 130 + TAP) step_to(2, vb);
        return 0;
    case 2:                              /* "insert DJMAX PORTABLE" YES */
        if (scene == METRO_LINK_SCENE_CHOOSE) { step_to(3, vb); return 0; }
        if (scene != METRO_SCENE_TITLE) return give_up(scene, vb);
        return tap ? confirm : 0;
    case 3:                              /* the second entry is Clazziquai */
        if (scene == METRO_LINK_SCENE_INSERT) { step_to(4, vb); return 0; }
        if (scene != METRO_LINK_SCENE_CHOOSE) return give_up(scene, vb);
        if (t >= 60 && t < 60 + TAP) return 0x0040u;
        if (t >= 100 && t < 100 + TAP) return confirm;
        return tap && t >= 2 * PERIOD ? confirm : 0;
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
void metro_linkdisc_init(const char *data) { (void)data; }
uint32_t metro_linkdisc_drive_stat(uint32_t ra) { (void)ra; return 0; }
int metro_linkdisc_swapped(void) { return 0; }
void metro_linkdisc_drive_start(void) {}
int metro_linkdisc_driving(void) { return 0; }
uint32_t metro_linkdisc_drive(uint64_t vb, uint32_t scene, int title, uint32_t confirm) { (void)vb; (void)scene; (void)title; (void)confirm; return 0; }
#endif
