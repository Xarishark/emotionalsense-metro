/* texfix.c -- "CUARENT COMBO" -> "CURRENT COMBO" in the song-record panel of the selection (CE-KR, ULKS-46190).
 * The text is stored turned a quarter (reads bottom to top): each letter is ~4 texel rows tall in y. The wrong "A" is at
 * y 62..65 and the "R" that follows it at y 57..60, so the R's rows are copied over the A's (x 137..147 holds the glyph; the
 * background gradient runs along x, so copying along the same x keeps it). Only the key and the numbers are here; if the key
 * does not match (another disc version), nothing is touched. */
#include "edition.h"
#include "texfix.h"

#include <psprecomp/render.h>

static const psp_tex_patch k_patches[] = {
    { 0x475b91c892321343ull, 256, 256, 137, 57, 137, 62, 11, 4 },
};

void metro_texfix_init(void) {
    psp_render_set_tex_patches(k_patches, (int)(sizeof k_patches / sizeof k_patches[0]));
}
