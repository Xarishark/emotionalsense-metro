/* Numeric-only glyph atlas rules for CE-KR (ULKS-46190). No game pixels or art.
 * Format: { key, tex_w, tex_h, x, y, gw, gh, sym, rot }
 *   sym: 'x' cross, 'o' circle, 's' square, 't' triangle, 'E' SELECT, 'l' L shoulder, 'r' R shoulder. */
{ 0x951db0d06ebe3de0ULL, 128,  64,   1,  1, 18, 18, 's', 0 }, /* Music select footer: Square */
{ 0x951db0d06ebe3de0ULL, 128,  64,  21,  1, 18, 18, 'x', 0 }, /* Music select footer: Cross */
{ 0x951db0d06ebe3de0ULL, 128,  64,  41,  1, 18, 18, 'o', 0 }, /* Music select footer: Circle */
{ 0x951db0d06ebe3de0ULL, 128,  64,   4, 24, 26,  9, 'E', 0 }, /* Music select footer: SELECT pill */
{ 0x6bab35fd12e03e20ULL,  64,  32,   0, 14, 15, 15, 't', 0 }, /* Music select footer: Triangle (Effector) */
{ 0xa758bce6f1106c22ULL, 256, 128, 212,  1, 18, 18, 'x', 0 }, /* Mode select / popup: Cross (Cancel) */
{ 0xa758bce6f1106c22ULL, 256, 128, 232,  1, 18, 18, 'o', 0 }, /* Mode select / popup: Circle (OK) */
{ 0x4ad7e1154543ade9ULL, 256, 128, 212,  1, 18, 18, 'x', 0 }, /* Arcade mode select: Cross (Exit), same layout as 0xa758... */
{ 0x4ad7e1154543ade9ULL, 256, 128, 232,  1, 18, 18, 'o', 0 }, /* Arcade mode select: Circle (OK) */
{ 0xb68b249335656c16ULL, 128,  16,  10,  1, 10,  7, 'l', 0 }, /* Speed slider: L shoulder pill */
{ 0xb68b249335656c16ULL, 128,  16, 105,  1, 10,  7, 'r', 0 }, /* Speed slider: R shoulder pill */
{ 0x715f0a6a82cf075cULL, 128,  64,   3,  2, 18, 18, 's', 0 }, /* Club Tour map footer: Square */
{ 0x715f0a6a82cf075cULL, 128,  64,  23,  2, 18, 18, 'x', 0 }, /* Club Tour map footer: Cross */
{ 0x715f0a6a82cf075cULL, 128,  64,  43,  2, 18, 18, 'o', 0 }, /* Club Tour map footer: Circle */
{ 0xd53a62765d6ac16fULL, 128,  64,   1, 45, 18, 18, 'x', 0 }, /* Club Tour popups: Cross (Cancel) */
{ 0xd53a62765d6ac16fULL, 128,  64,  21, 45, 18, 18, 'o', 0 }, /* Club Tour popups: Circle (OK) */
