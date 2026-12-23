/* dialog.c -- the host's dialogs on the title screen (Round 23, docs/options-dialog.md).
 *
 * Cancel (the game's cross in a menu; circle with --confirm cross) or Esc on the title asks "Quit the game?". SELECT opens the
 * options of the recomp. Both are drawn by the host over the presented frame (overlay.c) in the look of the game's own question
 * box: a light grey panel with rounded corners and a thin gold border, dark text, the chosen answer on a red bar with white text.
 * Shapes are distance functions, texts are Noto Sans through mfont.c at run time: nothing of the game's art is used or read.
 * While a dialog is open the game reads no button at all.
 *
 * The title is told by the scene machine: scene METRO_SCENE_TITLE, whose object (vtable METRO_TITLE_CLASS) has a byte at
 * METRO_TITLE_FLAG_OFF that is 1 on the title proper and 0 in the mode list after START (cancel there goes back by itself). */

#include "edition.h"
#include "dialog.h"
#include "linkdisc.h"

int metro_switch_enabled, metro_skip_opening, metro_shell_mode, metro_link_from;
static volatile int g_skip_done;
int metro_skip_active(void) { return metro_skip_opening && !g_skip_done; }
static volatile int g_switch_req;
/* the switch fades: the title goes to black before the game is unloaded, the next title comes up from black */
#define FADE_FRAMES 15u                          /* 0.25 s each way */
static volatile uint64_t g_fade_out_vb, g_fade_in_vb;   /* vblank + 1 the fade started; 0 = none */
static volatile int g_fade_target;
int metro_switch_request(void) { return g_switch_req; }

#if METRO_HAS_DIALOG

#include "av_offset.h"
#include "buttons.h"
#include "calibrate.h"
#include "edition.h"
#include "fever.h"
#include "bsplay.h"
#include "mfont.h"
#include "opt_json.h"
#include "overlay.h"
#include "score.h"
#include "speed.h"
#include "version.h"

#include <psprecomp/hle.h>
#include <psprecomp/audio_hist.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>
#include <psprecomp/window.h>

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host_compat.h"

#define PAD_SELECT 0x0001u
#define PAD_UP     0x0010u
#define PAD_RIGHT  0x0020u
#define PAD_DOWN   0x0040u
#define PAD_LEFT   0x0080u
#define PAD_LT     0x0100u
#define PAD_RT     0x0200u
#define PAD_START  0x0008u
/* the filter sees the pad after the face swap: the game's own "OK" and "Cancel" */
#define PAD_CONFIRM (METRO_NATIVE_CONFIRM_CROSS ? 0x4000u : 0x2000u)
#define PAD_CANCEL  (METRO_NATIVE_CONFIRM_CROSS ? 0x2000u : 0x4000u)
#define ARM_FRAMES  20          /* the title steady for this many reads before a press counts */

/* ---- the options: only what the recomp has and can change with the game open (or by restarting it) ---- */
enum { LIVE_NO, LIVE_YES };
typedef struct { const char *key, *label; int tab, live, n; const char *val[8], *str[8]; int bs, ce; } opt_def;   /* bs: only where METRO_HAS_BSPLAY; ce: only where METRO_HAS_FEVER (both editions since R71) */
static const char *const k_tabs[] = { "Game", "Controls", "Video and audio" };
#define NTABS 3
static const opt_def k_opt[] = {
    { "speed", "Auto velocity", 0, LIVE_YES, 2, { "original", "respect" }, { "Original", "Respect" } },
    { "fever", "Auto fever", 0, LIVE_YES, 2, { "original", "respect" }, { "Original", "Respect" }, 0, 1 },
    { "score", "Score (1,000,000 points)", 0, LIVE_YES, 2, { "original", "respect" }, { "Original", "Respect" } },
    { "judgment", "Judgment windows", 0, LIVE_YES, 3, { "original", "portable3", "respect" }, { "Original", "Portable 3", "Respect" } },
    { "unlock_all", "Unlock everything", 0, LIVE_NO, 2, { "on", "off" }, { "On", "Off" } },
    { "key_match", "Wrong key on a note", 0, LIVE_YES, 2, { "original", "strict" }, { "Counts (original)", "Strict (BREAK)" }, 1 },
    { "green_notes", "Green notes", 0, LIVE_YES, 2, { "original", "normal" }, { "Original", "Normal" }, 1 },
    { "check_update", "Check for updates", 0, LIVE_YES, 1, { "open" }, { "Check >" } },
    { "buttons", "Button symbols", 1, LIVE_NO, 6, { "auto", "playstation", "xbox", "steamdeck", "nintendo", "keyboard" },
      { "Auto", "PlayStation", "Xbox", "Steam Deck", "Nintendo", "Keyboard" } },
    { "confirm", "Confirm button", 1, LIVE_NO, 3, { "auto", "cross", "circle" }, { "Auto", "\xC3\x97", "\xE2\x97\x8B" } },   /* x and o */
#ifndef __ANDROID__
    { "keymap", "Keyboard", 1, LIVE_YES, 1, { "open" }, { "Set keys >" } },
#endif
#ifdef __ANDROID__
    { "touch_haptics", "Touch haptics", 1, LIVE_YES, 4,
      { "off", "low", "medium", "high" }, { "Off", "Low", "Medium", "High" } },
#endif
    { "high_fps", "Frame rate limit", 2, LIVE_NO, 8, { "auto", "off", "on", "75", "90", "120", "144", "240" },
      { "Auto", "Fixed", "Unlimited", "75 Hz", "90 Hz", "120 Hz", "144 Hz", "240 Hz" } },
#ifndef __ANDROID__
    { "vrr", "VRR (G-Sync/FreeSync)", 2, LIVE_NO, 3, { "auto", "on", "off" }, { "Auto", "On", "Off" } },
#endif
    { "tex_pack", "AI texture pack", 2, LIVE_NO, 3, { "auto", "on", "off" }, { "Auto", "On", "Off" } },
    { "tex_model", "AI texture model", 2, LIVE_NO, 2, { "avideo4", "dat2" }, { "avideo4", "DAT2" } },
    { "tex_filter", "Texture filter", 2, LIVE_NO, 2, { "off", "lanczos" }, { "Off", "Lanczos 4x" } },
    { "audio_buf", "Audio buffer", 2, LIVE_NO, 4, { "auto", "low", "normal", "high" }, { "Auto", "Low", "Normal", "High" } },
    { "calibrate_av", "Calibrate audio & video", 2, LIVE_YES, 1, { "open" }, { "Open >" } },
};
#define NOPT ((int)(sizeof k_opt / sizeof k_opt[0]))
#define OPT_ROWS 6

/* The keyboard list (the "Keyboard" row): the 16 actions of the window's map and "Restore default keys". OK on an action waits for
 * a key (the window hands it over, nothing reaches the game); Esc or the pad's cancel gives up. Saved as launcher.json "keymap". */
static const char *const k_kb_act[] = { "D-pad up", "D-pad down", "D-pad left", "D-pad right", "Cross", "Circle", "Square", "Triangle",
                                        "L", "R", "START", "SELECT", "Stick left", "Stick right", "Trigger L (LT)", "Trigger R (RT)" };
#define KB_ACTIONS ((int)(sizeof k_kb_act / sizeof k_kb_act[0]))
#define KB_ROWS (KB_ACTIONS + 1)
static atomic_int g_kb;             /* the list is open */
static int g_kb_row, g_kb_top;
static int g_kb_cap;                /* waiting for a key */
static int g_kb_msg;                /* reads left of "That key cannot be used" */
static int g_kb_wait;               /* ignore the pad until every button is up (the key may still be held) */

static atomic_int g_open;           /* the yes/no box */
static atomic_int g_sel;            /* 0 yes, 1 no */
static atomic_int g_opt_open;       /* the options */
static atomic_int g_opt_req;        /* external request (e.g. Android title overlay) to open options */
static atomic_int g_on_title;
static atomic_int g_on_link;          /* the Link Disc title reached from a menu entry */
static atomic_int g_note;             /* the box of a Link Disc entry that cannot work here: metro_linkdisc_blocked() */
static atomic_int g_touch_haptics = 2; /* 0=off, 1=low, 2=medium, 3=high */
static int g_restart;               /* the yes/no box was opened from the options: 1 "Restart the game?", 2 "Restart to apply the changes?" */
static int g_enabled = 1;
static int g_tab, g_row, g_top;
static int g_vis[NOPT], g_nvis;     /* option indexes of the current tab */
static int g_launcher_row;          /* "Restart the game" and "Open the launcher" end every tab, when a launcher started the game */
static int g_val[NOPT];             /* current value index; -1 until the first open */
static int g_run[NOPT];             /* the values this run of the game started with */
static int g_val_init;
static int title_reads, prev_cancel, prev_dir, prev_confirm, prev_select, prev_lr, hold_mask, prev_sw;
static const char *g_seed[NOPT];
static char g_root[1100];
static int g_exit_code;

int metro_dialog_exit_code(void) {
    int cal = metro_calibrate_exit_code();
    return cal ? cal : g_exit_code;
}

int metro_dialog_on_title(void) {
    return atomic_load(&g_on_title) && !atomic_load(&g_opt_open) && !atomic_load(&g_open) && !atomic_load(&g_note) && !metro_calibrate_active();
}

int metro_dialog_active(void) {
    if (atomic_load(&g_opt_open)) return 2;
    if (atomic_load(&g_open) || atomic_load(&g_note)) return 1;
    return 0;
}

int metro_dialog_touch_haptics(void) {
    return atomic_load(&g_touch_haptics);
}

void metro_dialog_request_options(void) {
    if (metro_dialog_on_title()) atomic_store(&g_opt_req, 1);
}

static int opt_find(int o, const char *v) {
    for (int i = 0; v && i < k_opt[o].n; i++) if (!strcmp(k_opt[o].val[i], v)) return i;
    return -1;
}

void metro_dialog_seed(const char *key, const char *val) {
    for (int o = 0; o < NOPT; o++) if (!strcmp(k_opt[o].key, key)) g_seed[o] = (val && *val) ? val : NULL;
}

/* under RecompLauncher or Quiver they update the program: nothing is offered */
static int managed_install(void) { return getenv("RECOMPLAUNCHER") || getenv("RECOMPLAUNCHER_DATA"); }

static void select_tab(int t) {
    g_tab = t; g_row = 0; g_top = 0; g_nvis = 0;
    for (int o = 0; o < NOPT; o++) if (k_opt[o].tab == t && (!k_opt[o].bs || METRO_HAS_BSPLAY) && (!k_opt[o].ce || METRO_HAS_FEVER)
                                    && !(!strcmp(k_opt[o].key, "check_update") && (managed_install() || !g_launcher_row))) g_vis[g_nvis++] = o;
}

/* The update dialog. The network and the download are the launcher's (metro_appupdate.py, AppUpdate.kt): it writes
 * <data>/new_version.txt after its daily check, and answers <data>/update_check.req with <data>/update_check.ans. */
enum { UPD_NONE, UPD_CHECKING, UPD_AVAILABLE, UPD_LATEST, UPD_FAILED };
static atomic_int g_upd;
static char g_new[24];              /* the newer version */
static uint64_t g_upd_vb;           /* when the check was asked for, then when its answer came up */
#define UPD_ARM_VB 60               /* a press meant for the opening or the title does not answer the dialog */
#define UPD_SHOWN "EMOTIONALSENSE_UPDATE_SHOWN"   /* in the environment: the shell reloads this library on every switch */

static void data_path(char *out, size_t n, const char *name) { snprintf(out, n, "%s/%s", g_root, name); }

/* the first line of <data>/name */
static int read_line(const char *name, char *out, size_t n) {
    char path[1100];
    data_path(path, sizeof path, name);
    FILE *f = g_root[0] ? fopen(path, "rb") : NULL;
    if (!f) return 0;
    const int ok = fgets(out, (int)n, f) != NULL;
    fclose(f);
    if (ok) out[strcspn(out, "\r\n")] = 0;
    return ok;
}

/* what the file says if it is a version number, else "" */
static void take_version(const char *s) {
    char v[sizeof g_new];
    snprintf(v, sizeof v, "%s", s);
    if (v[0] < '0' || v[0] > '9') v[0] = 0;
    v[strspn(v, "0123456789.-rc")] = 0;
    memcpy(g_new, v, sizeof g_new);
}

static void update_open(int state) {
    atomic_store(&g_sel, state == UPD_AVAILABLE ? 1 : 0);   /* default: Later */
    atomic_store(&g_upd, state);
    if (state != UPD_CHECKING) g_upd_vb = psp_display_vblanks();
    if (state == UPD_AVAILABLE) host_setenv_if_unset(UPD_SHOWN, "1");
    psp_log("update: dialog %d\n", state);
}

static void update_ask(void) {
    char path[1100];
    data_path(path, sizeof path, "update_check.ans");
    remove(path);
    data_path(path, sizeof path, "update_check.req");
    FILE *f = fopen(path, "wb");
    if (f) fclose(f);
    g_upd_vb = psp_display_vblanks();
    update_open(f ? UPD_CHECKING : UPD_FAILED);
}

static void update_poll(void) {
    char s[sizeof g_new];
    if (read_line("update_check.ans", s, sizeof s)) {
        char path[1100];
        data_path(path, sizeof path, "update_check.ans");
        remove(path);
        take_version(s);
        update_open(g_new[0] ? UPD_AVAILABLE : !strcmp(s, "none") ? UPD_LATEST : UPD_FAILED);
    } else if (psp_display_vblanks() - g_upd_vb > 30 * 60) {
        update_open(UPD_FAILED);
    }
}

static int rows_total(void) { return g_nvis + 2 * g_launcher_row; }

/* the values come from what the game started with, then launcher.json, then the first one (the launcher's default); once the
 * dialog has been open they stay as the player left them */
static void open_options(void) {
    if (!g_val_init) {
        char buf[64];
        for (int o = 0; o < NOPT; o++) {
            int i = opt_find(o, g_seed[o]);
            if (i < 0 && g_root[0] && es_json_get(g_root, k_opt[o].key, buf, sizeof buf)) i = opt_find(o, buf);
            if (i < 0 && !strcmp(k_opt[o].key, "touch_haptics")) i = 2;
            g_val[o] = g_run[o] = i < 0 ? 0 : i;
        }
        g_val_init = 1;
    }
    select_tab(0);
    atomic_store(&g_opt_open, 1);
    psp_log("options: dialog opened at vblank %llu\n", (unsigned long long)psp_display_vblanks());
}

/* writes the value to launcher.json and applies it when the option is live */
static void opt_set(int o, int i) {
    const opt_def *d = &k_opt[o];
    g_val[o] = i;
    int w = g_root[0] ? es_json_set(g_root, d->key, d->val[i]) : -1;
    /* an "off" chosen here is the player's: without the mark the launcher would take it for the old default */
    if (g_root[0] && !strcmp(d->key, "tex_pack")) es_json_set(g_root, "tex_pack_migrated", "true");
    if (!strcmp(d->key, "speed")) metro_speed_respect = i;
    else if (!strcmp(d->key, "fever")) metro_fever_respect = i;
    else if (!strcmp(d->key, "score")) metro_score_respect = i;
    else if (!strcmp(d->key, "judgment")) metro_judgment = i;
    else if (!strcmp(d->key, "key_match")) metro_bs_key_strict = i;
    else if (!strcmp(d->key, "green_notes")) metro_bs_green_normal = i;
    else if (!strcmp(d->key, "touch_haptics")) atomic_store(&g_touch_haptics, i);
    psp_log("options: %s = %s (%s, %s)\n", d->key, d->val[i], d->live ? "live" : "after a restart", w == 0 ? "saved" : "not saved");
}

/* a restart-only option differs from what the game runs with, and something can restart it (the shell, or the launcher that waits) */
static int restart_pending(void) {
    if (!metro_shell_mode && !g_launcher_row) return 0;
    for (int o = 0; o < NOPT; o++) if (!k_opt[o].live && g_val[o] != g_run[o]) return 1;
    return 0;
}

static void restart_undo(void) {
    for (int o = 0; o < NOPT; o++) if (!k_opt[o].live && g_val[o] != g_run[o]) opt_set(o, g_run[o]);
}

static void opt_change(int row, int dir) {
    if (row >= g_nvis) return;
    const int o = g_vis[row], n = k_opt[o].n;
    if (!strcmp(k_opt[o].key, "calibrate_av") || !strcmp(k_opt[o].key, "check_update") || !strcmp(k_opt[o].key, "keymap")) return;
    opt_set(o, (g_val[o] + dir + n) % n);
}

static void kb_save(void) {   /* the map is applied already */
    char spec[1100];
    if (psp_window_get_keymap(spec, sizeof spec) == 0 && g_root[0]) {
        const int w = es_json_set(g_root, "keymap", spec);
        psp_log("options: keymap = '%s' (%s)\n", spec, w == 0 ? "saved" : "not saved");
    }
}

/* the row's action gets this key; NULL: the last row, back to the default map */
static void kb_apply(const char *name) {
    if (!name) psp_window_keymap_reset();
    else if (psp_window_set_key(psp_window_action_name(g_kb_row), name) != 0) { g_kb_msg = 150; return; }
    kb_save();
}

/* Again on the title and on the list: a layout's own key ("\xC3\xA7") may only get a name once the window has the keyboard.
 * shortcut: a key the current layout lacks is dropped by the next change made in this list */
static void kb_load(void) {
    char keys[1100];
    if (!g_root[0]) return;
    es_json_get(g_root, "keymap", keys, (int)sizeof keys);
    const int bad = psp_window_set_keymap(keys);
    if (bad) psp_log("keymap: '%s' (%d refused)\n", keys, bad);
}

static int on_title(void) {
    if (psp_read32(METRO_SCENE_WORD) != METRO_SCENE_TITLE) return 0;
    const uint32_t app = psp_read32(METRO_APP_PTR);
    if (app < 0x08000000u || app >= 0x0A000000u) return 0;
    return psp_read32(app) == METRO_TITLE_CLASS && psp_read8(app + METRO_TITLE_FLAG_OFF) == 1u;
}

static void open_dialog(int restart) {
    g_restart = restart;
    atomic_store(&g_sel, 1);        /* default: No */
    atomic_store(&g_open, 1);
    psp_log("exit: %s opened\n", restart ? "restart confirmation" : "confirmation");
}

static float fade_alpha(void) {
    const uint64_t vb = psp_display_vblanks() + 1;
    if (g_fade_out_vb) { const float a = (float)(vb - g_fade_out_vb) / FADE_FRAMES; return a > 1.0f ? 1.0f : a; }
    if (g_fade_in_vb && vb - g_fade_in_vb < FADE_FRAMES) return 1.0f - (float)(vb - g_fade_in_vb) / FADE_FRAMES;
    return 0.0f;
}

/* Called by psprecomp for every read of the pad; returns what the game sees. */
static uint32_t dialog_filter(uint32_t btns) {
    psp_audio_mute(metro_linkdisc_driving());   /* no sound while the menus are driven to the Link Disc title */
    if (metro_skip_opening) {   /* START, two vblanks in ten, until the opening ends (title, or save creation on an empty ms/) */
        int done = g_skip_done;
        const uint64_t vb = psp_display_vblanks();
        const uint32_t sc = psp_read32(METRO_SCENE_WORD);
        if (!done && sc != METRO_SCENE_BOOT && sc < 0x1Eu) {
            done = 1;
            if (sc == METRO_SCENE_TITLE)
                psp_log("skip: title at vblank %llu, %llu video frame(s) of the opening were drawn\n", (unsigned long long)vb, metro_mpeg_frames);
            else
                psp_log("skip: left boot (scene %u) at vblank %llu, %llu video frame(s) of the opening were drawn\n", sc, (unsigned long long)vb, metro_mpeg_frames);
        } else if (!done && vb >= 900) {
            done = 1;
            psp_log("skip: gave up at vblank %llu, no title\n", (unsigned long long)vb);
        } else if (!done && vb >= 6 && vb % 10 < 2) btns |= 0x0008u;
        if (done && !g_skip_done && sc == METRO_SCENE_TITLE && (metro_switch_enabled || metro_shell_mode)) g_fade_in_vb = vb + 1;
        g_skip_done = done;
    }
    const int esc = psp_window_take_escape() > 0;
    const int was_cal = metro_calibrate_active();
    uint32_t cal_res = metro_calibrate_filter_pad(btns, esc);
    if (metro_calibrate_active()) {
        atomic_store(&g_on_title, 0);
        g_fade_in_vb = 0;
        return cal_res;
    }
    if (was_cal) {
        hold_mask = (int)btns;
        title_reads = 0;
        prev_dir = (int)(btns & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT));
        prev_select = (btns & PAD_SELECT) != 0;
        prev_cancel = (btns & PAD_CANCEL) != 0;
        prev_confirm = (btns & PAD_CONFIRM) != 0;
        return 0;
    }
    if (metro_linkdisc_driving() && !metro_skip_active()) {   /* the menus up to the Link Disc title, under a black screen */
        title_reads = on_title() ? title_reads + 1 : 0;
        hold_mask = (int)btns;
        const uint32_t v = metro_linkdisc_drive(psp_display_vblanks(), psp_read32(METRO_SCENE_WORD), title_reads >= ARM_FRAMES, PAD_CONFIRM);
        if (!metro_linkdisc_driving()) { g_fade_in_vb = psp_display_vblanks() + 1; title_reads = 0; }
        atomic_store(&g_on_title, 0);
        return v;
    }
#ifdef METRO_LINK_SCENE_TITLE
    atomic_store(&g_on_link, metro_link_from && psp_read32(METRO_SCENE_WORD) == METRO_LINK_SCENE_TITLE);
    if (atomic_load(&g_on_link)) {   /* Cancel: back to the game it was asked from */
        if ((btns & PAD_CANCEL) && !prev_cancel && !g_fade_out_vb) {
            g_fade_target = metro_link_from == 1 ? METRO_SWITCH_CE : METRO_SWITCH_BS;
            g_fade_out_vb = psp_display_vblanks() + 1;
        }
        prev_cancel = (btns & PAD_CANCEL) != 0;
        if (g_fade_out_vb) {
            if (!g_switch_req && psp_display_vblanks() + 1 - g_fade_out_vb >= FADE_FRAMES) g_switch_req = g_fade_target;
            return 0;
        }
        return btns & ~(uint32_t)PAD_CANCEL;
    }
#endif
    const uint32_t cancel = btns & PAD_CANCEL;
    const int dir = (int)(btns & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT)), nd = dir & ~prev_dir;
    const int sel = (btns & PAD_SELECT) != 0, cf = (btns & PAD_CONFIRM) != 0 && !prev_confirm;

    if (atomic_load(&g_upd)) {            /* the update dialog: the game sees nothing */
        if (atomic_load(&g_upd) == UPD_CHECKING) update_poll();
        const int st = atomic_load(&g_upd), cancel_edge = (cancel && !prev_cancel) || esc;
        if (st == UPD_AVAILABLE && (nd & (PAD_LEFT | PAD_UP))) atomic_store(&g_sel, 0);
        if (st == UPD_AVAILABLE && (nd & (PAD_RIGHT | PAD_DOWN))) atomic_store(&g_sel, 1);
        if ((cf || cancel_edge) && (st == UPD_CHECKING || psp_display_vblanks() - g_upd_vb >= UPD_ARM_VB)) {
            const int update = cf && st == UPD_AVAILABLE && atomic_load(&g_sel) == 0;
            atomic_store(&g_upd, UPD_NONE);
            title_reads = 0;
            hold_mask = (int)btns;
            if (update) {
                psp_log("update: yes, closing the game (exit code %d)\n", METRO_EXIT_UPDATE);
                g_exit_code = METRO_EXIT_UPDATE;
                psp_window_request_close();
            }
        }
        prev_dir = dir; prev_select = sel; prev_cancel = cancel != 0; prev_confirm = (btns & PAD_CONFIRM) != 0;
        return 0;
    }

    if (atomic_load(&g_opt_open) && atomic_load(&g_kb)) {   /* the keyboard list: the game sees nothing */
        if (g_kb_msg > 0) g_kb_msg--;
        if (g_kb_wait) {
            if (!btns) g_kb_wait = 0;
        } else if (g_kb_cap) {
            char nm[64];
            if (psp_window_capture_key(nm, sizeof nm)) {
                psp_window_capture(0); g_kb_cap = 0; g_kb_wait = 1;
                if (strcmp(nm, "Escape")) kb_apply(nm);
            } else if (cancel && !prev_cancel) { psp_window_capture(0); g_kb_cap = 0; g_kb_wait = 1; }
        } else {
            if (nd & PAD_UP) g_kb_row = (g_kb_row + KB_ROWS - 1) % KB_ROWS;
            if (nd & PAD_DOWN) g_kb_row = (g_kb_row + 1) % KB_ROWS;
            if (g_kb_row < g_kb_top) g_kb_top = g_kb_row;
            if (g_kb_row >= g_kb_top + OPT_ROWS) g_kb_top = g_kb_row - OPT_ROWS + 1;
            if (cf && g_kb_row >= KB_ACTIONS) kb_apply(NULL);
            else if (cf) { g_kb_cap = 1; g_kb_msg = 0; psp_window_capture(1); }
            else if ((sel && !prev_select) || (cancel && !prev_cancel) || esc) atomic_store(&g_kb, 0);
        }
        prev_lr = (int)(btns & (PAD_LT | PAD_RT));
        prev_dir = dir; prev_select = sel; prev_cancel = cancel != 0; prev_confirm = (btns & PAD_CONFIRM) != 0;
        return 0;
    }

    if (atomic_load(&g_opt_open)) {       /* the options: the game sees nothing */
        const int lr = (int)(btns & (PAD_LT | PAD_RT)), nlr = lr & ~prev_lr;
        prev_lr = lr;
        if (nlr) {
            select_tab((g_tab + ((nlr & PAD_RT) ? 1 : NTABS - 1)) % NTABS);
            psp_log("options: tab %d\n", g_tab);
        }
        if (nd & PAD_UP) g_row = (g_row + rows_total() - 1) % rows_total();
        if (nd & PAD_DOWN) g_row = (g_row + 1) % rows_total();
        if (nd & PAD_LEFT) opt_change(g_row, -1);
        if (nd & PAD_RIGHT) opt_change(g_row, 1);
        if (g_row < g_top) g_top = g_row;
        if (g_row >= g_top + OPT_ROWS) g_top = g_row - OPT_ROWS + 1;
        if (cf && g_row < g_nvis && !strcmp(k_opt[g_vis[g_row]].key, "calibrate_av")) {
            atomic_store(&g_opt_open, 0);
            metro_calibrate_open(0);
            prev_dir = dir; prev_select = sel; prev_cancel = cancel != 0; prev_confirm = (btns & PAD_CONFIRM) != 0;
            return 0;
        }
        if (cf && g_row < g_nvis && !strcmp(k_opt[g_vis[g_row]].key, "keymap")) {
            g_kb_row = g_kb_top = g_kb_cap = g_kb_msg = 0; g_kb_wait = 1;
            atomic_store(&g_kb, 1);
            kb_load();
            psp_log("options: keyboard list opened\n");
        } else if (cf && g_row < g_nvis && !strcmp(k_opt[g_vis[g_row]].key, "check_update")) {
            atomic_store(&g_opt_open, 0);
            update_ask();
        } else if (cf && g_launcher_row && g_row == g_nvis) {            /* "Restart the game": the yes/no box first */
            atomic_store(&g_opt_open, 0);
            open_dialog(1);
        } else if (cf && g_launcher_row && g_row == g_nvis + 1) {   /* "Open the launcher": a clean exit with its own code */
            psp_log("options: open the launcher (exit code %d)\n", METRO_EXIT_OPEN_LAUNCHER);
            g_exit_code = METRO_EXIT_OPEN_LAUNCHER;
            atomic_store(&g_opt_open, 0);
            psp_window_request_close();
        } else if (((sel && !prev_select) || (cancel && !prev_cancel) || esc) && restart_pending()) {   /* restart now or undo */
            atomic_store(&g_opt_open, 0);
            open_dialog(2);
        } else if ((sel && !prev_select) || (cancel && !prev_cancel) || esc) {
            psp_log("options: dialog closed at vblank %llu\n", (unsigned long long)psp_display_vblanks());
            atomic_store(&g_opt_open, 0);
            title_reads = 0;
            hold_mask = (int)btns;
        }
        prev_dir = dir; prev_select = sel; prev_cancel = cancel != 0; prev_confirm = (btns & PAD_CONFIRM) != 0;
        return 0;
    }
    if (atomic_load(&g_note)) {           /* the game sees nothing */
        if (cf || (cancel && !prev_cancel) || esc) {
            atomic_store(&g_note, 0);
            title_reads = 0;
            hold_mask = (int)btns;
        }
        prev_dir = dir; prev_select = sel; prev_cancel = cancel != 0; prev_confirm = (btns & PAD_CONFIRM) != 0;
        return 0;
    }
    if (!atomic_load(&g_open)) {
        if (g_fade_out_vb && g_fade_target == METRO_SWITCH_RESTART) {   /* the game sees nothing while it fades */
            if (!g_switch_req && psp_display_vblanks() + 1 - g_fade_out_vb >= FADE_FRAMES) {
                g_switch_req = METRO_SWITCH_RESTART;
                psp_log("restart: asked at vblank %llu (the shell runs this edition again)\n", (unsigned long long)psp_display_vblanks());
            }
            return 0;
        }
        if (hold_mask) {                      /* just closed: hide the keys still held */
            hold_mask &= (int)btns;
            btns &= ~(uint32_t)(PAD_CANCEL | PAD_CONFIRM | PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT | PAD_SELECT);
            if (hold_mask) btns &= ~(uint32_t)hold_mask;
        }
        const int title = on_title() && g_enabled;
        if (title && !atomic_load(&g_on_title)) kb_load();
        if (title != atomic_load(&g_on_title)) psp_log("title: %s at vblank %llu\n", title ? "shown" : "left", (unsigned long long)psp_display_vblanks());
        atomic_store(&g_on_title, title);
        title_reads = title ? title_reads + 1 : 0;
        if (title_reads >= ARM_FRAMES && g_launcher_row && !g_fade_out_vb && !getenv(UPD_SHOWN) && !managed_install()) {
            char s[sizeof g_new];          /* once a run; the launcher may still be asking, so look once a second */
            if (title_reads % 60 == ARM_FRAMES % 60 && read_line("new_version.txt", s, sizeof s)) {
                take_version(s);
                if (g_new[0]) { update_open(UPD_AVAILABLE); prev_cancel = cancel != 0; prev_dir = dir; return 0; }
            }
        }
        prev_confirm = (btns & PAD_CONFIRM) != 0;
#ifdef METRO_TITLE_ITEM_LINK
        if (!metro_switch_enabled && title && (btns & (PAD_START | PAD_CONFIRM)) && metro_linkdisc_blocked() &&
            psp_read32(psp_read32(METRO_APP_PTR) + METRO_TITLE_ITEM_OFF) == METRO_TITLE_ITEM_LINK) {
            atomic_store(&g_note, metro_linkdisc_blocked());
            psp_log("link disc: not possible here (note %d)\n", metro_linkdisc_blocked());
            prev_cancel = cancel != 0;
            return 0;
        }
#endif
        if (metro_switch_enabled && title && title_reads >= ARM_FRAMES) {   /* R on the title: the other game, both ways (the shell loads it) */
            int pick = 0;                     /* the menu's Link Disc entry opens our Link Disc (the shell swaps the game) */
#ifdef METRO_TITLE_ITEM_LINK
            if (psp_read32(psp_read32(METRO_APP_PTR) + METRO_TITLE_ITEM_OFF) == METRO_TITLE_ITEM_LINK) {
                pick = (btns & (PAD_START | PAD_CONFIRM)) != 0;
                btns &= ~(uint32_t)(PAD_START | PAD_CONFIRM);
            }
#endif
            const int r = (btns & PAD_RT) != 0;
            if (((r && !prev_sw) || pick) && !g_fade_out_vb) {
                g_fade_target = pick ? METRO_SWITCH_LINK : !strncmp(METRO_EDITION_KEY, "ce", 2) ? METRO_SWITCH_BS : METRO_SWITCH_CE;
                g_fade_out_vb = psp_display_vblanks() + 1;
            }
            prev_sw = r;
            if (g_fade_out_vb && !g_switch_req && psp_display_vblanks() + 1 - g_fade_out_vb >= FADE_FRAMES) g_switch_req = g_fade_target;
            if (g_fade_out_vb) btns = 0;   /* fading to the other game: this one sees no buttons */
            if (g_switch_req) psp_log("switch: %s asked at vblank %llu\n", g_switch_req == METRO_SWITCH_CE ? "ce" : g_switch_req == METRO_SWITCH_LINK ? "link disc" : "bs", (unsigned long long)psp_display_vblanks());
            btns &= ~(uint32_t)PAD_RT;
        }
        if (atomic_exchange(&g_opt_req, 0) && title && !g_fade_out_vb) {
            open_options();
            prev_select = sel; prev_cancel = cancel != 0; prev_dir = dir;
            return 0;
        }
        if (title_reads >= ARM_FRAMES && sel && !prev_select) {
            open_options();
            prev_select = 1; prev_cancel = cancel != 0; prev_dir = dir;
            return btns & ~(uint32_t)PAD_SELECT;
        }
        prev_select = sel;
#ifdef METRO_TITLE_ITEM_LINK
        /* The game's own OPTION screen (the carousel entry before Link Disc) runs inside the title scene and leaves no readable sign of its
         * level, but the carousel item stays OPTION in every level: its cancel is the game's, so no quit box while OPTION is selected.
         * shortcut: Esc still asks; with OPTION highlighted a pad cancel does not, move the carousel first. */
        const int on_option = title && psp_read32(psp_read32(METRO_APP_PTR) + METRO_TITLE_ITEM_OFF) == METRO_TITLE_ITEM_LINK - 3u;
#else
        const int on_option = 0;
#endif
        if (title_reads >= ARM_FRAMES && ((cancel && !prev_cancel && !on_option) || esc)) {
            open_dialog(0);
            prev_cancel = cancel != 0; prev_dir = dir;
            return btns & ~(uint32_t)PAD_CANCEL;
        }
        prev_cancel = cancel != 0; prev_dir = dir;
        return btns;
    }

    /* the yes/no box: the game sees nothing */
    int s = atomic_load(&g_sel);
    if (nd & (PAD_LEFT | PAD_UP)) s = 0;
    if (nd & (PAD_RIGHT | PAD_DOWN)) s = 1;
    atomic_store(&g_sel, s);
    const int cancel_edge = (cancel && !prev_cancel) || esc;
    prev_dir = dir; prev_confirm = (btns & PAD_CONFIRM) != 0; prev_cancel = cancel != 0;
    if (cf && s == 0) {
        psp_log("exit: yes, closing the game%s\n", g_restart ? " to restart it (exit code 76)" : "");
        atomic_store(&g_open, 0);
        if (g_restart && metro_shell_mode) {   /* in the shell: fade out, then the shell runs this edition again in the same window */
            g_fade_target = METRO_SWITCH_RESTART;
            g_fade_out_vb = psp_display_vblanks() + 1;
            return 0;
        }
        if (g_restart) g_exit_code = METRO_EXIT_RESTART;
        psp_window_request_close();
        return 0;
    }
    if ((cf && s == 1) || cancel_edge) {
        psp_log("exit: dialog closed, staying\n");
        atomic_store(&g_open, 0);
        if (g_restart == 2 && !cancel_edge) {   /* CANCEL: the restart-only changes go back to what the game runs with */
            restart_undo();
            psp_log("options: restart-only changes undone, dialog closed\n");
            g_restart = 0;
        } else if (g_restart) { g_restart = 0; atomic_store(&g_opt_open, 1); return 0; }   /* back to the options */
        title_reads = 0;                      /* wait for a steady title again */
        hold_mask = (int)btns;
    }
    return 0;
}

/* ---- drawing ------------------------------------------------------------------------------------------------------
 * All sizes are in 480 x 272 units times the scale `S` (the overlay also runs on a larger internal frame). The look is measured
 * on the game's own question box (docs/options-dialog.md): panel 449 x 141 units, #EEEEEE, radius 6, a gold border about 1.5
 * units wide (dark at the top left, bright at the bottom right) that fades into the grey; answers on bars of 97 x 25 units whose
 * ends fade out over 23 units, red #990000, the chosen text white, the other black. */

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static void put(uint32_t *px, int w, int x, int y, float r, float g, float b, float a) {
    if (a <= 0.0f) return;
    if (a > 1.0f) a = 1.0f;
    const uint32_t o = px[y * w + x];
    const float orr = (float)(o & 255), og = (float)((o >> 8) & 255), ob = (float)((o >> 16) & 255);
    px[y * w + x] = 0xFF000000u | ((uint32_t)(b * a + ob * (1 - a) + 0.5f) << 16) | ((uint32_t)(g * a + og * (1 - a) + 0.5f) << 8) |
                    (uint32_t)(r * a + orr * (1 - a) + 0.5f);
}

static float sd_rrect(float x, float y, float hx, float hy, float r) {
    const float qx = fabsf(x) - (hx - r), qy = fabsf(y) - (hy - r);
    const float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
    return sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}

static void fill_rrect(uint32_t *px, int w, int h, float cx, float cy, float hx, float hy, float r, unsigned rgb, float alpha) {
    for (int y = (int)(cy - hy) - 1; y <= (int)(cy + hy) + 1; y++)
        for (int x = (int)(cx - hx) - 1; x <= (int)(cx + hx) + 1; x++) {
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            const float c = clampf(0.5f - sd_rrect((float)x + 0.5f - cx, (float)y + 0.5f - cy, hx, hy, r), 0.0f, 1.0f);
            put(px, w, x, y, (float)(rgb >> 16 & 255), (float)(rgb >> 8 & 255), (float)(rgb & 255), c * alpha);
        }
}

static void ring_rrect(uint32_t *px, int w, int h, float cx, float cy, float hx, float hy, float r, float t, unsigned rgb) {
    for (int y = (int)(cy - hy) - 2; y <= (int)(cy + hy) + 2; y++)
        for (int x = (int)(cx - hx) - 2; x <= (int)(cx + hx) + 2; x++) {
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            const float d = sd_rrect((float)x + 0.5f - cx, (float)y + 0.5f - cy, hx, hy, r);
            put(px, w, x, y, (float)(rgb >> 16 & 255), (float)(rgb >> 8 & 255), (float)(rgb & 255),
                clampf(0.5f - (fabsf(d + t * 0.5f) - t * 0.5f), 0.0f, 1.0f));
        }
}

static float scale_of(int w) { const float s = (float)w / 480.0f; return s < 1.0f ? 1.0f : s; }

/* the panel: grey inside, the gold border, anti-aliased; (cx, cy) its centre, hx / hy half sizes */
/* METRO_DIALOG_BS (the BS): the game's own box -- black, a #FF0033 frame, white text, the answer on a #FF0033 bar in black.
 * Otherwise the CE's: grey panel with a gold frame, dark text, white on a #990000 bar. */
#ifndef METRO_DIALOG_BS
#define METRO_DIALOG_BS 0
#endif
#define DLG_INK     (METRO_DIALOG_BS ? 0xFFFFFFu : 0x202020u)   /* text off the bar */
#define DLG_ON      (METRO_DIALOG_BS ? 0x000000u : 0xFFFFFFu)   /* text on the bar */
#define DLG_ACCENT  (METRO_DIALOG_BS ? 0xFF0033u : 0x990000u)   /* bar, tab pill, notes */
#define DLG_DIM     (METRO_DIALOG_BS ? 0x909090u : 0x606060u)   /* the other tabs */

static void draw_panel(uint32_t *px, int w, int h, float cx, float cy, float hx, float hy, float S) {
    if (METRO_DIALOG_BS) {
        fill_rrect(px, w, h, cx, cy, hx, hy, 0.0f, 0xFF0033, 1.0f);
        fill_rrect(px, w, h, cx, cy, hx - 2.0f * S, hy - 2.0f * S, 0.0f, 0x000000, 1.0f);
        return;
    }
    const float rr = 6.0f * S, bw = 1.5f * S;
    for (int y = (int)(cy - hy) - 2; y < (int)(cy + hy) + 2; y++)
        for (int x = (int)(cx - hx) - 2; x < (int)(cx + hx) + 2; x++) {
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            const float d = sd_rrect((float)x + 0.5f - cx, (float)y + 0.5f - cy, hx, hy, rr);
            const float cover = clampf(0.5f - d, 0.0f, 1.0f);
            if (cover <= 0.0f) continue;
            const float depth = -d;                                          /* how far inside the edge */
            const float u = clampf((((float)x - (cx - hx)) / (2 * hx) + ((float)y - (cy - hy)) / (2 * hy)) * 0.5f, 0.0f, 1.0f);
            const float gr = 176.0f + 79.0f * u, gg = 108.0f + 80.0f * u, gb = 0.0f;           /* dark gold to bright gold */
            const float in = clampf((depth - bw) / S, 0.0f, 1.0f);           /* 0 on the border, 1 inside it, over one unit */
            const float shade = 216.0f + 22.0f * in;                         /* the grey ramps up from 216 to 238 */
            const float k = clampf((depth - bw) / (S * 1.0f), 0.0f, 1.0f);
            put(px, w, x, y, gr * (1 - k) + shade * k, gg * (1 - k) + shade * k, gb * (1 - k) + shade * k, cover);
        }
}

/* text: `em_u` is the em height in units; left edge x or centre cx, baseline y, in pixels */
static void text_at(uint32_t *px, int w, int h, const char *s, int bold, float em_u, float S, float x, float y, unsigned rgb, float a) {
    mfont_draw(px, w, h, s, bold, em_u * S, x, y, rgb, a);
}
static void text_c(uint32_t *px, int w, int h, const char *s, int bold, float em_u, float S, float cx, float cy, unsigned rgb, float a) {
    const float em = em_u * S;
    text_at(px, w, h, s, bold, em_u, S, cx - mfont_width(s, bold, em) * 0.5f, cy + 0.357f * em, rgb, a);   /* cy is the middle of the capitals */
}

/* the red bar: solid #990000, the ends fade out over `f` units (23 on the answers of the game's box) */
static void draw_bar(uint32_t *px, int w, int h, float cx, float cy, float bw, float bh, float S, float f) {
    for (int y = (int)(cy - bh * 0.5f); y < (int)(cy + bh * 0.5f); y++)
        for (int x = (int)(cx - bw * 0.5f); x < (int)(cx + bw * 0.5f); x++) {
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            const float u = ((float)x + 0.5f - (cx - bw * 0.5f)) / S, v = bw / S - u;
            float a = 1.0f;
            if (u < f) a = u / f;
            if (v < f && v / f < a) a = v / f;
            put(px, w, x, y, (float)(DLG_ACCENT >> 16 & 255), (float)(DLG_ACCENT >> 8 & 255), (float)(DLG_ACCENT & 255), a);
        }
}

static void draw_tri(uint32_t *px, int w, int h, float cx, float cy, float r, int dir, unsigned rgb) {
    for (int y = (int)(cy - r); y <= (int)(cy + r); y++)
        for (int x = (int)(cx - r); x <= (int)(cx + r); x++) {
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            const float u = ((float)x + 0.5f - cx) * (float)dir / r, v = fabsf((float)y + 0.5f - cy) / r;
            if (u >= -1.0f && u <= 1.0f) put(px, w, x, y, (float)(rgb >> 16 & 255), (float)(rgb >> 8 & 255), (float)(rgb & 255),
                                             clampf((1.0f - u) * 0.5f - v + 0.5f, 0.0f, 1.0f));
        }
}

static void draw_yesno(uint32_t *px, int w, int h) {
    const float S = scale_of(w), cx = (float)w * 0.5f, cy = (float)h * 0.5f, top = cy - 70.5f * S;
    draw_panel(px, w, h, cx, cy, 224.5f * S, 70.5f * S, S);
    text_c(px, w, h, g_restart == 2 ? "Restart to apply the changes?" : g_restart ? "Restart the game?" : "Quit the game?", METRO_DIALOG_BS, 12.0f, S, cx, top + 48.0f * S, DLG_INK, 1.0f);
    const int sel = atomic_load(&g_sel);
    for (int k = 0; k < 2; k++) {
        const float bx = cx + (k == 0 ? -49.0f : 49.0f) * S, by = top + 111.5f * S;
        if (sel == k) draw_bar(px, w, h, bx, by, 97.0f * S, 25.0f * S, S, 23.0f);
        text_c(px, w, h, g_restart == 2 ? (k == 0 ? "RESTART" : "CANCEL") : k == 0 ? "YES" : "NO", 1, g_restart == 2 ? 14.0f : 18.0f, S, bx, by, sel == k ? DLG_ON : (METRO_DIALOG_BS ? DLG_INK : 0x101010u), 1.0f);
    }
}

static void draw_update(uint32_t *px, int w, int h) {
    const float S = scale_of(w), cx = (float)w * 0.5f, cy = (float)h * 0.5f, top = cy - 70.5f * S;
    const int st = atomic_load(&g_upd), sel = atomic_load(&g_sel), two = st == UPD_AVAILABLE;
    char title[64];
    snprintf(title, sizeof title, "Version %s is available", g_new);
    const char *line = st == UPD_CHECKING ? "Checking for updates..." : st == UPD_LATEST ? "You have the latest version."
                     : st == UPD_FAILED ? "Could not check for updates." : title;
    const char *note = st == UPD_AVAILABLE ? "Downloads it, then recompiles the game (a few minutes)."
                     : st == UPD_FAILED ? "Check the internet connection." : NULL;
    draw_panel(px, w, h, cx, cy, 224.5f * S, 70.5f * S, S);
    text_c(px, w, h, line, METRO_DIALOG_BS, 12.0f, S, cx, top + (note ? 38.0f : 48.0f) * S, DLG_INK, 1.0f);
    if (note) text_c(px, w, h, note, 0, 9.0f, S, cx, top + 62.0f * S, DLG_INK, 1.0f);
    for (int k = 0; k < (two ? 2 : 1); k++) {
        const float bx = cx + (two ? (k == 0 ? -49.0f : 49.0f) : 0.0f) * S, by = top + 111.5f * S;
        const int on = !two || sel == k;
        if (on) draw_bar(px, w, h, bx, by, 97.0f * S, 25.0f * S, S, 23.0f);
        text_c(px, w, h, two ? (k == 0 ? "UPDATE" : "LATER") : st == UPD_CHECKING ? "CANCEL" : "OK", 1, 14.0f, S, bx, by,
               on ? DLG_ON : (METRO_DIALOG_BS ? DLG_INK : 0x101010u), 1.0f);
    }
}

static void draw_keyboard(uint32_t *px, int w, int h) {
    const float S = scale_of(w), cx = (float)w * 0.5f, cy = (float)h * 0.5f, pw = 452.0f * S, ph = 160.0f * S;
    const float top = cy - ph * 0.5f, left = cx - pw * 0.5f, row0 = top + 36.0f * S, rh = 16.5f * S, colv = left + 330.0f * S;
    draw_panel(px, w, h, cx, cy, pw * 0.5f, ph * 0.5f, S);
    text_c(px, w, h, "Keyboard", 1, 10.0f, S, cx, top + 17.0f * S, DLG_INK, 1.0f);
    for (int r = 0; r < OPT_ROWS && g_kb_top + r < KB_ROWS; r++) {
        const int vi = g_kb_top + r, on = vi == g_kb_row;
        const float ry = row0 + ((float)r + 0.5f) * rh;
        if (on) draw_bar(px, w, h, cx, ry, pw - 20.0f * S, rh - 2.0f * S, S, 6.0f);
        const unsigned col = on ? DLG_ON : DLG_INK;
        const char *lab = vi < KB_ACTIONS ? k_kb_act[vi] : "Restore default keys";
        text_at(px, w, h, lab, 0, 11.0f, S, left + 18.0f * S, ry + 0.357f * 11.0f * S, col, 1.0f);
        if (vi >= KB_ACTIONS) continue;
        char nm[64];
        psp_window_key_name(psp_window_action_name(vi), nm, sizeof nm);
        text_c(px, w, h, on && g_kb_cap ? "..." : nm, 0, 11.0f, S, colv + 55.0f * S, ry, col, 1.0f);
    }
    if (g_kb_top > 0) draw_tri(px, w, h, left + pw - 14.0f * S, row0 - 5.0f * S, 4.0f * S, 1, 0x909090);
    if (g_kb_top + OPT_ROWS < KB_ROWS) draw_tri(px, w, h, left + pw - 14.0f * S, row0 + (float)OPT_ROWS * rh + 5.0f * S, 4.0f * S, -1, 0x909090);
    const char *note = g_kb_msg > 0 ? "That key cannot be used." : g_kb_cap ? "Press a key (Esc cancels)." : NULL;
    if (note) text_c(px, w, h, note, 0, 9.0f, S, cx, top + ph - 15.0f * S, DLG_ACCENT, 1.0f);
}

static void draw_options(uint32_t *px, int w, int h) {
    const float S = scale_of(w), cx = (float)w * 0.5f, cy = (float)h * 0.5f, pw = 452.0f * S, ph = 160.0f * S;
    const float top = cy - ph * 0.5f, left = cx - pw * 0.5f;
    draw_panel(px, w, h, cx, cy, pw * 0.5f, ph * 0.5f, S);
    /* tabs: L, the names (the current one white on a red pill), R */
    const float tcy = top + 17.0f * S, cw = (pw - 56.0f * S) / (float)NTABS;
    for (int i = 0; i < NTABS; i++) {
        const float tx = left + 28.0f * S + ((float)i + 0.5f) * cw;
        if (i == g_tab) fill_rrect(px, w, h, tx, tcy, cw * 0.5f - 2.0f * S, 7.5f * S, 5.0f * S, DLG_ACCENT, 1.0f);
        text_c(px, w, h, k_tabs[i], 1, 10.0f, S, tx, tcy, i == g_tab ? DLG_ON : DLG_DIM, 1.0f);
    }
    for (int k = 0; k < 2; k++) {
        const float lx = k ? left + pw - 15.0f * S : left + 15.0f * S;
        fill_rrect(px, w, h, lx, tcy, 8.0f * S, 5.5f * S, 3.0f * S, 0x585858, 1.0f);
        text_c(px, w, h, k ? "R" : "L", 1, 7.0f, S, lx, tcy, 0xFFFFFF, 1.0f);
    }
    const float row0 = top + 36.0f * S, rh = 16.5f * S, colv = left + 330.0f * S;
    const int nrows = rows_total();
    for (int r = 0; r < OPT_ROWS && g_top + r < nrows; r++) {
        const int vi = g_top + r, on = vi == g_row;
        const float ry = row0 + ((float)r + 0.5f) * rh;
        if (on) draw_bar(px, w, h, left + pw * 0.5f, ry, pw - 20.0f * S, rh - 2.0f * S, S, 6.0f);
        const unsigned col = on ? DLG_ON : DLG_INK;
        if (vi >= g_nvis) {                         /* the launcher rows */
            text_at(px, w, h, vi == g_nvis ? "Restart the game" : "Open the launcher", 0, 11.0f, S, left + 18.0f * S, ry + 0.357f * 11.0f * S, col, 1.0f);
            continue;
        }
        const opt_def *d = &k_opt[g_vis[vi]];
        text_at(px, w, h, d->label, 0, 11.0f, S, left + 18.0f * S, ry + 0.357f * 11.0f * S, col, 1.0f);
        if (!strcmp(d->key, "calibrate_av")) {
            char avs[32];
            snprintf(avs, sizeof avs, "A:%+d V:%+d ms", metro_audio_offset_ms, metro_video_offset_ms);
            text_c(px, w, h, avs, 0, 10.0f, S, colv + 55.0f * S, ry, col, 1.0f);
        } else {
            const char *v = d->str[g_val[g_vis[vi]]];
            if (!strcmp(v, "\xE2\x97\x8B"))       /* the circle button: the menu's font has no such glyph */
                ring_rrect(px, w, h, colv + 55.0f * S, ry, 3.6f * S, 3.6f * S, 3.6f * S, 0.9f * S, col);
            else
                text_c(px, w, h, v, 0, strcmp(v, "\xC3\x97") ? 11.0f : 16.0f, S, colv + 55.0f * S, ry, col, 1.0f);   /* a lone x reads small */
            if (on && d->n > 1) {   /* an action row has no arrows */
                draw_tri(px, w, h, colv - 4.0f * S, ry, 5.0f * S, -1, DLG_ON);
                draw_tri(px, w, h, colv + 114.0f * S, ry, 5.0f * S, 1, DLG_ON);
            }
        }
    }
    if (nrows > OPT_ROWS) {                         /* a scroll hint at the right edge */
        if (g_top > 0) draw_tri(px, w, h, left + pw - 14.0f * S, row0 - 5.0f * S, 4.0f * S, 1, 0x909090);
        if (g_top + OPT_ROWS < nrows) draw_tri(px, w, h, left + pw - 14.0f * S, row0 + (float)OPT_ROWS * rh + 5.0f * S, 4.0f * S, -1, 0x909090);
    }
    const char *note = NULL;
    if (g_launcher_row && g_row == g_nvis) note = "The game closes and the launcher opens it again.";
    else if (g_row < g_nvis && !k_opt[g_vis[g_row]].live) note = "Takes effect after restarting the game.";
    if (note) text_c(px, w, h, note, 0, 9.0f, S, cx, top + ph - 15.0f * S, DLG_ACCENT, 1.0f);
}

/* ---- the title: version and "Press [SELECT] for options" -------------------------------------------------------------- */

/* the SELECT symbol follows the button style (buttons.c): a pill with the word for PlayStation and the keyboard, the View
 * button (two squares) for Xbox, the minus for Nintendo; own shapes. Draws with the left edge at x, centred on cy; returns its width. */
static float draw_select_symbol(uint32_t *px, int w, int h, float x, float cy, float S) {
    const int st = metro_buttons_effective_style();
    if (st == METRO_BTN_XBOX || st == METRO_BTN_STEAMDECK || st == METRO_BTN_NINTENDO) {
        const float r = 4.6f * S, cx = x + r;
        fill_rrect(px, w, h, cx, cy, r, r, r, 0x303030, 1.0f);
        ring_rrect(px, w, h, cx, cy, r, r, r, 0.6f * S, 0xB0B0B0);
        if (st == METRO_BTN_NINTENDO) fill_rrect(px, w, h, cx, cy, 2.0f * S, 0.45f * S, 0.2f * S, 0xFFFFFF, 1.0f);
        else {
            ring_rrect(px, w, h, cx - 0.9f * S, cy + 0.9f * S, 1.5f * S, 1.5f * S, 0.2f * S, 0.55f * S, 0xFFFFFF);
            ring_rrect(px, w, h, cx + 0.9f * S, cy - 0.9f * S, 1.5f * S, 1.5f * S, 0.2f * S, 0.55f * S, 0xFFFFFF);
        }
        return 2.0f * r;
    }
    const float tw = mfont_width("SELECT", 1, 5.2f * S), pw = tw + 6.0f * S;
    fill_rrect(px, w, h, x + pw * 0.5f, cy, pw * 0.5f, 4.5f * S, 4.5f * S, 0x585858, 1.0f);
    ring_rrect(px, w, h, x + pw * 0.5f, cy, pw * 0.5f, 4.5f * S, 4.5f * S, 0.5f * S, 0xB0B0B0);
    text_c(px, w, h, "SELECT", 1, 5.2f, S, x + pw * 0.5f, cy, 0xFFFFFF, 1.0f);
    return pw;
}

static float symbol_width(float S) {
    const int st = metro_buttons_effective_style();
    if (st == METRO_BTN_XBOX || st == METRO_BTN_STEAMDECK || st == METRO_BTN_NINTENDO) return 9.2f * S;
    return mfont_width("SELECT", 1, 5.2f * S) + 6.0f * S;
}

/* bottom left and right corners: the game's title keeps them free; a white halo under the dark text reads on its light picture */
/* METRO_TITLE_TEXT_TOPLEFT (an edition with a dark title, the BS): the version and the hint under it in the top left corner,
 * white on a dark shadow, as in the Portable 3; otherwise the bottom corners with dark text on a white halo (the CE). */
#ifndef METRO_TITLE_TEXT_TOPLEFT
#define METRO_TITLE_TEXT_TOPLEFT 0
#endif
static void draw_title_extras(uint32_t *px, int w, int h) {
    const float S = scale_of(w), em = 9.0f;
    const int top = METRO_TITLE_TEXT_TOPLEFT;
    const float base = (top ? 26.0f : 265.0f) * S;
    const unsigned ink = top ? 0xFFFFFF : 0x2A2A2A, halo = top ? 0x000000 : 0xFFFFFF;
    const char *pre = "Press", *post = "for options";
    const float x0 = 6.0f * S, gap = 2.5f * S;
    for (int pass = 0; pass < 2; pass++) {          /* 0: the halo, one pixel down-right, 1: the text */
        const float o = pass ? 0.0f : S * 0.6f;
        const unsigned col = pass ? ink : halo;
        const float a = pass ? 1.0f : 0.85f;
        float x = x0 + o;
        text_at(px, w, h, pre, 0, em, S, x, base + o, col, a);
        x += mfont_width(pre, 0, em * S) + gap;
        const float sw = pass ? draw_select_symbol(px, w, h, x - o, base - 3.2f * S, S) : symbol_width(S);
        x += sw + gap;
        text_at(px, w, h, post, 0, em, S, x, base + o, col, a);
    }
    char v[32];
    snprintf(v, sizeof v, "%s", EMOTIONALSENSE_METRO_VERSION);
    const float vx = x0, vb = top ? 13.0f * S : base - 11.0f * S;   /* the CE: bottom left, above the SELECT hint */
    for (int pass = 0; pass < 2; pass++) {
        const float o = pass ? 0.0f : S * 0.6f;
        text_at(px, w, h, v, 0, em, S, vx + o, vb + o, pass ? ink : halo, pass ? 1.0f : 0.85f);
    }
}

/* a shoulder button: width, and drawing with the left edge at x, centred on cy */
static float pill_width(const char *lab, float S) { return mfont_width(lab, 1, 5.2f * S) + 6.0f * S; }
static void draw_pill(uint32_t *px, int w, int h, float x, float cy, const char *lab, float S) {
    const float pw = pill_width(lab, S);
    fill_rrect(px, w, h, x + pw * 0.5f, cy, pw * 0.5f, 4.5f * S, 4.5f * S, 0x585858, 1.0f);
    ring_rrect(px, w, h, x + pw * 0.5f, cy, pw * 0.5f, 4.5f * S, 4.5f * S, 0.5f * S, 0xB0B0B0);
    text_c(px, w, h, lab, 1, 5.2f, S, x + pw * 0.5f, cy, 0xFFFFFF, 1.0f);
}

/* "[R] Black Square" in the CE (bottom right), "[R] Clazziquai Edition" in the BS (top right), when the shell can switch; the symbol follows --buttons */
static void draw_switch_hint(uint32_t *px, int w, int h) {
    const float S = scale_of(w), em = 9.0f;
    const int top = METRO_TITLE_TEXT_TOPLEFT, self_ce = !strncmp(METRO_EDITION_KEY, "ce", 2), st = metro_buttons_effective_style();
    const unsigned ink = top ? 0xFFFFFF : 0x2A2A2A, halo = top ? 0x000000 : 0xFFFFFF;
    const char *name = self_ce ? "Black Square" : "Clazziquai Edition";
    const char *r = st == METRO_BTN_PLAYSTATION || st == METRO_BTN_STEAMDECK ? "R1" : st == METRO_BTN_XBOX ? "RB" : "R";
    const float base = (top ? 13.0f : 265.0f) * S, gap = 2.5f * S;
    const float x0 = (float)w - 6.0f * S - mfont_width(name, 0, em * S) - gap - pill_width(r, S);
    for (int pass = 0; pass < 2; pass++) {
        const float o = pass ? 0.0f : S * 0.6f, a = pass ? 1.0f : 0.85f;
        const unsigned col = pass ? ink : halo;
        if (pass) draw_pill(px, w, h, x0, base - 3.2f * S, r, S);
        text_at(px, w, h, name, 0, em, S, x0 + pill_width(r, S) + gap + o, base + o, col, a);
    }
}

/* the Link Disc title, reached from a menu entry: how to leave it */
static void draw_back_hint(uint32_t *px, int w, int h) {
    const float S = scale_of(w), em = 9.0f, gap = 2.5f * S, r = 4.6f * S;
    int shape = 0;
    const char face = metro_buttons_cancel_face(&shape);
    const char letter[2] = { face, 0 };
    const float x0 = 6.0f * S, base = 265.0f * S, cy = base - 3.2f * S;
    for (int pass = 0; pass < 2; pass++) {
        const float o = pass ? 0.0f : S * 0.6f;
        const unsigned col = pass ? 0xFFFFFF : 0x000000;
        const float a = pass ? 1.0f : 0.85f;
        float x = x0 + o;
        text_at(px, w, h, "Press", 0, em, S, x, base + o, col, a);
        x += mfont_width("Press", 0, em * S) + gap;
        if (pass) {
            fill_rrect(px, w, h, x - o + r, cy, r, r, r, 0x303030, 1.0f);
            ring_rrect(px, w, h, x - o + r, cy, r, r, r, 0.6f * S, 0xB0B0B0);
            if (shape && face == 'o') ring_rrect(px, w, h, x - o + r, cy, 2.2f * S, 2.2f * S, 2.2f * S, 0.7f * S, 0xFFFFFF);
            else text_c(px, w, h, letter, 1, 5.6f, S, x - o + r, cy, 0xFFFFFF, 1.0f);
        }
        x += 2.0f * r + gap;
        text_at(px, w, h, "to go back", 0, em, S, x, base + o, col, a);
    }
}

static void draw_note(uint32_t *px, int w, int h) {
    const float S = scale_of(w), cx = (float)w * 0.5f, cy = (float)h * 0.5f, top = cy - 70.5f * S;
    const unsigned ink = DLG_INK;
    draw_panel(px, w, h, cx, cy, 224.5f * S, 70.5f * S, S);
    if (atomic_load(&g_note) == 2) {
        text_c(px, w, h, "To play Link Disc, open the Black Square", METRO_DIALOG_BS, 11.0f, S, cx, top + 40.0f * S, ink, 1.0f);
        text_c(px, w, h, "and choose Link Disc in its menu.", METRO_DIALOG_BS, 11.0f, S, cx, top + 57.0f * S, ink, 1.0f);
    } else
        text_c(px, w, h, "Link Disc needs both games.", METRO_DIALOG_BS, 12.0f, S, cx, top + 48.0f * S, ink, 1.0f);
    draw_bar(px, w, h, cx, top + 111.5f * S, 97.0f * S, 25.0f * S, S, 23.0f);
    text_c(px, w, h, "OK", 1, 18.0f, S, cx, top + 111.5f * S, DLG_ON, 1.0f);
}

static int dialog_draw(uint32_t *px, int w, int h) {
    if (metro_calibrate_active()) return 0;
    if (metro_skip_active() || metro_linkdisc_driving()) {   /* the opening, and the menus on the way to the Link Disc, are never seen */
        memset(px, 0, (size_t)w * (size_t)h * 4u);
        if (metro_linkdisc_driving()) {
            const float S = scale_of(w);
            text_c(px, w, h, "Linking discs...", 0, 11.0f, S, (float)w * 0.5f, (float)h * 0.5f, 0xFFFFFF, 1.0f);
        }
        return 1;
    }
    if (atomic_load(&g_upd)) { draw_update(px, w, h); return 1; }
    if (atomic_load(&g_opt_open)) { if (atomic_load(&g_kb)) draw_keyboard(px, w, h); else draw_options(px, w, h); return 1; }
    if (atomic_load(&g_open)) { draw_yesno(px, w, h); return 1; }
    if (atomic_load(&g_note)) { draw_note(px, w, h); return 1; }
    if (atomic_load(&g_on_title)) { draw_title_extras(px, w, h); if (metro_switch_enabled) draw_switch_hint(px, w, h); return 1; }
    if (atomic_load(&g_on_link)) { draw_back_hint(px, w, h); return 1; }
    return 0;
}

static int dialog_overlay(uint32_t *px, int w, int h) {
    if (metro_calibrate_active()) return 0;
    const int drew = dialog_draw(px, w, h);
    const float a = metro_skip_active() ? 0.0f : fade_alpha();
    if (a <= 0.0f) return drew;
    const uint32_t k = (uint32_t)((1.0f - a) * 256.0f);
    for (size_t i = 0, n = (size_t)w * (size_t)h; i < n; i++) {   /* the whole frame darkened, text included */
        const uint32_t p = px[i];
        px[i] = 0xFF000000u | (((p & 0xFF00FFu) * k >> 8) & 0xFF00FFu) | (((p & 0x00FF00u) * k >> 8) & 0x00FF00u);
    }
    return 1;
}

/* a number that changes with everything the drawing reads (psp_window_set_overlay_gen); 0 while there is nothing to draw */
static uint64_t mix(uint64_t h, uint64_t v) { return (h ^ v) * 1099511628211ull; }
static uint64_t dialog_gen_base(void);
static uint64_t dialog_gen(void) {
    if (metro_calibrate_active()) return 0;
    const float a = metro_skip_active() ? 0.0f : fade_alpha();
    const uint64_t g = dialog_gen_base();
    return a > 0.0f ? mix(g ? g : 0xFADEull, (uint64_t)(a * 255.0f)) | 1u : g;
}
static uint64_t dialog_gen_base(void) {
    if (metro_calibrate_active()) return 0;
    if (metro_skip_active()) return 0x5C1F5C1Full;
    if (metro_linkdisc_driving()) return 0x11FC11FCull;
    if (atomic_load(&g_note)) return 0x107E0000ull | (uint64_t)atomic_load(&g_note);
    if (atomic_load(&g_on_link)) return mix(0x11FCull, (uint64_t)(unsigned)metro_buttons_effective_style() << 1 | (uint64_t)metro_buttons_swap_now()) | 1u;
    if (atomic_load(&g_upd)) return 0x0DA7E000ull | (uint64_t)atomic_load(&g_upd) << 4 | (uint64_t)atomic_load(&g_sel) << 1 | 1u;
    const int opt = atomic_load(&g_opt_open), open = atomic_load(&g_open), title = atomic_load(&g_on_title);
    if (!opt && !open && !title) return 0;
    uint64_t h = mix(14695981039346656037ull, (uint64_t)opt | (uint64_t)open << 1 | (uint64_t)title << 2);
    if (opt) {
        h = mix(h, (uint64_t)(unsigned)g_row | (uint64_t)(unsigned)g_top << 16 | (uint64_t)(unsigned)g_tab << 32 | (uint64_t)g_launcher_row << 40);
        for (int o = 0; o < NOPT; o++) h = mix(h, (uint64_t)(unsigned)g_val[o]);
        if (atomic_load(&g_kb)) {
            h = mix(h, 1u | (uint64_t)(unsigned)g_kb_row << 1 | (uint64_t)(unsigned)g_kb_top << 9 | (uint64_t)g_kb_cap << 17 | (uint64_t)(g_kb_msg > 0) << 18);
            for (int i = 0; i < KB_ACTIONS; i++) {
                char nm[64];
                psp_window_key_name(psp_window_action_name(i), nm, sizeof nm);
                for (const char *c = nm; *c; c++) h = mix(h, (unsigned char)*c);
            }
        }
    } else if (open) h = mix(h, (uint64_t)atomic_load(&g_sel) | (uint64_t)g_restart << 1);
    else h = mix(h, (uint64_t)(unsigned)metro_buttons_effective_style());
    return h | 1u;
}

void metro_dialog_init(const char *root) {
    /* A second run in the same library (SHELL_NO_DLCLOSE, Android reuse) must start with a clean dialog. */
    g_skip_done = 0; g_switch_req = 0;
    g_fade_out_vb = g_fade_in_vb = 0; g_fade_target = 0;
    atomic_store(&g_open, 0); atomic_store(&g_sel, 1); atomic_store(&g_opt_open, 0); atomic_store(&g_opt_req, 0); atomic_store(&g_on_title, 0); atomic_store(&g_on_link, 0); atomic_store(&g_note, 0);
    atomic_store(&g_kb, 0); g_kb_row = g_kb_top = g_kb_cap = g_kb_msg = g_kb_wait = 0;
    psp_window_capture(0);
    g_restart = 0; g_enabled = 1; g_tab = g_row = g_top = 0; g_nvis = 0; memset(g_vis, 0, sizeof g_vis);
    g_launcher_row = 0;
    memset(g_val, 0, sizeof g_val); memset(g_run, 0, sizeof g_run); memset(g_seed, 0, sizeof g_seed);
    g_val_init = 0; g_exit_code = 0;
    g_new[0] = 0; atomic_store(&g_upd, UPD_NONE);
    title_reads = 0; prev_cancel = 0; prev_dir = 0; prev_confirm = 0; prev_select = 0; prev_lr = 0; hold_mask = 0; prev_sw = 0;
    snprintf(g_root, sizeof g_root, "%s", root ? root : "");
#ifdef __ANDROID__
    {
        char hbuf[64] = "";
        const char *hv = getenv("EMOTIONALSENSE_METRO_TOUCH_HAPTICS");
        if ((!hv || !*hv) && g_root[0] && es_json_get(g_root, "touch_haptics", hbuf, sizeof hbuf)) hv = hbuf;
        int lvl = 2;
        if (hv && !strcmp(hv, "off")) lvl = 0;
        else if (hv && !strcmp(hv, "low")) lvl = 1;
        else if (hv && !strcmp(hv, "high")) lvl = 3;
        atomic_store(&g_touch_haptics, lvl);
        static const char *const k_hnames[4] = { "off", "low", "medium", "high" };
        metro_dialog_seed("touch_haptics", k_hnames[lvl]);
    }
#endif
    const char *e = getenv("EMOTIONALSENSE_METRO_EXIT_DIALOG");
    if (e && !strcmp(e, "0")) g_enabled = 0;
    { const char *b = getenv("EMOTIONALSENSE_LAUNCHER_BACK"); g_launcher_row = b && !strcmp(b, "1"); }
    select_tab(0);
    psp_ctrl_set_filter(dialog_filter);
    metro_overlay_add(dialog_overlay, dialog_gen);
    psp_log("dialog: %s, launcher rows %s\n", g_enabled ? "on" : "off", g_launcher_row ? "on" : "off");
}
#else /* edition without the options box (needs the title scene object) */
void metro_dialog_init(const char *root) { (void)root; }
void metro_dialog_seed(const char *key, const char *val) { (void)key; (void)val; }
int metro_dialog_exit_code(void) { return 0; }
int metro_dialog_on_title(void) { return 0; }
int metro_dialog_active(void) { return 0; }
int metro_dialog_touch_haptics(void) { return 2; }
void metro_dialog_request_options(void) {}
#endif
