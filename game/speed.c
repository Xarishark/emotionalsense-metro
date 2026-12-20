/* speed.c -- Optional Respect Auto Velocity for EmotionalSense-Metro (CE-KR / ULKS-46190).
 *
 * Original game behavior (docs/ce-gameplay-addrs.md):
 *   - Global speed index at METRO_OPT_SPEED_BYTE (0..10: 1.0x..7.0x, 10=0.5x).
 *   - Panel::SetSpeed (0x00052128) writes base_speed_scale * mult(idx) to Panel+0x1A5C (tgt_speed[11]).
 *   - Each frame, Panel eases cur_speed[11] (+0x1A30) smoothly towards tgt_speed[11].
 *
 * Respect mode (Auto Velocity, opt-in via --speed respect / EMOTIONALSENSE_METRO_SPEED=respect):
 *   - Player picks speed in tenths (10..70 => 1.0..7.0), adjusted in 0.1 steps via L/R in gameplay.
 *   - Target lane speed is normalized by the song's base BPM:
 *       target = base_scale * (tenths / 10.0) * (100.0 / bpm_base)
 *     so "AV 2.0" scrolls at the apparent speed of a 200 BPM song at 1.0x on every chart,
 *     while preserving mid-song BPM change ratios.
 *   - Persisted to <data>/metro_speed.json.
 *   - Club Tour (METRO_GAME_MODE_BYTE == 12 or scene 0x10) always plays Original. */

#include "edition.h"
#include "speed.h"

#if METRO_HAS_RESPECT
#include "buttons.h"
#include "mfont.h"
#include <math.h>
#include <psprecomp/render.h>

#include <psprecomp/cpu.h>
#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int metro_speed_respect = 0; /* default: original */

#define MIN_T       10  /* 1.0 */
#define MAX_T       70  /* 7.0 */
#define NUM_LANES   11

static int      g_v = 20;           /* chosen AV speed in tenths (default 2.0) */
static int      g_fever_boost = 0;  /* tenths added by Original Fever (+5) */
static int      g_inited = 0;
static int      g_dirty = 0;
static uint64_t g_dirty_vb = 0;
static char     g_path[1300];

/* Per-song tracking so we snap cur_speed once when a song starts. */
static uint32_t g_song_app = 0;
static int      g_song_applied = 0;
static uint32_t g_last_sp_state = 0;

static int ram_ptr(uint32_t a) {
    return a >= 0x08000000u && a < 0x0A000000u;
}

static float read_f32(uint32_t addr) {
    uint32_t bits = psp_read32(addr);
    float f;
    memcpy(&f, &bits, sizeof f);
    return f;
}

static void write_f32(uint32_t addr, float f) {
    uint32_t bits;
    memcpy(&bits, &f, sizeof bits);
    psp_write32(addr, bits);
}

int metro_club_tour_active(void) {
    uint32_t scene = psp_read32(METRO_SCENE_WORD);
    uint8_t mode = psp_read8(METRO_GAME_MODE_BYTE);
    return scene == METRO_SCENE_CLUB_TOUR || mode == METRO_GAME_MODE_CLUB_TOUR;
}

static int speed_active(void) {
    return metro_speed_respect && !metro_club_tour_active();
}

static int trace_speed(void) {
    static int tr = -1;
    if (tr < 0) {
        const char *e = getenv("EMOTIONALSENSE_METRO_TRACE_SPEED");
        tr = (e && *e && strcmp(e, "0") != 0) ? 1 : 0;
    }
    return tr;
}

/* Map CE-KR option index (0..10) to tenths (10..70). */
static int tenths_from_opt_idx(uint8_t idx) {
    static const int map[11] = { 10, 15, 20, 25, 30, 35, 40, 50, 60, 70, 10 };
    return idx < 11 ? map[idx] : 20;
}

/* Map tenths (10..70) to closest valid CE-KR option index (0..9) so saves stay valid. */
static uint8_t opt_idx_from_tenths(int t) {
    if (t < 15) return 0; /* 1.0 */
    if (t < 20) return 1; /* 1.5 */
    if (t < 25) return 2; /* 2.0 */
    if (t < 30) return 3; /* 2.5 */
    if (t < 35) return 4; /* 3.0 */
    if (t < 40) return 5; /* 3.5 */
    if (t < 50) return 6; /* 4.0 */
    if (t < 60) return 7; /* 5.0 */
    if (t < 70) return 8; /* 6.0 */
    return 9;             /* 7.0 */
}

int metro_speed_get_tenths(void) {
    return g_v;
}

/* ---- Persistence: <data>/metro_speed.json ---- */

void metro_speed_set_dir(const char *dir) {
    if (!dir || !*dir) {
        g_path[0] = '\0';
        return;
    }
    snprintf(g_path, sizeof g_path, "%s/metro_speed.json", dir);
}

static int file_load(void) {
    if (!g_path[0]) return 0;
    FILE *f = fopen(g_path, "rb");
    if (!f) return 0;
    char line[256];
    int t = 0, ok = 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " \"tenths\": %d", &t) == 1) {
            if (t >= MIN_T && t <= MAX_T) ok = 1;
            break;
        }
    }
    fclose(f);
    if (ok) g_v = t;
    return ok;
}

static void file_save(void) {
    if (!g_path[0]) return;
    char tmp[1320];
    snprintf(tmp, sizeof tmp, "%s.tmp", g_path);
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        psp_log("speed: cannot write %s\n", tmp);
        return;
    }
    fprintf(f, "{\n \"version\": 1,\n \"note\": \"Respect Auto Velocity in tenths (23 = 2.3)\",\n \"tenths\": %d\n}\n", g_v);
    int bad = fflush(f) != 0;
    bad |= fclose(f) != 0;
    if (bad) {
        remove(tmp);
        return;
    }
#ifdef _WIN32
    remove(g_path);
#endif
    if (rename(tmp, g_path) != 0) {
        psp_log("speed: cannot replace %s\n", g_path);
        remove(tmp);
    }
}

static void mark_dirty(void) {
    g_dirty = 1;
    g_dirty_vb = psp_display_vblanks();
}

static void lazy_init(void) {
    if (g_inited) return;
    g_inited = 1;
    uint8_t opt = psp_read8(METRO_OPT_SPEED_BYTE);
    int from_file = file_load();
    if (!from_file) {
        g_v = tenths_from_opt_idx(opt);
    }
    if (g_v < MIN_T) g_v = MIN_T;
    if (g_v > MAX_T) g_v = MAX_T;
    psp_log("speed: respect init %d.%d (%s, game opt_idx=%u)\n",
            g_v / 10, g_v % 10,
            from_file ? "from metro_speed.json" : "from game opt_idx",
            (unsigned)opt);
}

/* Read MainGame BPM and apply target speed to Panel. Returns 1 if applied. */
static int apply_to_panel(uint32_t panel_override, int snap, float *out_target, float *out_bpm) {
    if (psp_read32(METRO_SCENE_WORD) != METRO_SCENE_MAINGAME) return 0;
    uint32_t app = psp_read32(METRO_APP_PTR);
    if (!ram_ptr(app)) return 0;

    uint32_t panel = panel_override ? panel_override : (app + METRO_MG_OFF_PANEL);
    if (!ram_ptr(panel) || !psp_mem_ptr(panel + METRO_PANEL_OFF_SPEED_IDX_U8, 4)) return 0;

    float bpm = read_f32(app + METRO_MG_OFF_BPM_BASE);
    if (bpm < 20.0f || bpm > 1000.0f) {
        bpm = read_f32(app + METRO_MG_OFF_BPM_CUR);
    }
    if (bpm < 20.0f || bpm > 1000.0f) return 0;

    float base_scale = read_f32(panel + METRO_PANEL_OFF_BASE_SCALE);
    float target = metro_speed_calc_target(g_v + g_fever_boost, bpm, base_scale);
    if (target <= 0.0f) return 0;

    uint8_t idx = opt_idx_from_tenths(g_v);
    psp_write8(METRO_OPT_SPEED_BYTE, idx);
    psp_write32(panel + METRO_PANEL_OFF_SPEED_IDX, (uint32_t)idx);
    psp_write8(panel + METRO_PANEL_OFF_SPEED_IDX_U8, idx);

    int lanes = NUM_LANES;
#ifdef METRO_PANEL_OFF_LANES
    lanes = (int)psp_read32(panel + METRO_PANEL_OFF_LANES);  /* the game writes only the lanes of the mode */
    if (lanes < 1 || lanes > NUM_LANES) lanes = NUM_LANES;
#endif
    for (int lane = 0; lane < lanes; lane++) {
        uint32_t off = (uint32_t)(lane * 4);
        write_f32(panel + METRO_PANEL_OFF_TGT_SPEED + off, target);
        if (snap) {
            write_f32(panel + METRO_PANEL_OFF_CUR_SPEED + off, target);
        }
    }
    if (out_target) *out_target = target;
    if (out_bpm) *out_bpm = bpm;
    return 1;
}

static void hide_update(void);
void metro_speed_tick(void) {
    hide_update();
    if (!metro_speed_respect) return;

    uint32_t scene = psp_read32(METRO_SCENE_WORD);
    if (scene == METRO_SCENE_SELECT_MUSIC && !metro_club_tour_active()) lazy_init();   /* the box shows g_v from the first frame */
    if (scene != METRO_SCENE_MAINGAME) {
        g_song_app = 0;
        g_song_applied = 0;
        g_last_sp_state = 0;
        g_fever_boost = 0;
        if (g_dirty) {
            file_save();
            g_dirty = 0;
        }
        return;
    }

    if (metro_club_tour_active()) return;

    uint32_t app = psp_read32(METRO_APP_PTR);
    if (!ram_ptr(app)) return;

    uint32_t sp_state = psp_read32(app + METRO_MG_OFF_SP_STATE);
    if (app != g_song_app || (g_last_sp_state == 0 && sp_state == 1)) {
        g_song_app = app;
        g_song_applied = 0;
        g_fever_boost = 0;
    }
    g_last_sp_state = sp_state;

    if (!g_song_applied) {
        lazy_init();
        float tgt = 0.0f, bpm = 0.0f;
        if (apply_to_panel(0, 1, &tgt, &bpm)) {
            g_song_applied = 1;
            psp_log("speed: song start AV %d.%d -> tgt=%.4f (bpm=%.3f, idx=%u)\n",
                    g_v / 10, g_v % 10, (double)tgt, (double)bpm,
                    (unsigned)opt_idx_from_tenths(g_v));
        }
    }

    if (g_dirty && psp_display_vblanks() - g_dirty_vb >= 30) {
        file_save();
        g_dirty = 0;
    }
}

void metro_speed_flush(void) {
    if (g_dirty) {
        file_save();
        g_dirty = 0;
    }
}

/* ---- Linker --wrap hooks ---- */

static int is_fever_up_ra(uint32_t ra) {
    return ra == METRO_RA_FEVER_SPEED_UP_T1 || ra == METRO_RA_FEVER_SPEED_UP_T2;
}

static int is_fever_restore_ra(uint32_t ra) {
    return ra == METRO_RA_FEVER_SPEED_END || ra == METRO_RA_FEVER_SPEED_BREAK || ra == METRO_RA_FEVER_SPEED_BREAK2;
}

void METRO_REAL(METRO_FN_SPEED_UP)(void);
void METRO_WRAP(METRO_FN_SPEED_UP)(void) {
    uint32_t panel = psp_cpu.r[PSP_REG_A0];
    if (!speed_active()) {
        METRO_REAL(METRO_FN_SPEED_UP)();
        return;
    }
    lazy_init();
    int nv = g_v < MAX_T ? g_v + 1 : MAX_T;
    if (nv != g_v) {
        g_v = nv;
        mark_dirty();
    }
    METRO_REAL(METRO_FN_SPEED_UP)();
    float tgt = 0.0f, bpm = 0.0f;
    if (apply_to_panel(panel, 0, &tgt, &bpm)) {
        if (trace_speed() || 1) {
            psp_log("speed: R -> AV %d.%d (+%d.%d fever) tgt=%.4f bpm=%.3f vb=%llu\n",
                    g_v / 10, g_v % 10, g_fever_boost / 10, g_fever_boost % 10,
                    (double)tgt, (double)bpm, (unsigned long long)psp_display_vblanks());
        }
    }
}

void METRO_REAL(METRO_FN_SPEED_DOWN)(void);
void METRO_WRAP(METRO_FN_SPEED_DOWN)(void) {
    uint32_t panel = psp_cpu.r[PSP_REG_A0];
    if (!speed_active()) {
        METRO_REAL(METRO_FN_SPEED_DOWN)();
        return;
    }
    lazy_init();
    int nv = g_v > MIN_T ? g_v - 1 : MIN_T;
    if (nv != g_v) {
        g_v = nv;
        mark_dirty();
    }
    METRO_REAL(METRO_FN_SPEED_DOWN)();
    float tgt = 0.0f, bpm = 0.0f;
    if (apply_to_panel(panel, 0, &tgt, &bpm)) {
        if (trace_speed() || 1) {
            psp_log("speed: L -> AV %d.%d (+%d.%d fever) tgt=%.4f bpm=%.3f vb=%llu\n",
                    g_v / 10, g_v % 10, g_fever_boost / 10, g_fever_boost % 10,
                    (double)tgt, (double)bpm, (unsigned long long)psp_display_vblanks());
        }
    }
}

void METRO_REAL(METRO_FN_PANEL_SET_SPD_IDX)(void);
void METRO_WRAP(METRO_FN_PANEL_SET_SPD_IDX)(void) {
    uint32_t panel = psp_cpu.r[PSP_REG_A0];
    uint32_t ra = psp_cpu.r[PSP_REG_RA];

    /* Item 2 (Fever Respect): block Fever speed-up and restore calls completely. */
    if (metro_fever_should_block_speedup(ra)) {
        return;
    }

    if (!speed_active()) {
        METRO_REAL(METRO_FN_PANEL_SET_SPD_IDX)();
        return;
    }

    lazy_init();
    if (is_fever_up_ra(ra)) {
        /* Original Fever + Respect Speed: add +0.5 AV boost on top of g_v. */
        if (g_v + g_fever_boost + 5 <= MAX_T + 5) {
            g_fever_boost += 5;
        }
        float tgt = 0.0f, bpm = 0.0f;
        if (apply_to_panel(panel, 0, &tgt, &bpm)) {
            psp_log("speed: fever boost -> AV %d.%d (+%d.%d) tgt=%.4f bpm=%.3f\n",
                    g_v / 10, g_v % 10, g_fever_boost / 10, g_fever_boost % 10,
                    (double)tgt, (double)bpm);
        }
        return;
    }
    if (is_fever_restore_ra(ra)) {
        g_fever_boost = 0;
        float tgt = 0.0f, bpm = 0.0f;
        if (apply_to_panel(panel, 0, &tgt, &bpm)) {
            psp_log("speed: fever restore -> AV %d.%d tgt=%.4f bpm=%.3f\n",
                    g_v / 10, g_v % 10, (double)tgt, (double)bpm);
        }
        return;
    }

    /* Song init / non-Fever SetSpeedIndex: run real, then apply AV target if BPM is ready. */
    METRO_REAL(METRO_FN_PANEL_SET_SPD_IDX)();
    uint32_t app = psp_read32(METRO_APP_PTR);
    int snap = (ram_ptr(app) && psp_read32(app + METRO_MG_OFF_SP_STATE) == 0) ? 1 : 0;
    float tgt = 0.0f, bpm = 0.0f;
    if (apply_to_panel(panel, snap, &tgt, &bpm)) {
        g_song_applied = 1;
        if (trace_speed()) {
            psp_log("speed: set_idx(ra=0x%08X) -> AV %d.%d tgt=%.4f bpm=%.3f snap=%d\n",
                    ra, g_v / 10, g_v % 10, (double)tgt, (double)bpm, snap);
        }
    }
}

/* ---- Selection (FreeSelectMusic): L / R in steps of 0.1 and the speed box showing the tenths ----
 * 0xB18D0(obj, dir) is the selection's step of the speed byte (one index, 0.5 up to 4.0x). Respect lets it run, then takes
 * a 0.1 step of g_v and writes the valid index of the new speed back, so the SD.BIN keeps a legal value. The box is the game's
 * own sprite ("3.0x", its width animates); a host overlay covers it with a box of the widest size showing the tenths. */
void METRO_REAL(METRO_FN_SELECT_SPEED_STEP)(void);
void METRO_WRAP(METRO_FN_SELECT_SPEED_STEP)(void) {
    const int down = (psp_cpu.r[PSP_REG_A1] & 0xFFu) != 0;
    METRO_REAL(METRO_FN_SELECT_SPEED_STEP)();
    if (!speed_active()) return;
    lazy_init();
    int nv = g_v + (down ? -1 : 1);
    nv = nv < MIN_T ? MIN_T : nv > MAX_T ? MAX_T : nv;
    if (nv != g_v) {
        g_v = nv;
        mark_dirty();
    }
    psp_write8(METRO_OPT_SPEED_BYTE, opt_idx_from_tenths(g_v));
    psp_log("speed: selection %s -> AV %d.%d (byte %u) vb=%llu\n", down ? "L" : "R", g_v / 10, g_v % 10, (unsigned)opt_idx_from_tenths(g_v), (unsigned long long)psp_display_vblanks());
}

/* ---- Pause (MainGame): the speed slider ----
 * 0x5927C (BS 0x71C28) is the slider widget's per-frame update: it calls the step 0x59864 (L/R while paused; the value at +0xB4 goes
 * one game index up or down, wrapping through 0.5x) and the pause update (0x423DC) then pushes that index to the Panel. The step
 * is called from the same file, where a --wrap does not reach, so the update is wrapped. Respect lets it run, reads the direction
 * from the index it left, takes a 0.1 step of g_v instead, writes the valid index of the new speed back (no wrap: 1.0..7.0) and
 * applies the target to the Panel itself, since 0.1 steps often keep the same index and the push would never come. */
void METRO_REAL(METRO_FN_PAUSE_SLIDER_UPDATE)(void);
void METRO_WRAP(METRO_FN_PAUSE_SLIDER_UPDATE)(void) {
    const uint32_t w = psp_cpu.r[PSP_REG_A0];
    const uint32_t app = psp_read32(METRO_APP_PTR);
    const int ok = speed_active() && psp_read32(METRO_SCENE_WORD) == METRO_SCENE_MAINGAME && ram_ptr(app) && ram_ptr(w) &&
                   psp_read32(app + METRO_MG_OFF_SP_STATE) == 2;
    const uint32_t o = ok ? psp_read32(w + METRO_PAUSE_SLIDER_VAL) : 0;
    METRO_REAL(METRO_FN_PAUSE_SLIDER_UPDATE)();
    if (!ok) return;
    const uint32_t n = psp_read32(w + METRO_PAUSE_SLIDER_VAL);
    if (n == o || o > 10 || n > 10) return;
    lazy_init();
    const int up = n == (o == 10 ? 0u : o + 1u);
    const int nv = g_v + (up ? 1 : -1);
    g_v = nv < MIN_T ? MIN_T : nv > MAX_T ? MAX_T : nv;
    mark_dirty();
    psp_write32(w + METRO_PAUSE_SLIDER_VAL, opt_idx_from_tenths(g_v));
    float tgt = 0.0f, bpm = 0.0f;
    apply_to_panel(0, 0, &tgt, &bpm);
    psp_log("speed: pause %s -> AV %d.%d (byte %u) tgt=%.4f vb=%llu\n", up ? "R" : "L", g_v / 10, g_v % 10, (unsigned)opt_idx_from_tenths(g_v), (double)tgt, (unsigned long long)psp_display_vblanks());
}

/* ---- The widgets the game draws with a speed of its own, redrawn by the host (Respect only) ----
 * The selection's bar ("L -[3.0x]- R": the bar strip, the box frame and the digits, three textures), the pause slider's box and the
 * "SPEED x 2.0" digits of the play. psprecomp does not draw them (psp_render_set_hide_rules) and draws the images painted here in
 * their place (psp_render_set_hide_paint), so the game's fades and dialogs cover them like the originals: the box with the tenths,
 * the L / R pills labelled by the button style, the play's digits. Original keeps the game's own. */
enum { HW_BAR, HW_FRAME, HW_SELDIG, HW_HUDDIG, HW_PFRAME, HW_PDIG, HW_N };
static const psp_hide_rule k_hide[] = {
    { METRO_SPEEDUI_BAR_KEY,    METRO_SPEEDUI_BAR_RECT },
    { METRO_SPEEDUI_FRAME_KEY,  METRO_SPEEDUI_FRAME_RECT },
    { METRO_SPEEDUI_SELDIG_KEY, METRO_SPEEDUI_SELDIG_RECT },
    { METRO_SPEEDUI_HUDDIG_KEY, METRO_SPEEDUI_HUDDIG_RECT },
    { METRO_SPEEDUI_FRAME_KEY,  METRO_SPEEDUI_PAUSE_FRAME_RECT },   /* the pause slider's box: the same two sprites, elsewhere */
    { METRO_SPEEDUI_SELDIG_KEY, METRO_SPEEDUI_PAUSE_DIG_RECT },
};
static int g_hide_on;

static void hide_update(void) {
    const int want = speed_active();
    if (want == g_hide_on) return;
    psp_render_set_hide_rules(k_hide, want ? (int)(sizeof k_hide / sizeof k_hide[0]) : 0);
    g_hide_on = want;
}

/* 0xAABBGGRR pixel blend of rgb at coverage a (0..1) */
static void blend_px(uint32_t *px, int w, int h, int x, int y, unsigned rgb, float a) {
    if (x < 0 || y < 0 || x >= w || y >= h || a <= 0.0f) return;
    uint32_t *d = &px[(size_t)y * (size_t)w + (size_t)x];
    const unsigned r = rgb >> 16 & 255u, g = rgb >> 8 & 255u, b = rgb & 255u;
    const unsigned dr = *d & 255u, dg = *d >> 8 & 255u, db = *d >> 16 & 255u, da = *d >> 24;
    const float ia = 1.0f - a;
    const unsigned oa = (unsigned)(a * 255.0f + da * ia);
    *d = (unsigned)(r * a + dr * ia) | (unsigned)(g * a + dg * ia) << 8 | (unsigned)(b * a + db * ia) << 16 | (oa > 255u ? 255u : oa) << 24;
}

static void text_c(uint32_t *px, int w, int h, float s, const char *t, float em, float cx, float base, unsigned rgb, float a) {
    mfont_draw(px, w, h, t, 1, em * s, cx * s - mfont_width(t, 1, em * s) * 0.5f, base * s, rgb, a);
}

/* a rectangle of frame units (x, y, w, h), solid; unit pixels stay square at any internal scale */
static void fillu(uint32_t *px, int w, int h, float s, int x, int y, int cw, int ch, unsigned rgb, float a) {
    for (int yy = (int)floorf(y * s + 0.5f); yy < (int)floorf((y + ch) * s + 0.5f); yy++)
        for (int xx = (int)floorf(x * s + 0.5f); xx < (int)floorf((x + cw) * s + 0.5f); xx++) blend_px(px, w, h, xx, yy, rgb, a);
}

/* The measures are the game's own art, read from its textures: the bar strip is 128 x 16 (the line between the pills at rows 3..5
 * from x 24 to 102, the L pill x 1..22 and the R pill x 104..125, 10 rows high, their outer top corner cut), the box frame sprite is
 * 64 x 32 with the box at x 6..54, y 6..21 (a light frame, black inside). */
static void bar_paint(uint32_t *px, int w, int h, float s) {
    fillu(px, w, h, s, 24, 3, 79, 1, 0x484848, 1.0f);
    fillu(px, w, h, s, 24, 4, 79, 1, 0x7C7C7C, 1.0f);
    fillu(px, w, h, s, 24, 5, 79, 1, 0xC8C8C8, 1.0f);
    char lab[2][4] = { "L", "R" };
    metro_buttons_shoulder_label(0, lab[0]);
    metro_buttons_shoulder_label(1, lab[1]);
    for (int side = 0; side < 2; side++) {
        for (int row = 0; row < 10; row++) {
            const int cut = 9 - row;                            /* the outer end is cut diagonally toward the top */
            if (side == 0) fillu(px, w, h, s, 1 + cut, row, 22 - cut, 1, 0x000000, 1.0f);
            else fillu(px, w, h, s, 104, row, 22 - cut, 1, 0x000000, 1.0f);
        }
        const float em = strlen(lab[side]) > 1 ? 5.6f : 8.0f;
        text_c(px, w, h, s, lab[side], em, (side == 0 ? 14.0f : 113.0f) + 0.5f, 7.6f, 0xF0F0F0, 1.0f);
    }
}

/* psp_render_set_hide_paint: the image for one of the hidden widgets. The digits' own sprites get none: the box image has them. */
static int hide_paint(int rule, const int *box, psp_hide_image *img) {
    static uint32_t *buf[HW_N];
    static uint32_t gen[HW_N];
    if (rule < 0 || rule >= HW_N || rule == HW_SELDIG || rule == HW_PDIG) return 0;
    const int sc = psp_render_scale < 1 ? 1 : psp_render_scale > 8 ? 8 : psp_render_scale;
    const int hud = rule == HW_HUDDIG;
    const int v = rule == HW_PFRAME ? g_v : g_v + g_fever_boost;
    img->x = img->y = 0;
    if (rule == HW_BAR) { img->cw = 128; img->ch = 16; }
    else if (!hud) { img->x = img->y = 6; img->cw = 49; img->ch = 16; }
    else { img->x = 4; img->y = box[3] - box[1] - 33; img->cw = 38; img->ch = 34; }   /* digits: baseline 3 above the sprites' foot */
    img->w = img->cw * sc;
    img->h = img->ch * sc;
    const uint32_t want = 1u + (uint32_t)(rule == HW_BAR ? (int)metro_buttons_effective_style() : v) * 16u + (uint32_t)sc;
    if (gen[rule] != want) {
        uint32_t *px = realloc(buf[rule], (size_t)img->w * (size_t)img->h * 4u);
        if (!px) return 0;
        buf[rule] = px;
        gen[rule] = want;
        memset(px, 0, (size_t)img->w * (size_t)img->h * 4u);
        const float s = (float)sc;
        char t[8];
        if (rule == HW_BAR) bar_paint(px, img->w, img->h, s);
        else if (!hud) {
            fillu(px, img->w, img->h, s, 0, 0, 49, 16, 0xB0B0B8, 1.0f);
            fillu(px, img->w, img->h, s, 1, 1, 47, 14, 0x000000, 1.0f);
            snprintf(t, sizeof t, "%d.%dx", v / 10, v % 10);
            text_c(px, img->w, img->h, s, t, 11.5f, 24.5f, 12.2f, rule == HW_PFRAME ? METRO_SPEEDUI_PAUSE_RGB : 0xEAEAEA, 1.0f);
        } else {
            snprintf(t, sizeof t, "%d.%d", v / 10, v % 10);
            float em = 37.0f / mfont_width(t, 1, 1.0f);   /* the game's digits are 37 units wide */
            if (em > 33.0f) em = 33.0f;
            text_c(px, img->w, img->h, s, t, em, 18.5f, 30.0f, 0xF4F4F4, 1.0f);
        }
        for (size_t i = 0; i < (size_t)img->w * (size_t)img->h; i++) {   /* blend_px leaves premultiplied colour; the GE blends straight */
            const uint32_t p = px[i], a = p >> 24;
            if (!a || a == 255u) continue;
            uint32_t c = a << 24;
            for (int k = 0; k < 24; k += 8) { const uint32_t u = ((p >> k & 255u) * 255u + a / 2u) / a; c |= (u > 255u ? 255u : u) << k; }
            px[i] = c;
        }
    }
    img->px = buf[rule];
    img->gen = want;
    return 1;
}

void metro_speed_init(void) {
    g_v = 20; g_fever_boost = 0; g_inited = 0; g_dirty = 0; g_dirty_vb = 0;
    g_song_app = 0; g_song_applied = 0; g_last_sp_state = 0;
    g_hide_on = 0;
    psp_render_set_hide_paint(hide_paint);
}
#else /* edition without this feature: the options stay accepted and have no effect */
int metro_speed_respect = 0;
int metro_club_tour_active(void) { return 0; }
void metro_speed_set_dir(const char *dir) { (void)dir; }
void metro_speed_init(void) {}
void metro_speed_tick(void) {}
void metro_speed_flush(void) {}
int metro_speed_get_tenths(void) { return 0; }
#endif
