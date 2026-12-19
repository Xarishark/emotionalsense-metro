/* fever.c -- Optional Respect Auto Fever for EmotionalSense-Metro (CE-KR / ULKS-46190; BS-KR since R71, addresses in editions/bs_kr.h).
 *
 * Original game behavior (docs/ce-gameplay-addrs.md):
 *   - Fever sub-object at *METRO_APP_PTR + METRO_MG_OFF_FEVER (+0x34824).
 *   - Fever+0x166 (auto): native Auto Fever flag (0x0004C89C).
 *   - Fever+0x16 (no_speedup): inhibits +1 speed step in Type 1 (0x0004D264), NOT checked in Type 2 (0x0004CF8C).
 *   - Type 1 (0x0004D36C) and Type 2 (0x0004D08C) call Panel::SetSpeedIndex (0x00052108) with idx+1;
 *     Fever::End (0x0004CC1C) and Fever::Break (0x0004DBA4) call 0x00052108 to restore saved_speed_idx.
 *
 * Respect mode (opt-in via --fever respect / EMOTIONALSENSE_METRO_FEVER=respect):
 *   - CE: Fever+0x166 stays 0 and Fever::Tick (0x0004C774) runs the button trigger (0x0004BAA8) when READY: Auto Fever without the
 *     native discount (level capped at x3, bigger gauge); x5 is reachable. Other editions: enables Fever+0x166 (native Auto Fever).
 *   - Fever stays disabled when the mode disables it.
 *   - Sets Fever+0x16 (no_speedup) = 1 AND blocks all 4 Fever calls to Panel::SetSpeedIndex (0x00052108)
 *     so neither Type 1 nor Type 2 alters lane speed.
 *   - Club Tour always plays Original. */

#include "edition.h"
#include "fever.h"

#if METRO_HAS_RESPECT
#include "speed.h"

#include <psprecomp/cpu.h>
#include <string.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>

#include <stdint.h>

int metro_fever_respect = 0; /* default: original */

#ifdef METRO_FN_FEVER_TICK
/* CE: the native Auto Fever (Fever+0x166, 0x0004BAE4) is a discounted path: the level stops at x3 (0x0004BBC4 clamps it to 2),
 * against x5 for the button path (0x0004D264). So the flag stays 0 and the host presses the button for the player: when the
 * gauge is full (READY) Fever::Tick runs the same trigger the button runs (x7 effector included on Black Square). Editions without METRO_FN_FEVER_TICK use the flag. */
#define METRO_AUTO_BY_TRIGGER 1
static int fever_active(void);
void METRO_CAT(psp_func_, METRO_CALL_FEVER_TRIGGER)(void);
void METRO_REAL(METRO_FN_FEVER_TICK)(void);
void METRO_WRAP(METRO_FN_FEVER_TICK)(void) {
    uint32_t fever = psp_cpu.r[PSP_REG_A0];
    if (fever_active() && psp_mem_ptr(fever + METRO_FEVER_OFF_TYPE2_HOLD, 1) &&
        !psp_read8(fever + METRO_FEVER_OFF_DISABLED) &&
#ifndef METRO_FEVER_AUTO_X7
        !psp_read8(fever + METRO_FEVER_OFF_TYPE2_HOLD) &&
#endif
#ifdef METRO_FEVER_KEEP_NATIVE_AUTO
        !psp_read8(fever + METRO_FEVER_OFF_AUTO) &&
#endif
        psp_read8(fever + METRO_FEVER_OFF_READY)) {
        uint32_t r[PSP_NUM_GPR];   /* Tick's own arguments (fever, dt) must survive the extra call */
        float f[32];
        memcpy(r, psp_cpu.r, sizeof r);
        memcpy(f, psp_cpu.f, sizeof f);
        METRO_CAT(psp_func_, METRO_CALL_FEVER_TRIGGER)();
        memcpy(psp_cpu.r, r, sizeof r);
        memcpy(psp_cpu.f, f, sizeof f);
    }
    METRO_REAL(METRO_FN_FEVER_TICK)();
}
#endif

static uint32_t g_logged_app = 0;

static int ram_ptr(uint32_t a) {
    return a >= 0x08000000u && a < 0x0A000000u;
}

static int fever_active(void) {
    return metro_fever_respect && !metro_club_tour_active();
}

int metro_fever_should_block_speedup(uint32_t ra) {
    if (!fever_active()) return 0;
    if (ra != METRO_RA_FEVER_SPEED_UP_T1 &&
        ra != METRO_RA_FEVER_SPEED_UP_T2 &&
        ra != METRO_RA_FEVER_SPEED_END &&
        ra != METRO_RA_FEVER_SPEED_BREAK &&
        ra != METRO_RA_FEVER_SPEED_BREAK2) {
        return 0;
    }

    /* Also clear speed_boosted flag so Fever Type 2 does not attempt restore later. */
    if (psp_read32(METRO_SCENE_WORD) == METRO_SCENE_MAINGAME) {
        uint32_t app = psp_read32(METRO_APP_PTR);
        if (ram_ptr(app)) {
            uint32_t fever = app + METRO_MG_OFF_FEVER;
            if (psp_mem_ptr(fever + METRO_FEVER_OFF_SPEED_BOOSTED, 1)) {
                psp_write8(fever + METRO_FEVER_OFF_SPEED_BOOSTED, 0);
            }
        }
    }
    psp_log("fever: respect blocked speed change (ra=0x%08X)\n", ra);
    return 1;
}

void metro_fever_tick(void) {
    if (!metro_fever_respect) return;

    uint32_t scene = psp_read32(METRO_SCENE_WORD);
    if (scene != METRO_SCENE_MAINGAME) {
        g_logged_app = 0;
        return;
    }
    if (metro_club_tour_active()) return;

    uint32_t app = psp_read32(METRO_APP_PTR);
    if (!ram_ptr(app)) return;

    uint32_t fever = app + METRO_MG_OFF_FEVER;
    if (!psp_mem_ptr(fever + METRO_FEVER_OFF_AUTO, 1)) return;

    uint8_t disabled = psp_read8(fever + METRO_FEVER_OFF_DISABLED);
    if (!disabled) {
#ifdef METRO_AUTO_BY_TRIGGER
#ifdef METRO_FEVER_KEEP_NATIVE_AUTO
        /* the game's own auto fires; give it the button's gauge sizes so it is not discounted */
        if (psp_read8(fever + METRO_FEVER_OFF_AUTO) != 0) {
            for (uint32_t row = fever + METRO_FEVER_OFF_ROWS, i = 0; i < 5; i++, row += 22u) psp_write16(row + 6u, psp_read16(row + 4u));
        }
#else
        if (psp_read8(fever + METRO_FEVER_OFF_AUTO) != 0) psp_write8(fever + METRO_FEVER_OFF_AUTO, 0);
#endif
#else
        if (psp_read8(fever + METRO_FEVER_OFF_AUTO) == 0) {
            psp_write8(fever + METRO_FEVER_OFF_AUTO, 1);
        }
#endif
        if (psp_read8(fever + METRO_FEVER_OFF_NO_SPEEDUP) == 0) {
            psp_write8(fever + METRO_FEVER_OFF_NO_SPEEDUP, 1);
        }
        if (g_logged_app != app) {
            g_logged_app = app;
            psp_log("fever: respect active (auto by trigger, no_speedup=1)\n");
        }
    }
}
#else /* edition without this feature: the options stay accepted and have no effect */
int metro_fever_respect = 0;
void metro_fever_tick(void) {}
int metro_fever_should_block_speedup(uint32_t ra) { (void)ra; return 0; }
#endif
