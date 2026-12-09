/* fever.h -- Optional Respect Auto Fever (auto-trigger + no lane speedup at high Fever). */
#pragma once

#include <stdint.h>

/* 0 = original (default), 1 = respect (Auto Fever + no speedup). Club Tour always original. */
extern int metro_fever_respect;

/* Called once per vblank from host.c. */
void metro_fever_tick(void);

/* Returns 1 if ra is a Fever speed-change call that must be blocked in Fever Respect mode. */
int metro_fever_should_block_speedup(uint32_t ra);
