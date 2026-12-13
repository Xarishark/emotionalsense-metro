/* Guest metadata and confirmed code addresses for one edition of EmotionalSense-Metro:
 * DJMAX Portable Black Square (Korea, En/Ja/Ko), ULKS-46189, DISC_VERSION 1.13, FW 5.01.
 *
 * Round 30 (bring-up, docs/bringup-bs.md); nothing here is game content. Addresses are specific to this disc. No
 * METRO_HAS_<feature>: the CE-only host features (Respect, buttons, tribute, ...) are compiled out. */
#pragma once

#define METRO_EDITION_KEY          "bs_kr"
#define METRO_DISC_ID              "ULKS46189"
#define METRO_DISC_TITLE           "DJMAX Portable Black Square"

/* Korean release confirms with Circle in menus, as the CE (the menu footers read "X cancel / O confirm"). */
/* Host features this edition supports (see edition.h); each is turned on once measured on this disc (Round 33). */
#define METRO_HAS_DIALOG           1
#define METRO_HAS_AUDIO_OFFSET     1
#define METRO_HAS_UNLOCK           1

#define METRO_NATIVE_CONFIRM_CROSS 0

/* psp_ctors_find finds 10 "ctors" that are text in .rodata (0x00138AD0.. disassembles as ASCII "dic"/"tion"): running them hits
 * unimplemented VFPU "instructions" before module_start. Skipped as in the CE (whose false positive is elsewhere). */
#define METRO_SKIP_CTORS           1

/* ---- Scene machine (mapped from the CE by signature matching, scripts/study/s3_match.py; APP_PTR and SCENE_WORD verified at run
 * time with EMOTIONALSENSE_METRO_TRACE_SCENE=1, the other three only mapped; docs/bringup-bs.md) ---- */
#define METRO_APP_PTR              0x001403D8u  /* ptr to the active scene object (CE 0x00134240) */
#define METRO_SCENE_NEXT_WORD      0x001403DCu  /* CE 0x00134244 */
#define METRO_SCENE_PREV_WORD      0x001403E0u  /* CE 0x00134248 */
#define METRO_SCENE_WORD           0x001403E4u  /* u32 current scene ID (CE 0x0013424C) */
#define METRO_SCENE_TABLE          0x001403ECu  /* CE 0x00134254 */

/* Scene IDs (METRO_SCENE_WORD), the same numbering as the CE; measured with EMOTIONALSENSE_METRO_TRACE_SCENE=1. */
#define METRO_SCENE_BOOT           0x00u        /* the opening (movie/1.pmf, 125 s, skipped with START at vblank 120 in the routes) */
#define METRO_SCENE_TITLE          0x03u        /* title carousel (CLUB TOUR | BS) and, after START, the mode list (4B ...) */
#define METRO_SCENE_SELECT_MUSIC   0x0Cu
#define METRO_SCENE_MAINGAME       0x19u        /* active gameplay */
#define METRO_SCENE_RESULT         0x1Au        /* Result screen (26): reached at the end of a song */

/* The title scene object (vtable 0x00143B1C) has a byte that is 1 on the title proper and 0 in the mode list after START
 * (cancel there goes back to the title): the same device as the CE's METRO_TITLE_CLASS / METRO_TITLE_FLAG_OFF (+0xB7).
 * Measured with EMOTIONALSENSE_METRO_TRACE_SCENE=2: 1 at vblank 136..442, 0 after START (440), 1 again after CROSS (520). */
#define METRO_TITLE_CLASS          0x00143B1Cu
#define METRO_TITLE_FLAG_OFF       0x000000EFu

/* ---- ScorePlayer (Round 33): same class as the CE, fields after +0x2570 moved by 4 bytes. MainGame + 0x2E7B8 is the ScorePlayer
 * (the `lui 3 / addiu -0x1848` the four ScorePlayer::Start callers pass); its tick counter (+0x256C) and timer object (+8: f32
 * ms left at +16, last clock ms at +20) are those of the CE (the timer thread 0x000782D8 is byte-identical to the CE's 0x0005EE88). */
#define METRO_MG_OFF_SP                0x0002E7B8u
#define METRO_SP_OFF_TICK              9580u
#define METRO_SP_OFF_STARTED           9604u        /* CE 9600 */
#define METRO_SP_OFF_TIMER             8u
#define METRO_TIMER_OFF_LEFT           16u
#define METRO_TIMER_OFF_LAST_MS        20u
#define METRO_FN_SCORE_START           000770FC     /* ScorePlayer::Start (CE 0x0005D818) */

/* ---- Profile unlock tables (Round 33; the profile struct is METRO_OPT_BASE = 0x001A9BC0, CE 0x0019D0A0, filled from SD.BIN) ----
 * Songs: same encoding as the CE (u16 ^ 0x5F67, bits 0..1 == 0 locked), same strides (song 180 = 6 modes * 3 charts * 10; the accessor
 * 0x000225F0 is byte-identical to the CE's 0x000BA8A4), but 51 songs (918 entries) instead of 50, and the first mode slot is unused:
 * the entry that is always unlocked is song 1, mode 1, chart 0 (song 0 mode 0 is locked in a new profile). */
#define METRO_UNLOCK_SONGS_BASE        0x001A9BC1u
#define METRO_UNLOCK_SONGS_COUNT       918u
#define METRO_UNLOCK_SONGS_STRIDE      10u
#define METRO_UNLOCK_SONG_XOR          0x5F67u
#define METRO_UNLOCK_PROBE_OFF         210u         /* song 1 * 180 + mode 1 * 30 */
/* Items: 8-byte entries, first u32 == 1 locked, as the CE, in one contiguous run from the gears (0x001AC1D8, CE + 0x2564 = +0x2618 here) of
 * 261 entries; the run was measured in a new profile (gears 6, notes 6, then a run that ends where the OST tables start, OST 23 + 23 + 16,
 * effectors from entry 207). Only the boundaries of gears/notes/OST/effectors follow the CE pattern; characters, movies and images are one
 * run of 133 entries here (CE: 30 + 5 + 100) whose internal split was not measured, so movies/images are 0. */
#define METRO_UNLOCK_ITEM_STRIDE       8u
#define METRO_UNLOCK_GEARS_BASE        0x001AC1D8u
#define METRO_UNLOCK_GEARS_COUNT       6u
#define METRO_UNLOCK_NOTES_BASE        0x001AC208u
#define METRO_UNLOCK_NOTES_COUNT       6u
#define METRO_UNLOCK_CHARS_BASE        0x001AC238u
#define METRO_UNLOCK_CHARS_COUNT       133u
#define METRO_UNLOCK_MOVIES_BASE       0x001AC238u
#define METRO_UNLOCK_MOVIES_COUNT      0u
#define METRO_UNLOCK_IMAGES_BASE       0x001AC238u
#define METRO_UNLOCK_IMAGES_COUNT      0u
#define METRO_UNLOCK_OST1_BASE         0x001AC660u
#define METRO_UNLOCK_OST1_COUNT        23u
#define METRO_UNLOCK_OST2_BASE         0x001AC718u
#define METRO_UNLOCK_OST2_COUNT        23u
#define METRO_UNLOCK_OST3_BASE         0x001AC7D0u
#define METRO_UNLOCK_OST3_COUNT        16u
#define METRO_UNLOCK_EFFECTORS_BASE    0x001AC850u
#define METRO_UNLOCK_EFFECTORS_COUNT   54u
