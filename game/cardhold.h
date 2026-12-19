/* cardhold.h -- the song's title card stays on screen for a moment even when the song loads at once (hle_djmax.c). */
#pragma once

/* Once per host loop turn. */
void metro_card_tick(void);
