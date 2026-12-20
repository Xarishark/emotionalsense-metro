/* buttons.h -- Button glyph style (auto/PlayStation/Xbox/Steam Deck/Nintendo/Keyboard) and menu O/X swap. */
#pragma once

enum {
    METRO_BTN_PLAYSTATION = 0,
    METRO_BTN_XBOX        = 1,
    METRO_BTN_NINTENDO    = 2,
    METRO_BTN_KEYBOARD    = 3,
    METRO_BTN_STEAMDECK   = 4,
    METRO_BTN_AUTO        = 5     /* follows the controller that pressed something last (the default) */
};

/* one of the METRO_BTN_* above, METRO_BTN_AUTO by default */
extern int metro_buttons_style;

/* The option: 0 = circle (the Korean discs' own), 1 = cross, 2 = auto (default: cross, circle on a Nintendo pad, whose A is there). */
extern int metro_confirm_mode;
/* What it resolves to now: 1 = Cross confirms outside the active song. */
extern int metro_confirm_cross;

/* Install glyph atlas rules and ctrl face-swap hook (called once before psp_module_start). */
void metro_buttons_init(void);

/* Called once per vblank from host.c to update glyph map when style or swap state changes. */
void metro_buttons_tick(void);

/* Returns 1 when O/X swap is active right now (outside active gameplay). */
int metro_buttons_swap_now(void);

/* The style in use now: the option, or for METRO_BTN_AUTO the family of the last controller used (PlayStation until one is seen;
 * only the keyboard keeps the current one). Never METRO_BTN_AUTO. */
int metro_buttons_effective_style(void);
/* What `auto` resolved to last; the shell carries it to the next game so a switch keeps the controller's symbols. */
extern int metro_buttons_auto;

/* String name of a button style ("auto", "playstation", "xbox", "steamdeck", "nintendo", "keyboard"). */
const char *metro_buttons_style_name(int style);

/* Label of the left (right = 0) or right shoulder pill in the current style ("L", "LB", "L1", ...), `out` of 4 bytes. */
void metro_buttons_shoulder_label(int right, char out[4]);

/* What the pad shows for the game's Cancel (O/X swap included): a letter, or with *shape a PlayStation shape ('x' or 'o'). */
char metro_buttons_cancel_face(int *shape);
