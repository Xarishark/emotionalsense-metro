/* buttons.c -- Optional button glyph repainting and outside-song O/X confirm swap. */

#include "edition.h"
#include "buttons.h"
#include "calibrate.h"

#if METRO_HAS_BUTTONS

#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>
#include <psprecomp/render.h>
#include <psprecomp/window.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int metro_buttons_style = METRO_BTN_AUTO;
int metro_confirm_cross = 1;
int metro_confirm_mode = 2;

static int g_cur_map_id = -1;

static const psp_glyph_rule k_glyph_rules[] = {
#ifdef METRO_GLYPH_RULES_INC
#include METRO_GLYPH_RULES_INC
#endif
};

const char *metro_buttons_style_name(int style) {
    switch (style) {
    case METRO_BTN_AUTO:     return "auto";
    case METRO_BTN_XBOX:     return "xbox";
    case METRO_BTN_STEAMDECK: return "steamdeck";
    case METRO_BTN_NINTENDO: return "nintendo";
    case METRO_BTN_KEYBOARD: return "keyboard";
    default:                 return "playstation";
    }
}

/* Test aid: EMOTIONALSENSE_METRO_TEST_PAD="1@0,2@600" fakes psp_window_pad_kind (kind@vblank, in order) so the automatic switch can be
 * scripted without two controllers. */
static int pad_kind(void) {
    static const char *spec = (const char *)1;
    if (spec == (const char *)1) { spec = getenv("EMOTIONALSENSE_METRO_TEST_PAD"); if (spec && !*spec) spec = NULL; }
    if (!spec) return psp_window_pad_kind();
    int kind = 0;
    const uint64_t vb = psp_display_vblanks();
    for (const char *p = spec; *p;) {
        char *e;
        const int k = (int)strtol(p, &e, 10);
        if (*e != '@') break;
        const unsigned long long at = strtoull(e + 1, &e, 10);
        if (vb >= at) kind = k;
        if (*e != ',') break;
        p = e + 1;
    }
    return kind;
}

#ifdef __ANDROID__
int metro_buttons_auto = METRO_BTN_PLAYSTATION;   /* what `auto` resolved to last; the touch buttons are the PSP's */
#else
int metro_buttons_auto = METRO_BTN_XBOX;          /* what `auto` resolved to last; Xbox until a controller says otherwise */
#endif

int metro_buttons_effective_style(void) {
    if (metro_buttons_style != METRO_BTN_AUTO) return metro_buttons_style;
    switch (pad_kind()) {            /* 1 Xbox, 2 PlayStation, 3 Switch, 4 Steam Deck */
    case 1: metro_buttons_auto = METRO_BTN_XBOX; break;
    case 2: metro_buttons_auto = METRO_BTN_PLAYSTATION; break;
    case 3: metro_buttons_auto = METRO_BTN_NINTENDO; break;
    case 4: metro_buttons_auto = METRO_BTN_STEAMDECK; break;
    default: break;                  /* keyboard only, or no pad yet: keep the current one */
    }
    return metro_buttons_auto;
}

int metro_buttons_swap_now(void) {
    /* resolved at the moment of use: the first press on a Nintendo pad must already see its kind */
    metro_confirm_cross = metro_confirm_mode == 2 ? metro_buttons_effective_style() != METRO_BTN_NINTENDO : metro_confirm_mode;
    if (!metro_confirm_cross) return 0;
    if (metro_calibrate_active() >= 2) return 0;
    uint32_t scene = psp_read32(METRO_SCENE_WORD);
    if (scene != METRO_SCENE_MAINGAME) return 1;
    uint32_t app = psp_read32(METRO_APP_PTR);
    if (app >= 0x08000000u && app < 0x0A000000u) {
        /* Inside MainGame, swap only when paused (ScorePlayer state == 2). */
        return psp_read32(app + METRO_MG_OFF_SP_STATE) == 2u;
    }
    return 0;
}

static psp_glyph_look resolve_face_look(int style, int swap, int sym) {
    static const char SYM[4] = { 'x', 'o', 's', 't' };
    psp_glyph_look r;
    memset(&r, 0, sizeof r);

    int phys = (swap && sym < 2) ? (1 - sym) : sym;

    if (style == METRO_BTN_XBOX || style == METRO_BTN_STEAMDECK) {
        static const char XB[4] = { 'A', 'B', 'x', 'Y' };
        static const uint32_t COL[4] = { 0x6CC04Au, 0xE8453Cu, 0x3F8CF2u, 0xF2C230u };
        r.letter = XB[phys];
        r.rgb = style == METRO_BTN_XBOX ? COL[phys] : 0xFFFFFFu;   /* the Deck has the Xbox layout in white */
        return r;
    }
    if (style == METRO_BTN_NINTENDO) {
        static const char NW[4] = { 'B', 'A', 'Y', 'x' };
        r.letter = NW[phys];
        r.rgb = 0xFFFFFFu;
        return r;
    }
    if (style == METRO_BTN_KEYBOARD) {
        /* psprecomp 3cd2487 rasterizes A, B, X, Y; map circle->X and square->A, keep cross/triangle. */
        /* shortcut: only A B X Y can be drawn, so a remapped key shows the PSP symbol; needs a glyph font to show any key */
        char key[16] = "";
        if (phys == 1) { psp_window_key_name("circle", key, sizeof key); if (!strcmp(key, "x")) { r.letter = 'x'; r.rgb = 0xE8E8E8u; return r; } }
        if (phys == 2) { psp_window_key_name("square", key, sizeof key); if (!strcmp(key, "a")) { r.letter = 'A'; r.rgb = 0xE8E8E8u; return r; } }
        r.shows = SYM[phys];
        return r;
    }
    r.shows = SYM[phys];
    return r;
}

static psp_glyph_look resolve_pill_look(int style, int which) {
    psp_glyph_look r;
    memset(&r, 0, sizeof r);
    static const char *const PS[4] = { "", "", "L",  "R"  };
    static const char *const XB[4] = { "M", "V", "LB", "RB" };
    static const char *const NW[4] = { "+", "-", "L",  "R"  };
    static const char *const KB[4] = { "", "", "L",  "R"  };
    static const char *const SD[4] = { "M", "V", "L1", "R1" };
    const char *const *tbl = PS;
    if (style == METRO_BTN_XBOX) tbl = XB;
    else if (style == METRO_BTN_STEAMDECK) tbl = SD;
    else if (style == METRO_BTN_NINTENDO) tbl = NW;
    else if (style == METRO_BTN_KEYBOARD) tbl = KB;
    const char *t = (which >= 0 && which < 4) ? tbl[which] : "";
    for (int i = 0; t[i] && i < 3; i++) r.label[i] = t[i];
    r.rgb = t[0] ? 0xFFFFFFu : 0u;
    return r;
}

/* The label of the left (right = 0) or right shoulder pill of the current style ("L", "LB", "L1", ...) for the host's widgets. */
void metro_buttons_shoulder_label(int right, char out[4]) {
    const psp_glyph_look l = resolve_pill_look(metro_buttons_effective_style(), 2 + (right ? 1 : 0));
    memcpy(out, l.label, 4);
    if (!out[0]) { out[0] = right ? 'R' : 'L'; out[1] = 0; }
}

char metro_buttons_cancel_face(int *shape) {
    const psp_glyph_look l = resolve_face_look(metro_buttons_effective_style(), metro_buttons_swap_now(), METRO_NATIVE_CONFIRM_CROSS);
    *shape = !l.letter;
    return l.letter ? (char)l.letter : (char)l.shows;
}

void metro_buttons_init(void) {
    int n = (int)(sizeof k_glyph_rules / sizeof k_glyph_rules[0]);
    psp_render_set_glyph_rules(k_glyph_rules, n);
    psp_ctrl_set_face_swap(metro_confirm_mode != 0, metro_buttons_swap_now);
    g_cur_map_id = -1;
    metro_buttons_tick();
}

void metro_buttons_tick(void) {
    int style = metro_buttons_effective_style();
    int swap = metro_buttons_swap_now();
    /* Keep id=0 for untouched PlayStation original so default path has zero overhead. */
    int id = (style == METRO_BTN_PLAYSTATION && !swap) ? 0 : (style * 2 + swap + 1);
    if (id == g_cur_map_id) return;

    psp_glyph_map m;
    memset(&m, 0, sizeof m);
    m.id = (uint32_t)id;
    for (int sym = 0; sym < 4; sym++) {
        m.look[sym] = resolve_face_look(style, swap, sym);
    }
    for (int w = 0; w < 4; w++) {
        m.look[4 + w] = resolve_pill_look(style, w);
    }
    psp_render_set_glyph_map(&m);
    psp_log("buttons: style=%s confirm=%s (map=%d)\n",
            metro_buttons_style_name(style), swap ? "cross" : "circle", id);
    g_cur_map_id = id;
}
#else /* edition without this feature: the options stay accepted and have no effect */
int metro_buttons_style = METRO_BTN_AUTO;
int metro_confirm_cross = 0;
int metro_confirm_mode = 2;
const char *metro_buttons_style_name(int style) { (void)style; return "auto"; }
int metro_buttons_effective_style(void) { return METRO_BTN_PLAYSTATION; }
int metro_buttons_swap_now(void) { return 0; }
void metro_buttons_shoulder_label(int right, char out[4]) { out[0] = right ? 'R' : 'L'; out[1] = 0; }
char metro_buttons_cancel_face(int *shape) { *shape = 1; return 'x'; }
void metro_buttons_init(void) {}
void metro_buttons_tick(void) {}
#endif
