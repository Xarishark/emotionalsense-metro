/* Link Disc (Black Square + Clazziquai): the original game asks the player to swap the UMD; here the host does it. See docs/link-disc.md. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* The Clazziquai data folder that owns the Black Square one `data` ("<ce>/editions/bs_kr"), or -1 if `data` is not laid out so. */
int metro_linkdisc_ce_dir(const char *data, char *out, size_t cap);

/* After psp_io_set_root: remembers the Clazziquai disc if it is prepared. */
void metro_linkdisc_init(const char *data);

/* The answer for sceUmdGetDriveStat asked from `ra`, or 0 for the usual "disc ready". The screen that waits for the Clazziquai
 * UMD sees an empty drive once, then finds that disc in it. */
uint32_t metro_linkdisc_drive_stat(uint32_t ra);

/* 1 once disc0: is the Clazziquai disc. */
int metro_linkdisc_swapped(void);
