/* unlock.h -- Optional unlock-all for CE-KR (enabled by default: 1 = on, 0 = off). */
#pragma once

/* 1 = on (default, unlocks all locked songs/modes/items), 0 = off (original progression). */
extern int metro_unlock_all;

/* Called once per vblank from host.c. Only modifies entries currently in locked state. */
void metro_unlock_tick(void);
