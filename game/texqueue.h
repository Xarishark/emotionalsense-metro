/* texqueue.h -- the texture upscaler's side in the game (Round 28, docs/tex-upscale.md): tells the launcher when a song is on and shows its notice. */
#pragma once

void metro_texqueue_init(void);   /* registers the notice overlay (a no-op without EMOTIONALSENSE_TEX_QUEUE) */
void metro_texqueue_tick(void);   /* once per vblank: writes <queue>/.scene on a change, reads <queue>/.status about once a second */
