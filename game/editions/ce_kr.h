/* Guest metadata and confirmed code addresses for one edition of EmotionalSense-Metro:
 * DJMAX Portable Clazziquai Edition (Korea, En/Ja/Ko), ULKS-46190, DISC_VERSION 1.04, FW 4.05.
 *
 * Facts about the executable observed during Round 1 (docs/study.md); nothing here is game
 * content. Addresses are specific to this disc and must be verified for any other revision. */
#pragma once

#define METRO_EDITION_KEY          "ce_kr"
#define METRO_DISC_ID              "ULKS46190"
#define METRO_DISC_TITLE           "DJMAX Portable Clazziquai Edition"

/* Korean release confirms with Circle in menus (0 = circle, 1 = cross). */
#define METRO_NATIVE_CONFIRM_CROSS 0

/* psp_ctors_find produces a false positive on a vtable/pointer table at 0x00136240 (10 entries),
 * which triggers a dispatch miss before module_start. Skip automatic ctor execution for CE-KR. */
#define METRO_SKIP_CTORS           1

/* ---- Confirmed code addresses (Round 1, ULKS46190 ver 1.04) ----
 * Not wrapped in Round 2 (bring-up only); recorded here for tracing and later rounds. */
#define METRO_ADDR_ANTICOPY        0x000DAE30u  /* UMD anti-copy entry ("vne1;" / ioctl 0x01F100A6, 0x01F30003) */
#define METRO_ADDR_ANTICOPY_INNER  0x000DAF4Cu  /* UMD anti-copy check worker */
#define METRO_ADDR_UMD_CHECK_LOG   0x000F8D7Cu  /* libc sprintf formatter also used by anti-copy log */

/* ---- Optional gameplay/scene addresses (not yet mapped in Round 2; 0 = disabled) ---- */
#define METRO_APP_PTR              0u
#define METRO_SCENE_WORD           0u
