/* buttons.h -- Optional button glyph style (PlayStation/Xbox/Nintendo/Keyboard) and menu O/X swap. */
#pragma once

enum {
    METRO_BTN_PLAYSTATION = 0,
    METRO_BTN_XBOX        = 1,
    METRO_BTN_NINTENDO    = 2,
    METRO_BTN_KEYBOARD    = 3
};

/* 0 = playstation (default), 1 = xbox, 2 = nintendo, 3 = keyboard */
extern int metro_buttons_style;

/* 0 = original (default, Circle confirms), 1 = cross (Cross confirms outside active song) */
extern int metro_confirm_cross;

/* Install glyph atlas rules and ctrl face-swap hook (called once before psp_module_start). */
void metro_buttons_init(void);

/* Called once per vblank from host.c to update glyph map when style or swap state changes. */
void metro_buttons_tick(void);

/* Returns 1 when O/X swap is active right now (outside active gameplay). */
int metro_buttons_swap_now(void);

/* String name of a button style ("playstation", "xbox", "nintendo", "keyboard"). */
const char *metro_buttons_style_name(int style);
