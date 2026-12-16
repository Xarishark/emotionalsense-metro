/* tribute.h -- "In memory of our friends / Panamaman" after Supersonic (docs/tribute.md). Always on, English only. */
#pragma once

void metro_tribute_init(void);   /* registers the host overlay (the window may not exist: then it is a no-op) */
void metro_tribute_shutdown(void);   /* library mode: frees the coverage buffers before unload */
void metro_tribute_tick(void);   /* once per vblank: starts the game's own UI fade on the last note */
