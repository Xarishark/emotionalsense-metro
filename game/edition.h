/* Edition table selector for EmotionalSense-Metro (game/editions/<key>.h).
 * CMake passes -DMETRO_EDITION_HEADER="editions/<key>.h"; default is ce_kr. */
#pragma once

#ifndef METRO_EDITION_HEADER
#define METRO_EDITION_HEADER "editions/ce_kr.h"
#endif
#include METRO_EDITION_HEADER

#define METRO_CAT_(a, b) a##b
#define METRO_CAT(a, b)  METRO_CAT_(a, b)
#define METRO_WRAP(f)    METRO_CAT(__wrap_psp_func_, f)
#define METRO_REAL(f)    METRO_CAT(__real_psp_func_, f)

/* Host features that depend on addresses of one edition: an edition header turns each on with
 * #define METRO_HAS_<X> 1; without it the feature is compiled out (its options stay accepted and do nothing). */
#ifndef METRO_HAS_RESPECT
#define METRO_HAS_RESPECT 0        /* speed, fever, score, New Record (speed.c, fever.c, score.c) */
#endif
#ifndef METRO_HAS_FEVER
#define METRO_HAS_FEVER 0          /* Respect auto-fever: the CE's by-trigger path works; the BS's native one is unreliable (forced off) */
#endif
#ifndef METRO_HAS_BUTTONS
#define METRO_HAS_BUTTONS 0        /* glyph rules + confirm swap (buttons.c) */
#endif
#ifndef METRO_HAS_TEXFIX
#define METRO_HAS_TEXFIX 0
#endif
#ifndef METRO_HAS_TRIBUTE
#define METRO_HAS_TRIBUTE 0
#endif
#ifndef METRO_HAS_UNLOCK
#define METRO_HAS_UNLOCK 0
#endif
#ifndef METRO_HAS_TEXQUEUE
#define METRO_HAS_TEXQUEUE 0       /* needs METRO_SCENE_WORD / METRO_SCENE_MAINGAME */
#endif
#ifndef METRO_HAS_HFPS_MOTION
#define METRO_HAS_HFPS_MOTION 0    /* lane extrapolation of the high-FPS mode (the mode itself works anywhere) */
#endif
#ifndef METRO_HAS_AUDIO_OFFSET
#define METRO_HAS_AUDIO_OFFSET 0   /* needs the ScorePlayer::Start hook */
#endif
#ifndef METRO_HAS_BSPLAY
#define METRO_HAS_BSPLAY 0         /* Black Square play options: analog opening, wrong key, green notes (bsplay.c) */
#endif
#ifndef METRO_HAS_DIALOG
#define METRO_HAS_DIALOG 0         /* options box on the title scene */
#endif

/* Optional per-edition details of Respect (the CE has neither). */
#ifndef METRO_RA_FEVER_SPEED_BREAK2
#define METRO_RA_FEVER_SPEED_BREAK2 0u   /* a second Fever call site of Panel::SetSpeedIndex that restores the speed */
#endif
