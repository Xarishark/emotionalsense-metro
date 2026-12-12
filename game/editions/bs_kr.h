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
