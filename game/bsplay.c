/* bsplay.c -- Black Square play options (Round 42, docs/bs-play-options.md). Nothing here is game content: it reads and writes
 * fields of the running guest by the offsets of the edition header, as the other host features do.
 *
 * Findings (BS-KR 1.13, measured with the player's own disc):
 *  - Every chart has one note on the analog lane (13) with the event type (u16 at +15) 10, at tick 768: the opening ("Try your ability.
 *    Do it!", voice doit.vce). The game starts every song muted (Judge+412 and ScorePlayer+9596 = -5000, the BGM attenuation
 *    applied by 0x00010EAC); a hit on a type-10 note unmutes it (0) and plays the voice, a BREAK keeps it muted
 *    (0x000656D0). Only type 10 does this; the Panel draws it with its own sprite (0x00069C54: sprite +180, the other analog notes
 *    +176). Types 3, 4 and 5 (the other analog notes) never mute.
 *  - Judge and Panel get their notes from the chart's note table (chart + 4958, 36-byte events sorted by lane) through the event fetch
 *    0x00075580 (first note of a lane, into a buffer) and 0x00075764 (the next one). Changing what these two return changes what the
 *    game judges and draws; the ScorePlayer's own event list (chart + 77740) is left alone.
 *  - 0x00065B00 (called by 0x000660A4) matches a note of lane L with ANY newly pressed free button; the Japanese edition's matcher
 *    (BS-JP 0x0005C650) only accepts button L. "Strict" shows the matcher only the note's own button bit. */
#include "edition.h"
#include "bsplay.h"

int metro_bs_analog_skip = 0;
int metro_bs_key_strict = 0;
int metro_bs_green_normal = 0;

#if METRO_HAS_BSPLAY
#include <psprecomp/cpu.h>
#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>

#include <stdlib.h>
#include <string.h>

void METRO_CAT(psp_func_, METRO_CALL_BGM_VOLUME)(void);

static int muted_start(uint32_t v) { return v == (uint32_t)METRO_MUTE_ATTENUATION; }
static int unmute_wanted(void) { return metro_bs_analog_skip || metro_bs_green_normal; }
static int is_green_analog(uint32_t ev) {
    return psp_read8(ev + 4u) == 1u && psp_read8(ev + 5u) == METRO_LANE_ANALOG && (psp_read8(ev + 15u) | psp_read8(ev + 16u) << 8) == METRO_EVENT_TYPE_GREEN;
}
static int mem_ok(uint32_t a, uint32_t n) { return a && psp_mem_ptr(a, n); }

/* ---- strict key. The per-note step of the Judge (0x00066E8C: s0 = the frame's input state, u16 at +2 = the buttons newly pressed, bit =
 * lane index; s3 = lane index; s2 = the note) matches a note with ANY newly pressed free button (BS-JP's matcher only takes the note's
 * own bit). The step's matchers are in the same translation unit and cannot be wrapped, so the first call it makes out of the unit
 * (the ScorePlayer tick getter 0x00077420, return site 0x00066ED8) is the hook: the input shows only the note's own bit from there;
 * the next call of the getter (the next note's step, or any other code) puts the bits the step did not use back. Hidden notes, the
 * analog lane and sounds (lane codes from 12) keep the original behaviour. ---- */
static uint32_t g_strict_st, g_strict_before, g_strict_own;
static void strict_restore(void) {
    if (!g_strict_st) return;
    const uint16_t after = psp_read16(g_strict_st + METRO_INPUT_OFF_PRESSED);
    psp_write16(g_strict_st + METRO_INPUT_OFF_PRESSED, (uint16_t)((g_strict_before & ~g_strict_own) | (after & g_strict_own)));
    g_strict_st = 0;
}
void METRO_REAL(METRO_FN_SP_TICK)(void);
void METRO_WRAP(METRO_FN_SP_TICK)(void) {
    static int trace = -1;              /* EMOTIONALSENSE_METRO_TRACE_BSPLAY=1: every step with a button pressed, to the log (a test aid) */
    if (trace < 0) trace = getenv("EMOTIONALSENSE_METRO_TRACE_BSPLAY") != NULL;
    strict_restore();
    if (psp_cpu.frame && psp_cpu.frame->ret == METRO_RA_NOTE_STEP) {
        const uint32_t st = psp_cpu.r[PSP_REG_S0], lane = psp_cpu.r[PSP_REG_S3], note = psp_cpu.r[PSP_REG_S2];
        if (mem_ok(st + METRO_INPUT_OFF_PRESSED, 2) && mem_ok(note, 36) && lane < METRO_LANE_SLOTS) {
            const uint16_t before = psp_read16(st + METRO_INPUT_OFF_PRESSED);
            if (trace && before)
                psp_log("bsplay: step vb=%llu idx=%u note lane=%u tick=%u pressed=%04X\n", (unsigned long long)psp_display_vblanks(), lane,
                        psp_read8(note + 5u), psp_read32(note), before);
            if (metro_bs_key_strict && psp_read8(note + 5u) < METRO_LANE_HIDDEN) {
                g_strict_st = st; g_strict_before = before; g_strict_own = 1u << lane;
                psp_write16(st + METRO_INPUT_OFF_PRESSED, (uint16_t)(before & g_strict_own));
            }
        }
    }
    METRO_REAL(METRO_FN_SP_TICK)();
}

/* ---- no mute at the start: Judge::Reset (0x00067ABC), the ScorePlayer volume init (0x00077918) and its reset (0x00077968) set the -5000 ---- */
void METRO_REAL(METRO_FN_JUDGE_RESET)(void);
void METRO_WRAP(METRO_FN_JUDGE_RESET)(void) {
    const uint32_t judge = psp_cpu.r[PSP_REG_A0];
    METRO_REAL(METRO_FN_JUDGE_RESET)();
    if (!unmute_wanted() || !mem_ok(judge + METRO_JUDGE_OFF_VOLUME, 4) || !muted_start(psp_read32(judge + METRO_JUDGE_OFF_VOLUME))) return;
    const uint32_t sp = psp_read32(judge + METRO_JUDGE_OFF_SP), bgm = psp_read32(judge + METRO_JUDGE_OFF_BGM);
    psp_write32(judge + METRO_JUDGE_OFF_VOLUME, 0);
    if (mem_ok(sp + METRO_SP_OFF_VOLUME, 4)) psp_write32(sp + METRO_SP_OFF_VOLUME, 0);
    if (bgm) {                          /* the call that applies it to the BGM, as the game does when a green note is hit */
        uint32_t r[PSP_NUM_GPR];
        float f[32];
        memcpy(r, psp_cpu.r, sizeof r);
        memcpy(f, psp_cpu.f, sizeof f);
        psp_cpu.r[PSP_REG_A0] = bgm;
        psp_cpu.r[PSP_REG_A1] = 0;
        METRO_CAT(psp_func_, METRO_CALL_BGM_VOLUME)();
        memcpy(psp_cpu.r, r, sizeof r);
        memcpy(psp_cpu.f, f, sizeof f);
    }
    psp_log("bsplay: no mute at the song start vb=%llu (%s)\n", (unsigned long long)psp_display_vblanks(),
            metro_bs_analog_skip ? "analog opening skipped" : "green notes normal");
}

static void sp_unmute(uint32_t sp) {
    if (unmute_wanted() && mem_ok(sp + METRO_SP_OFF_VOLUME, 4) && muted_start(psp_read32(sp + METRO_SP_OFF_VOLUME))) psp_write32(sp + METRO_SP_OFF_VOLUME, 0);
}
void METRO_REAL(METRO_FN_SP_INIT_VOLUME)(void);
void METRO_WRAP(METRO_FN_SP_INIT_VOLUME)(void) {
    const uint32_t sp = psp_cpu.r[PSP_REG_A0];
    METRO_REAL(METRO_FN_SP_INIT_VOLUME)();
    sp_unmute(sp);
}
void METRO_REAL(METRO_FN_SP_RESET)(void);
void METRO_WRAP(METRO_FN_SP_RESET)(void) {
    const uint32_t sp = psp_cpu.r[PSP_REG_A0];
    METRO_REAL(METRO_FN_SP_RESET)();
    sp_unmute(sp);
}

/* ---- the notes the game judges and draws: the first note of a lane (0x00075580: a0 chart, a2 = which, t1 = the 36-byte buffer, t2 =
 * the lane's iterator {lane, note index}; returns 1 when there is one) and the next one (0x00075764: a0 chart, a1 = 1, a2 = the
 * buffer, a3 = the iterator; returns 0 at the end of the lane). Green notes: skipped (the opening) or made ordinary analog notes. ---- */
static void green_fix(uint32_t ev) {
    if (metro_bs_green_normal && mem_ok(ev, 36) && is_green_analog(ev)) { psp_write8(ev + 15u, METRO_EVENT_TYPE_ANALOG); psp_write8(ev + 16u, 0); }
}
void METRO_REAL(METRO_FN_EVENT_NEXT)(void);
void METRO_WRAP(METRO_FN_EVENT_NEXT)(void) {
    const uint32_t buf = psp_cpu.r[PSP_REG_A2];
    METRO_REAL(METRO_FN_EVENT_NEXT)();
    if (psp_cpu.r[PSP_REG_V0]) green_fix(buf);
}
void METRO_REAL(METRO_FN_EVENT_FETCH)(void);
void METRO_WRAP(METRO_FN_EVENT_FETCH)(void) {
    const uint32_t chart = psp_cpu.r[PSP_REG_A0], nth = psp_cpu.r[PSP_REG_A2], buf = psp_cpu.r[PSP_REG_T1], iter = psp_cpu.r[PSP_REG_T2];
    METRO_REAL(METRO_FN_EVENT_FETCH)();
    if (!psp_cpu.r[PSP_REG_V0] || !mem_ok(buf, 36) || !is_green_analog(buf)) return;
    if (metro_bs_analog_skip && nth == 0 && iter) {         /* the opening is the first note of the analog lane: step on to the next, or to none */
        psp_cpu.r[PSP_REG_A0] = chart; psp_cpu.r[PSP_REG_A1] = 1; psp_cpu.r[PSP_REG_A2] = buf; psp_cpu.r[PSP_REG_A3] = iter;
        METRO_REAL(METRO_FN_EVENT_NEXT)();
        if (psp_cpu.r[PSP_REG_V0] && psp_read8(buf + 5u) != METRO_LANE_ANALOG) psp_cpu.r[PSP_REG_V0] = 0;   /* the next lane's note is none of ours */
        static int logged;
        if (!logged++) psp_log("bsplay: opening note skipped in the event fetch vb=%llu\n", (unsigned long long)psp_display_vblanks());
        green_fix(buf);
    } else green_fix(buf);
}
#endif
