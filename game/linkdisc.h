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

/* Link Disc asked from a title under the shell (L+R): from a fresh boot the game's own menus are pressed up to the Link Disc title.
 * `title` is 1 when the normal title is up and steady; `confirm` is the game's OK button. While driving, the returned pad is all
 * the game sees. */
void metro_linkdisc_drive_start(void);
int metro_linkdisc_driving(void);
uint32_t metro_linkdisc_drive(uint64_t vb, uint32_t scene, int title, uint32_t confirm);
