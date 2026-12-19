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

void metro_linkdisc_init(const char *data) {
    char probe[1100];
    g_step = 0;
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
#else
void metro_linkdisc_init(const char *data) { (void)data; }
uint32_t metro_linkdisc_drive_stat(uint32_t ra) { (void)ra; return 0; }
int metro_linkdisc_swapped(void) { return 0; }
#endif
