/* bsplay.h -- Black Square play options: the analog opening, the wrong-key rule and the green notes (docs/bs-play-options.md).
 * All default to the original behaviour; the Clazziquai Edition has none of these mechanics (METRO_HAS_BSPLAY stays 0). */
#pragma once

#include <stdint.h>

/* 1 = skip the opening: the first analog "Try your ability" note is neither judged nor drawn, and the music is not muted. */
extern int metro_bs_analog_skip;
/* 1 = strict: a key other than the note's own is a BREAK (as in the Japanese edition), instead of counting the note. */
extern int metro_bs_key_strict;
/* 1 = normal: green notes (the ones that mute the music until hit) become ordinary notes and mute nothing. */
extern int metro_bs_green_normal;

/* ScorePlayer::Start of a new song (av_offset.c): with the analog opening skipped, the silent lead-in is skipped (see bsplay.c). */
void metro_bsplay_on_start(uint32_t sp);
