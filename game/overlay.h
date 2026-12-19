/* overlay.h -- the one host overlay (Round 23). psprecomp takes a single overlay function, so every host feature that draws over
 * the frame (the tribute, the dialogs, later the upscaler notice) registers here and one dispatcher is given to the window. */
#ifndef METRO_OVERLAY_H
#define METRO_OVERLAY_H

#include <stdint.h>

/* `draw` returns 1 when it drew, 0 when it left the frame as it was. `gen` (may be NULL) is psp_window_set_overlay_gen's number for
 * this client: 0 while it has nothing to draw, otherwise a number that changes whenever its picture changes. A client without `gen`
 * counts as animating: the dispatcher then reports 0 (the window calls it every frame). At most METRO_OVERLAY_MAX clients. */
#define METRO_OVERLAY_MAX 8
int metro_overlay_add(int (*draw)(uint32_t *px, int w, int h), uint64_t (*gen)(void));
/* Library mode: drop every registered client (the next init registers its own). */
void metro_overlay_reset(void);

#endif
