/* Numeric-only glyph atlas rules for BS-KR (ULKS-46189). No game pixels or art. Same format as ce_kr_glyphs.inc:
 * { key, tex_w, tex_h, x, y, gw, gh, sym, rot }  sym: 'x' cross, 'o' circle, 's' square, 't' triangle, 'l' L shoulder, 'r' R shoulder.
 * Keys come from EMOTIONALSENSE_TEX_DUMP / EMOTIONALSENSE_DRAW_TRACE on the disc's own screens (docs/buttons.md). */
{ 0x8e107574e5134fa2ULL, 128,  64,   1,  1, 18, 18, 's', 0 }, /* Music select footer: Square */
{ 0x8e107574e5134fa2ULL, 128,  64,  21,  1, 18, 18, 'x', 0 }, /* Music select footer: Cross */
{ 0x8e107574e5134fa2ULL, 128,  64,  41,  1, 18, 18, 'o', 0 }, /* Music select footer: Circle */
{ 0x7c7bf6a9c73e5e82ULL, 128,  64,   1,  1, 18, 18, 's', 0 }, /* Freestyle select footer (English text): Square */
{ 0x7c7bf6a9c73e5e82ULL, 128,  64,  21,  1, 18, 18, 'x', 0 }, /* Freestyle select footer: Cross */
{ 0x7c7bf6a9c73e5e82ULL, 128,  64,  41,  1, 18, 18, 'o', 0 }, /* Freestyle select footer: Circle */
{ 0x7c7bf6a9c73e5e82ULL, 128,  64,   5, 25, 26,  7, 'E', 0 }, /* Freestyle select footer: SELECT pill */
{ 0xdd87d43233da706cULL,  64,  64,  25, 45, 18, 18, 's', 0 }, /* Club Tour map footer: Square */
{ 0xdd87d43233da706cULL,  64,  64,  45, 24, 18, 18, 'x', 0 }, /* Club Tour map footer: Cross */
{ 0xdd87d43233da706cULL,  64,  64,  45, 44, 18, 18, 'o', 0 }, /* Club Tour map footer: Circle */
{ 0x24e83d0fff4c2e67ULL,  64,  32,   1, 15, 12, 12, 't', 0 }, /* Music select footer: Triangle (Effector) */
{ 0x6a471c3d7d146922ULL, 128,  64,   1, 45, 18, 18, 'x', 0 }, /* Popup buttons: Cross (cancel) */
{ 0x6a471c3d7d146922ULL, 128,  64,  21, 45, 18, 18, 'o', 0 }, /* Popup buttons: Circle (confirm) */
{ 0x7d375dc78d256903ULL, 128,  16,  10,  1, 10,  7, 'l', 0 }, /* Music select speed bar: L shoulder pill */
{ 0x7d375dc78d256903ULL, 128,  16, 109,  1, 10,  7, 'r', 0 }, /* Music select speed bar: R shoulder pill */
{ 0xed7ef856d02e2adfULL, 256,  64,  32, 36, 10,  7, 'l', 0 }, /* Pause menu speed slider: L shoulder pill */
{ 0xed7ef856d02e2adfULL, 256,  64, 131, 36, 10,  7, 'r', 0 }, /* Pause menu speed slider: R shoulder pill */
