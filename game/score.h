/* score.h -- Optional Respect 1,000,000-scale scoring + metro_scores.json persistence. */
#pragma once

#include <stdint.h>

/* 0 = original (default), 1 = respect (1,000,000 scale). Club Tour always plays original. */
extern int metro_score_respect;

/* Configure data directory for <data>/metro_scores.json persistence. */
void metro_score_set_dir(const char *dir);

/* Called once per vblank from host.c. */
void metro_score_tick(void);

/* Pure 64-bit Respect score formula: round(1,000,000 * weighted_sum / (100 * total_notes)). */
/* judgment windows: the disc's (original), our wider MAX 100% (portable3) or DJMAX Respect V's (respect). */
enum { METRO_JUDGMENT_ORIGINAL, METRO_JUDGMENT_PORTABLE3, METRO_JUDGMENT_RESPECT };
#define METRO_JUDGE_WINDOWS 11   /* 1%, 10% ... 90%, MAX 100% */
extern int metro_judgment;
int32_t metro_judge_p3_max100(int32_t max100, int32_t max90);
int metro_judge_respect_windows(float bpm, float factor, int32_t out[METRO_JUDGE_WINDOWS]);
void metro_judge_tick(void);

uint32_t metro_score_calc_weights(uint64_t weighted_sum, uint32_t total_notes);

/* Compute Respect score directly from CE-KR Judge counts[14] buckets:
 * [1]=BREAK(0), [2]=MAX 1%(1), [3]=MAX 10%(10) .. [11]=MAX 90%(90), [12]=MAX 100%(100). */
uint32_t metro_score_calc_counts(const uint32_t counts[14], uint64_t *out_sum, uint32_t *out_total);

/* Persist a Respect high score record into <data>/metro_scores.json (keeps max per key). */
int metro_score_record_update(uint32_t mode, uint32_t song, uint32_t diff, uint32_t score);

/* Query persisted Respect high score record from <data>/metro_scores.json (0 if absent). */
uint32_t metro_score_record_get(uint32_t mode, uint32_t song, uint32_t diff);

/* The record the MainGame HUD compares the live score with: unchanged when the "NEW RECORD" label may show (original scale and a
 * previous record > 0), otherwise a value no score reaches. */
uint32_t metro_newrecord_hud_record(int respect_active, uint32_t record);
