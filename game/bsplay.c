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
#include "calibrate.h"

int metro_bs_analog_skip = 0;
int metro_bs_key_strict = 0;
int metro_bs_green_normal = 0;
#if !METRO_HAS_BSPLAY
void metro_bsplay_on_start(uint32_t sp) { (void)sp; }
#endif

#if METRO_HAS_BSPLAY
#include <psprecomp/cpu.h>
#include <psprecomp/hle.h>
#include <psprecomp/log.h>
#include <psprecomp/mem.h>

#include <stdlib.h>
#include <string.h>


void METRO_CAT(psp_func_, METRO_FN_BGM_VOLUME)(void);

static int muted_start(uint32_t v) { return v == (uint32_t)METRO_MUTE_ATTENUATION; }
static int unmute_wanted(void) { return metro_bs_analog_skip || metro_bs_green_normal; }
static int is_green_analog(uint32_t ev) {
    return psp_read8(ev + 4u) == 1u && psp_read8(ev + 5u) == METRO_LANE_ANALOG && (psp_read8(ev + 15u) | psp_read8(ev + 16u) << 8) == METRO_EVENT_TYPE_GREEN;
}
static int mem_ok(uint32_t a, uint32_t n) { return a && psp_mem_ptr(a, n); }

/* ---- skipping the silence of the opening. The BGM stream (sceVaudio, host channel 8) starts with the song and its first sound is
 * ~2.8 s in (the voice and the opening note filled it); without the note it is silence. The chart's first sound event (lane code 14 and
 * up) says how much can be skipped (tick 768..1536 by chart). The BGM output is dropped for that long (psprecomp psp_audio_skip_ms: the
 * game's decoder runs through it fast) and, when the stream has arrived, the score clock is set to the same point (as a negative
 * --audio-offset does in av_offset.c), so the music and the notes keep the original's timeline. Moving the clock at the start instead
 * would put the notes ahead of the music by the time the decoder takes. ---- */
static uint32_t g_skip_sp;
static int g_skip_ms;
static uint64_t g_skip_vb;

void metro_bsplay_on_start(uint32_t sp) {
    g_skip_sp = 0;
    if (!metro_bs_analog_skip || !mem_ok(sp, 4)) return;
    const uint32_t chart = psp_read32(sp + METRO_SP_OFF_CHART);
    if (!mem_ok(chart, METRO_CHART_OFF_EVENTS + 36u)) return;
    const uint32_t n = psp_read32(chart + METRO_CHART_OFF_COUNT);
    uint32_t bits = psp_read32(chart + METRO_CHART_OFF_BPM), first = ~0u;
    float bpm;
    memcpy(&bpm, &bits, sizeof bpm);
    if (n == 0 || n > 5000 || !(bpm > 20.0f && bpm < 400.0f) || !mem_ok(chart + METRO_CHART_OFF_EVENTS, 36u * n)) return;
    uint32_t open = ~0u, note = ~0u;                       /* ticks of the opening note and of the first playable note */
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t e = chart + METRO_CHART_OFF_EVENTS + 36u * i, tick = psp_read32(e), lane = psp_read8(e + 5u);
        if (psp_read8(e + 4u) != 1u) continue;
        if (lane == METRO_LANE_ANALOG && is_green_analog(e) && tick < open) open = tick;
        if (lane >= 3u && lane < METRO_LANE_HIDDEN && tick < note) note = tick;
    }
    if (open == ~0u) return;
    const double ms_per_tick = 60000.0 / ((double)bpm * 192.0);
    /* the voice "Try your ability. Do it!" plays from the opening note's time and lasts METRO_OPENING_VOICE_MS (measured on the output) */
    int ms = (int)((double)open * ms_per_tick) + METRO_OPENING_VOICE_MS;
    if (note != ~0u && (double)note * ms_per_tick - 2000.0 < ms) ms = (int)((double)note * ms_per_tick - 2000.0);   /* the first notes still scroll in */
    if (ms < 100) return;
    g_skip_ms = ms;
    g_skip_sp = sp;
    g_skip_vb = psp_display_vblanks();
    psp_audio_skip_ms(METRO_BGM_AUDIO_CHANNEL, g_skip_ms);
    psp_log("bsplay: skipping the opening: %d ms (opening note at tick %u, first note at tick %u)\n", g_skip_ms, open, note);
}

/* polled by the score tick getter: once the BGM has arrived at the skipped point the score clock goes there too */
static void skip_poll(void) {
    if (!g_skip_sp) return;
    const uint32_t sp = g_skip_sp;
    if (psp_read32(METRO_SCENE_WORD) != METRO_SCENE_MAINGAME) { g_skip_sp = 0; return; }
    if (!mem_ok(sp + METRO_SP_OFF_TICK, 4) || !mem_ok(sp + METRO_SP_OFF_TIMER, METRO_TIMER_OFF_LAST_MS + 4)) { g_skip_sp = 0; return; }
    const uint32_t chart = psp_read32(sp + METRO_SP_OFF_CHART);
    if (!mem_ok(chart, METRO_CHART_OFF_BPM + 4)) { g_skip_sp = 0; return; }
    uint32_t cb = psp_read32(chart + METRO_CHART_OFF_BPM);
    float bpm;
    memcpy(&bpm, &cb, sizeof bpm);
    if (!(bpm > 20.0f && bpm < 400.0f)) { g_skip_sp = 0; return; }
    if (psp_audio_skip_left(METRO_BGM_AUDIO_CHANNEL) > 0 && psp_display_vblanks() - g_skip_vb < 360) return;
    g_skip_sp = 0;
    if (psp_audio_skip_expired(METRO_BGM_AUDIO_CHANNEL)) {
        psp_log("bsplay: audio skip expired without being consumed; score clock left alone\n");
        return;
    }
    const uint32_t t = sp + METRO_SP_OFF_TIMER;
    const int played = (int)((double)psp_read32(sp + METRO_SP_OFF_TICK) * 60000.0 / ((double)bpm * 192.0)), delta = g_skip_ms - played;
    if (delta > 0) psp_write32(t + METRO_TIMER_OFF_LAST_MS, psp_read32(t + METRO_TIMER_OFF_LAST_MS) - (uint32_t)delta);
    psp_log("bsplay: BGM arrived at %d ms (vb %llu): score clock %d ms ahead (it had run %d ms)\n", g_skip_ms,
            (unsigned long long)psp_display_vblanks(), delta > 0 ? delta : 0, played);
}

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
static void sp_unmute(uint32_t sp) {
    if (unmute_wanted() && mem_ok(sp + METRO_SP_OFF_VOLUME, 4) && muted_start(psp_read32(sp + METRO_SP_OFF_VOLUME))) psp_write32(sp + METRO_SP_OFF_VOLUME, 0);
}
void METRO_REAL(METRO_FN_SP_TICK)(void);
void METRO_WRAP(METRO_FN_SP_TICK)(void) {
    static int trace = -1;              /* EMOTIONALSENSE_METRO_TRACE_BSPLAY=1: every step with a button pressed, to the log (a test aid) */
    if (trace < 0) trace = getenv("EMOTIONALSENSE_METRO_TRACE_BSPLAY") != NULL;
    skip_poll();
    strict_restore();
    if (metro_bs_green_normal) sp_unmute(psp_cpu.r[PSP_REG_A0]);   /* Round 44: nothing mutes the music with green_notes=normal (an unplayed opening included) */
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
        METRO_CAT(psp_func_, METRO_FN_BGM_VOLUME)();
        memcpy(psp_cpu.r, r, sizeof r);
        memcpy(psp_cpu.f, f, sizeof f);
    }
    psp_log("bsplay: no mute at the song start vb=%llu (%s)\n", (unsigned long long)psp_display_vblanks(),
            metro_bs_analog_skip ? "analog opening skipped" : "green notes normal");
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
static void green_fix(uint32_t ev) {      /* a green note of a playable column (3..11) becomes a tap (type 0); the analog lane's, the analog "any" note */
    if (!metro_bs_green_normal || !mem_ok(ev, 36) || psp_read8(ev + 4u) != 1u || psp_read8(ev + 5u) < 3u || psp_read8(ev + 5u) > METRO_LANE_ANALOG) return;
    if ((psp_read8(ev + 15u) | psp_read8(ev + 16u) << 8) != METRO_EVENT_TYPE_GREEN) return;
    psp_write8(ev + 15u, psp_read8(ev + 5u) == METRO_LANE_ANALOG ? METRO_EVENT_TYPE_ANALOG : 0u); psp_write8(ev + 16u, 0);
}
void METRO_REAL(METRO_FN_EVENT_NEXT)(void);
void METRO_WRAP(METRO_FN_EVENT_NEXT)(void) {
    const uint32_t chart = psp_cpu.r[PSP_REG_A0], buf = psp_cpu.r[PSP_REG_A2], iter = psp_cpu.r[PSP_REG_A3];
    const int cal = metro_calibrate_event_next(chart, buf, iter);
    if (cal >= 0) { psp_cpu.r[PSP_REG_V0] = (uint32_t)cal; return; }
    METRO_REAL(METRO_FN_EVENT_NEXT)();
    if (psp_cpu.r[PSP_REG_V0]) green_fix(buf);
}
void METRO_REAL(METRO_FN_EVENT_FETCH)(void);
void METRO_WRAP(METRO_FN_EVENT_FETCH)(void) {
    const uint32_t chart = psp_cpu.r[PSP_REG_A0], lane = psp_cpu.r[PSP_REG_A1], nth = psp_cpu.r[PSP_REG_A2],
                   tick = psp_cpu.r[PSP_REG_A3], mode = psp_cpu.r[PSP_REG_T0] & 0xFFu,
                   buf = psp_cpu.r[PSP_REG_T1], iter = psp_cpu.r[PSP_REG_T2];
    const int cal = metro_calibrate_event_fetch(
        chart, lane, psp_cpu.r[PSP_REG_A2], psp_cpu.r[PSP_REG_A3],
        psp_cpu.r[PSP_REG_T0] & 0xFFu, buf, iter);
    if (cal >= 0) { psp_cpu.r[PSP_REG_V0] = (uint32_t)cal; return; }
    METRO_REAL(METRO_FN_EVENT_FETCH)();
    if (!psp_cpu.r[PSP_REG_V0] || !mem_ok(buf, 36)) return;
    if (!is_green_analog(buf)) { green_fix(buf); return; }
    if (metro_bs_analog_skip && nth == 0 && iter) {         /* the opening is the first note of the analog lane: step on to the next, or to none */
        psp_cpu.r[PSP_REG_A0] = chart; psp_cpu.r[PSP_REG_A1] = 1; psp_cpu.r[PSP_REG_A2] = buf; psp_cpu.r[PSP_REG_A3] = iter;
        METRO_REAL(METRO_FN_EVENT_NEXT)();
        if (psp_cpu.r[PSP_REG_V0] && psp_read8(buf + 5u) != METRO_LANE_ANALOG) psp_cpu.r[PSP_REG_V0] = 0;   /* the next lane's note is none of ours */
        static int logged;
        if (!logged++) psp_log("bsplay: opening note skipped in the event fetch vb=%llu\n", (unsigned long long)psp_display_vblanks());
        green_fix(buf);
    } else if (nth != 0) green_fix(buf);      /* Round 44: the opening ("Try your ability", the first note of the lane) stays type 10: as type 5 it had no image and no voice */
}
/* ---- the song's start mutes the BGM object itself (0x00010EAC with -5000 from 0x00057714, after Judge::Reset): the same call with 0 ---- */
void METRO_REAL(METRO_FN_BGM_VOLUME)(void);
void METRO_WRAP(METRO_FN_BGM_VOLUME)(void) {
    if (muted_start(psp_cpu.r[PSP_REG_A1]) && (metro_bs_green_normal || (unmute_wanted() && psp_cpu.r[PSP_REG_RA] == METRO_RA_START_MUTE))) psp_cpu.r[PSP_REG_A1] = 0;
    METRO_REAL(METRO_FN_BGM_VOLUME)();
}
#endif
