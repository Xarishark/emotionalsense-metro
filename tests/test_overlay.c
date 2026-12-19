/* Every overlay client of the game must fit in the registry: tribute, speed, texqueue (texture pack on), dialog, calibrate. */
#undef NDEBUG
#include "../game/overlay.h"

#include <psprecomp/log.h>
#include <psprecomp/window.h>

#include <assert.h>
#include <stdio.h>

void psp_window_set_overlay(psp_overlay_fn fn) { (void)fn; }
void psp_window_set_overlay_gen(psp_overlay_gen_fn fn) { (void)fn; }
void psp_log(const char *fmt, ...) { (void)fmt; }

static int draw(uint32_t *px, int w, int h) { (void)px; (void)w; (void)h; return 0; }

int main(void) {
    for (int i = 0; i < 5; i++) assert(metro_overlay_add(draw, 0) == 0);
    puts("overlay: ok");
    return 0;
}
