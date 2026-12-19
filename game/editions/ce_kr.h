/* Guest metadata and confirmed code addresses for one edition of EmotionalSense-Metro:
 * DJMAX Portable Clazziquai Edition (Korea, En/Ja/Ko), ULKS-46190, DISC_VERSION 1.04, FW 4.05.
 *
 * Facts about the executable observed during Round 1 (docs/study.md); nothing here is game
 * content. Addresses are specific to this disc and must be verified for any other revision. */
#pragma once

#define METRO_EDITION_KEY          "ce_kr"
#define METRO_DISC_ID              "ULKS46190"
#define METRO_DISC_TITLE           "DJMAX Portable Clazziquai Edition"

/* Host features this edition supports (see edition.h). */
#define METRO_HAS_RESPECT          1
#define METRO_HAS_FEVER            1   /* auto-fever by trigger (fever.c), not the discounted native one */
#define METRO_HAS_BUTTONS          1
#define METRO_HAS_TEXFIX           1
#define METRO_HAS_TRIBUTE          1
#define METRO_HAS_UNLOCK           1
#define METRO_HAS_TEXQUEUE         1
#define METRO_HAS_HFPS_MOTION      1
#define METRO_HAS_AUDIO_OFFSET     1
#define METRO_HAS_DIALOG           1
#define METRO_CTRL_READ_BLOCKS     1   /* R71: without the movie's event flag (game over, pause, BGA over) the main loop is paced by the pad read, as on the BS (R50) */

/* Where the EBOOT keeps the 16-byte container key (.rodata, read by the container reader at 0x000E0804): read from the
 * player's own module at run time to open the Black Square's linkdata (game/linkcharts.c). */
#define METRO_LINK_KEY_ADDR        0x0012D3CCu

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

/* ---- Confirmed gameplay/scene addresses (Round 6, ULKS46190 ver 1.04) ----
 * Verified in runtime via pointer-path polling and write watches (docs/ce-gameplay-addrs.md).
 * Specific to ULKS-46190 ver 1.04; must be re-verified for any other edition or revision.
 * Recorded here for Round 7 hooks; default runtime behavior is unchanged in Round 6. */

/* Scene manager (stable globals in .data/.bss; never use fixed heap addresses) */
#define METRO_APP_PTR                  0x00134240u  /* ptr to active scene object (*cur_state) */
#define METRO_SCENE_PREV_WORD          0x00134248u  /* u32 previous scene ID */
#define METRO_SCENE_WORD               0x0013424Cu  /* u32 current scene ID (0x1E before init) */
#define METRO_SCENE_TABLE              0x00134254u  /* ptr[30] scene object table indexed by ID */
#define METRO_GAME_STATE_BASE          0x0019D060u  /* global gameplay/session state struct */
#define METRO_GAME_MODE_BYTE           0x0019D065u  /* u8 active game mode (0=2B Intro, 1=4B, 12=ClubTour) */
#define METRO_GAME_DIFF_BYTE           0x0019D066u  /* u8 active chart/difficulty byte (copied to result+0x02) */
#define METRO_GAME_PATTERN_BYTE        0x0019D067u  /* u8 active pattern/button byte (copied to result+0x03) */
#define METRO_GAME_SONG_BYTE           0x0019D069u  /* u8 active song ID byte (copied to result+0x01) */
#define METRO_STAGE_INDEX_BYTE         0x0019D06Au  /* u8 current stage index in session */
#define METRO_GAME_MODE_CLUB_TOUR      12u          /* METRO_GAME_MODE_BYTE value for Club Tour */
#define METRO_MAX_FEVER_BYTE           0x0019D074u  /* u8 peak Fever level reached in stage */
#define METRO_OPT_BASE                 0x0019D0A0u  /* global options/profile struct */
#define METRO_OPT_SPEED_BYTE           0x0019FFB0u  /* u8 selected speed index (0..10) */
#define METRO_STAGE_RESULT_BASE        0x001A1110u  /* stage result array (stride 100 bytes per stage) */

/* Confirmed scene IDs (METRO_SCENE_WORD) */
#define METRO_SCENE_BOOT               0x00u
#define METRO_SCENE_TITLE              0x03u
#define METRO_SCENE_SELECT_MUSIC       0x0Cu        /* FreeSelectMusic / Arcade song select */
#define METRO_SCENE_NETWORK            0x0Du        /* Network / AdHoc */
#define METRO_SCENE_CLUB_TOUR          0x10u        /* Club Tour map/menu */
/* The speed widgets the host redraws in Respect (speed.c): dump key and the region (x0, y0, x1, y1, PSP pixels) a draw must lie in.
 * Bar strip (L - box - R), the box frame sprite, the digits inside it (selection); the "SPEED x" digits of the play. */
#define METRO_SPEEDUI_BAR_KEY    0xb68b249335656c16ull
#define METRO_SPEEDUI_BAR_RECT   300, 0, 480, 60
#define METRO_SPEEDUI_FRAME_KEY  0x10f557f2a28b4107ull
#define METRO_SPEEDUI_FRAME_RECT 330, 0, 480, 60
#define METRO_SPEEDUI_SELDIG_KEY 0x49399157c3d80d37ull
#define METRO_SPEEDUI_SELDIG_RECT 340, 8, 440, 36
#define METRO_SPEEDUI_HUDDIG_KEY 0x2a4ae07ac401adeaull
#define METRO_SPEEDUI_HUDDIG_RECT 300, 24, 900, 60
/* the pause slider reuses the frame and digit sprites: its box at the left of the menu (CE 124,133 / BS 125,123), digits 137..173 x 140..152 (BS 138..174 x 130..142) */
#define METRO_SPEEDUI_PAUSE_FRAME_RECT 100, 110, 220, 190
#define METRO_SPEEDUI_PAUSE_DIG_RECT 120, 120, 200, 170
#define METRO_SPEEDUI_PAUSE_RGB  0xEAEAEA  /* colour of the digits in the pause slider's box */
#define METRO_PAUSE_SLIDER_VAL   0xB4u  /* the slider widget's value (game index 0..10), at the widget's +0xB4 */
#define METRO_SCENE_MAINGAME           0x19u        /* 25: active gameplay (MainGame) */

/* The title scene (METRO_SCENE_TITLE) draws two things with one object: the logo with the CLUB TOUR / ARCADE carousel and
 * "PRESS START BUTTON" (the title proper), and, after START, the mode list of the chosen game (cancel there goes back to the
 * title). Measured in Round 23 (docs/options-dialog.md): the object's vtable is 0x00137124 and the byte at +0xB7 is 1 on the
 * title proper, 0 in the mode list. */
#define METRO_TITLE_CLASS              0x00137124u
#define METRO_TITLE_FLAG_OFF           0x000000B7u
/* the title carousel's selected entry (3 CLUB TOUR ... 21 in steps of 3): Link Disc opens the Black Square's Link Disc */
#define METRO_TITLE_ITEM_OFF           0x000000B0u
#define METRO_TITLE_ITEM_LINK          18u

/* MainGame sub-object offsets from *METRO_APP_PTR (valid only when METRO_SCENE_WORD == METRO_SCENE_MAINGAME) */
#define METRO_MG_OFF_BPM_BASE          0x0000009Cu  /* f32 song base BPM */
#define METRO_MG_OFF_BPM_CUR           0x00030D1Cu  /* f32 current BPM (ScorePlayer) */
#define METRO_MG_OFF_SP_STATE          0x00030D28u  /* u32 ScorePlayer state: 0=init/stop, 1=playing, 2=paused */

/* Panel sub-object (*METRO_APP_PTR + METRO_MG_OFF_PANEL) */
#define METRO_MG_OFF_PANEL             0x00030D3Cu
#define METRO_PANEL_OFF_BASE_SCALE     0x00001A28u  /* f32 base speed scale (6696) */
#define METRO_PANEL_OFF_CUR_TICK       0x00001A24u  /* u32 visual tick read by Panel::Render (6692) */
#define METRO_PANEL_OFF_CUR_SPEED      0x00001A30u  /* f32[11] current lane speeds (6704 -> MG+0x3276C) */
#define METRO_PANEL_OFF_TGT_SPEED      0x00001A5Cu  /* f32[11] target lane speeds (6748 -> MG+0x32798) */
#define METRO_PANEL_OFF_SPEED_IDX      0x00001A88u  /* u32 active speed index 0..10 (6792 -> MG+0x327C4) */
#define METRO_PANEL_OFF_PATTERN        0x00001B1Cu  /* u32 active pattern: 0=2B, 1=4B, 2=5B, 3=6B, 4=4BFX, 5=6BFX */
#define METRO_PANEL_OFF_LANES          0x00001B20u  /* u32 lane count of the active pattern */
#define METRO_PANEL_OFF_SPEED_IDX_U8   0x00001B38u  /* u8 shadow speed index (6968 -> MG+0x32874) */

/* Judge sub-object (*METRO_APP_PTR + METRO_MG_OFF_JUDGE) */
#define METRO_MG_OFF_JUDGE             0x000343ACu
#define METRO_JUDGE_OFF_WINDOW_MULT    0x000001B8u  /* f32 difficulty factor the windows are multiplied by */
#define METRO_JUDGE_OFF_MAX_COMBO      0x0000010Cu  /* u32 max combo (268 -> MG+0x344B8) */
#define METRO_JUDGE_OFF_COMBO          0x00000110u  /* u32 current combo (272 -> MG+0x344BC) */
#define METRO_JUDGE_OFF_SCORE          0x0000011Cu  /* u32 current score (284 -> MG+0x344C8) */
#define METRO_JUDGE_OFF_HP             0x00000120u  /* f32 current HP/life (+0x124 is max_hp = 100.0f) */
#define METRO_JUDGE_OFF_COUNTS         0x00000128u  /* u32[14] judge buckets (296 -> MG+0x344D4):
                                                     * [1]=BREAK, [2]=MAX1%, [3]=MAX10%..[11]=MAX90%, [12]=MAX100% */

/* Fever sub-object (*METRO_APP_PTR + METRO_MG_OFF_FEVER) */
#define METRO_MG_OFF_FEVER             0x00034824u
#define METRO_FEVER_OFF_ACTIVE         0x00000014u  /* u8 1 while Fever is running (20 -> MG+0x34838) */
#define METRO_FEVER_OFF_READY          0x00000015u  /* u8 1 when gauge full waiting trigger (21 -> MG+0x34839) */
#define METRO_FEVER_OFF_NO_SPEEDUP     0x00000016u  /* u8 0 allows +1 speed step at level>=3 (22 -> MG+0x3483A) */
#define METRO_FEVER_OFF_SPEED_BOOSTED  0x00000017u  /* u8 1 when Fever applied +1 speed step (23 -> MG+0x3483B) */
#define METRO_FEVER_OFF_GAUGE_CUR      0x00000028u  /* u16 current gauge points (40 -> MG+0x3484C) */
#define METRO_FEVER_OFF_GAUGE_MAX      0x0000002Cu  /* u16 target gauge points (44 -> MG+0x34850) */
#define METRO_FEVER_OFF_SAVED_SPD_IDX  0x00000034u  /* u8 speed index saved before Fever speedup (52 -> MG+0x34858) */
#define METRO_FEVER_OFF_LEVEL          0x00000040u  /* u8 Fever level: 0=off, 1=x2, 2=x3, 3=x4, 4=x5 (64 -> MG+0x34864) */
#define METRO_FEVER_OFF_LEVEL_ACC      0x00000041u  /* u8 accumulated Fever level (65 -> MG+0x34865) */
#define METRO_FEVER_OFF_MULTIPLIER     0x00000042u  /* u8 score/combo multiplier (66 -> MG+0x34866) */
#define METRO_FEVER_OFF_DISABLED       0x00000165u  /* u8 1 when Fever is disabled (357 -> MG+0x34989) */
#define METRO_FEVER_OFF_AUTO           0x00000166u  /* u8 1 for native Auto Fever (358 -> MG+0x3498A) */
#define METRO_FEVER_OFF_TYPE2_HOLD     0x00000167u  /* u8 1 for hold-charge Fever Type 2 (359 -> MG+0x3498B) */
#define METRO_FEVER_OFF_CHARGE_F32     0x0000016Cu  /* f32 hold-charge gauge 0.0..1.0 (364 -> MG+0x34990) */

/* Stage result entry offsets (from METRO_STAGE_RESULT_BASE + stage * 100) */
#define METRO_RESULT_STRIDE            100u
#define METRO_RESULT_OFF_RANK          0x00u        /* u8 rank/grade */
#define METRO_RESULT_OFF_MAX100        0x04u        /* u32 MAX 100% count */
#define METRO_RESULT_OFF_BREAK         0x08u        /* u32 BREAK count */
#define METRO_RESULT_OFF_MAX_COMBO     0x0Cu        /* u32 max combo */
#define METRO_RESULT_OFF_ACCURACY      0x10u        /* f32 accuracy (0.0..100.0) */
#define METRO_RESULT_OFF_SCORE         0x14u        /* u32 final score (7 digits on Result screen) */
#define METRO_RESULT_OFF_COUNTS        0x28u        /* u32[13] copied judge buckets [0..12] */
#define METRO_RESULT_OFF_TOTAL_NOTES   0x5Cu        /* u32 total judged notes */
#define METRO_RESULT_OFF_MAX_FEVER     0x60u        /* u8 max Fever reached */

/* Confirmed gameplay & archive function addresses (ULKS46190 ver 1.04) */
#define METRO_ADDR_SCENE_CHANGE        0x00017C1Cu  /* scene machine transition */
#define METRO_ADDR_SCENE_REGISTER      0x0001821Cu  /* registers scene ptr into METRO_SCENE_TABLE */
#define METRO_ADDR_SPEED_DOWN          0x00051FE8u  /* L button: speed index -1 (wraps 1->0->10) */
#define METRO_ADDR_SPEED_UP            0x00052074u  /* R button: speed index +1 (wraps 10->0->1) */
#define METRO_ADDR_PANEL_GET_SPD_IDX   0x00052100u  /* Panel::GetSpeedIndex() */
#define METRO_ADDR_PANEL_SET_SPD_IDX   0x00052108u  /* Panel::SetSpeedIndex(idx) -> calls 0x0005226C */
#define METRO_ADDR_PANEL_SET_SPEED     0x00052128u  /* Panel::SetSpeed(idx, ?, lane) (switch via 0x00121F00) */
#define METRO_ADDR_FEVER_INPUT         0x0004304Cu  /* MainGame Fever button handler */
#define METRO_ADDR_FEVER_UPDATE        0x0004C710u  /* Fever::Update dispatcher (disabled/type2/auto/normal) */
#define METRO_ADDR_FEVER_AUTO_TICK     0x0004C89Cu  /* Fever native Auto Fever tick */
#define METRO_ADDR_FEVER_TRIGGER       0x0004BAA8u  /* Fever trigger entry (dispatches to 0x0004D264/0x0004BAE4) */
#define METRO_ADDR_FEVER_ACTIVATE_T1   0x0004D264u  /* Fever Type 1 activate (+1 speed step when level>=3) */
#define METRO_ADDR_FEVER_ACTIVATE_T2   0x0004CF8Cu  /* Fever Type 2 activate (+1 speed step at max charge) */
#define METRO_ADDR_FEVER_END           0x0004CBB4u  /* Fever end/reset (restores saved speed index) */
#define METRO_ADDR_FEVER_BREAK         0x0004D99Cu  /* Fever break/decay (restores saved speed index) */
#define METRO_ADDR_JUDGE_GET_SCORE     0x0004E868u  /* Judge::GetScore() */
#define METRO_ADDR_JUDGE_ADD_SCORE     0x0004E870u  /* Judge::AddScore(delta) */
#define METRO_ADDR_JUDGE_GET_COUNT     0x0004E880u  /* Judge::GetJudgeCount(bucket) */
#define METRO_ADDR_JUDGE_GET_COMBO     0x0004FEBCu  /* Judge::GetCombo() */
#define METRO_ADDR_JUDGE_GET_MAX_COMBO 0x0004FEC4u  /* Judge::GetMaxCombo() */
#define METRO_ADDR_JUDGE_CALC_RESULT   0x00050890u  /* Judge::CalcResult (accuracy + copy to stage result) */
#define METRO_ADDR_RESULT_DRAW_NUM     0x00062B9Cu  /* Result screen numeric sprite formatter */
#define METRO_ADDR_RESULT_RENDER       0x00063ED4u  /* Result screen main stats/score renderer */
#define METRO_ADDR_PROFILE_GET_SCORE   0x000BA280u  /* Song record score getter (used in select & result) */
#define METRO_ADDR_HUD_SET_RECORD      0x000606E8u  /* MainGame HUD: stores the song record (a1) at obj+24/+28; the "NEW RECORD" label shows once the live score passes it */
#define METRO_ADDR_RIJNDAEL_DECRYPT    0x000E31B0u  /* .TPA/.TPK Rijndael buffer decrypt */
#define METRO_ADDR_RIJNDAEL_KEY_SETUP  0x000E3464u  /* .TPA/.TPK Rijndael key schedule */

/* ScorePlayer timer (delta-driven, stepped by a 1 ms thread at 0x0005EE88): ScorePlayer + 8 is the timer object,
 * +16 f32 ms left until the next tick, +20 u32 last clock ms. ScorePlayer::Start(sp, tick) at 0x0005D818 resets both.
 * The BGM is not started by the score (ATRAC pump 0x0000FF10..0x00010070, MainGame 0x00044AAC), so only the timer is
 * shifted (docs/timing-ce.md). */
#define METRO_SP_OFF_STARTED           9600u        /* u32 ScorePlayer: 1 once Start ran */
#define METRO_SP_OFF_TIMER             8u
#define METRO_TIMER_OFF_LEFT           16u
#define METRO_TIMER_OFF_LAST_MS        20u

/* Supersonic tribute (docs/tribute.md; Round 20, measured on ULKS-46190 1.04).
 * MainGame (*0x00134240) + 0x2E7A8 is the ScorePlayer; its chart object is *(sp+0): u32 event count at +140, events from
 * +77740, 36 bytes each (u32 tick, u8 kind at +4 (1 = note/track event), u8 lane/track code at +5). Lane codes 3..8 are
 * the note lanes (5B: 3..7); their count equals the judged total of the chart (536 in Supersonic 5B NM).
 * Panel (MG + 0x30D3C) has a native fade of its own: +0x3664 u8 = fade in (alpha counts up), +0x3665 u8 = fade out
 * (alpha counts down 5/frame, flag clears at 0), +0x3668 u32 alpha 0..255. A chart event (type 0xF1 at 0x0005EAF4)
 * starts the fade out with: flag = 1, alpha = 255 (Closer does it ~9 s before its end).
 * The end of a stage: MainGame's update calls ScorePlayer::IsFinished (0x0005DF78) and then EndStage (0x00041904), which
 * calls 0x00042AC8(MG, 0x1E, next scene): next scene (0x00134244) = Result 0x1A and the scene manager's request byte
 * (0x001342CC = 1). The scene manager step (0x00017FD4, once per frame) then ramps a black overlay (alpha 0x001342D0, +10 per
 * frame) and, at 255, changes the scene. The BGA video is torn down by EndStage, so the screen is black. Holding the scene
 * manager below 255 holds the Result scene with everything else (judge, score, records) already done. */
#define METRO_TRIBUTE_SONG_ID          28u          /* Supersonic (5B only on this disc) in METRO_GAME_SONG_BYTE */
#define METRO_MG_OFF_SP                0x0002E7A8u  /* ScorePlayer inside MainGame */
#define METRO_SP_OFF_CHART             0u           /* ScorePlayer + 0 -> chart */
#define METRO_SP_OFF_TICK              9580u        /* u32 ScorePlayer tick counter (192 per beat) */
#define METRO_CHART_OFF_COUNT          140u
#define METRO_CHART_OFF_BPM            0x84u
#define METRO_CHART_OFF_NOTES          4958u
#define METRO_CHART_OFF_EVENTS         77740u
#define METRO_CALIB_SONG_ID            1u           /* unlocked song ID used as host shell for native calibration MainGame */
/* Supersonic only, 156 BPM fixed: last chart note at tick 50973 (102.1 s); tick 51168 = 102.5 s, the fade ends ~103.35 s. */
#define METRO_TRIBUTE_FADE_TICK        51168u
#define METRO_PANEL_OFF_FADE_OUT       0x00003665u
#define METRO_PANEL_OFF_FADE_ALPHA     0x00003668u
#define METRO_SCENE_NEXT_WORD          0x00134244u  /* u32 scene to change to (0x1E = none) */
#define METRO_SCENE_REQUEST_BYTE       0x001342CCu  /* u8 1 once a scene change was requested */
#define METRO_SCENE_FADE_ALPHA         0x001342D0u  /* u32 black overlay 0..255 of the scene change */
#define METRO_SCENE_RESULT             0x1Au
#define METRO_SCENE_TOTAL_RESULT       0x1Bu        /* Arcade final result / Game Over screen */

/* ---- Linker --wrap targets (read by game/CMakeLists.txt via METRO_FN_* regex) ---- */
#define METRO_FN_SPEED_DOWN            00051FE8
#define METRO_FN_SPEED_UP              00052074
#define METRO_FN_PANEL_SET_SPD_IDX     00052108
#define METRO_FN_FEVER_TICK            0004C774     /* Fever::Tick(fever, dt): per-frame; the Auto Fever without the discount fires the manual trigger here */
#define METRO_CALL_FEVER_TRIGGER       0004BAA8     /* Fever trigger entry: with Fever+0x166 == 0 it takes the manual path 0x0004D264 (up to x5) */
#define METRO_FN_SELECT_SPEED_STEP     000B18D0     /* (obj, dir): the selection's L (dir != 0) and R (dir == 0) step of the speed byte */
#define METRO_FN_PAUSE_SLIDER_UPDATE   0005927C     /* (widget): the pause slider's per-frame update; it calls the L/R step (CE 0x59864, BS 0x718A4) inside its own file */
#define METRO_FN_JUDGE_CALC_RESULT     00050890
#define METRO_FN_RESULT_RENDER         00063ED4
#define METRO_FN_SCORE_START           0005D818
#define METRO_FN_SCENE_STEP            00017FD4
#define METRO_FN_HUD_SET_RECORD        000606E8
#define METRO_FN_MEMSET                000FA700     /* guest memset(dst, val, n), hot in the load copies */
#define METRO_FN_LZO_DECOMPRESS        000E8048     /* guest lzo1x decompress: same stream as lk_lzo1x_decompress */
#define METRO_FN_PANEL_RENDER          000527C0     /* Panel::Render(panel): cross-TU from metro_funcs_036.c */
#define METRO_FN_EVENT_FETCH           0005A9BC     /* Chart::EventFetch (BS 00075580, cross-TU) */
#define METRO_FN_EVENT_NEXT            0005ABD8     /* Chart::EventNext  (BS 00075764, cross-TU) */

/* Return addresses inside Fever (metro_funcs_043.c) calling Panel::SetSpeedIndex (0x00052108) */
#define METRO_RA_FEVER_SPEED_END       0x0004CC1Cu  /* Fever::End restores saved speed index */
#define METRO_RA_FEVER_SPEED_UP_T2     0x0004D08Cu  /* Fever Type 2 activate (+1 speed step) */
#define METRO_RA_FEVER_SPEED_UP_T1     0x0004D36Cu  /* Fever Type 1 activate (+1 speed step at level>=3) */
#define METRO_RA_FEVER_SPEED_BREAK     0x0004DBA4u  /* Fever::Break restores saved speed index */

/* ---- Profile unlock tables (inside METRO_OPT_BASE, loaded from SD.BIN) ----
 * Song/mode/chart entries: 50 songs * 6 modes * 3 diffs = 900 entries, stride 10 bytes.
 * First u16 is XOR'd with 0x5F67: bits 0..1 == 0 means locked; 1 or 2 means unlocked.
 * Upper 14 bits hold play count / clear state; never overwrite non-zero state or +2..+9. */
#define METRO_UNLOCK_SONGS_BASE        0x0019D0A1u
#define METRO_UNLOCK_SONGS_COUNT       900u
#define METRO_UNLOCK_SONGS_STRIDE      10u
#define METRO_UNLOCK_SONG_XOR          0x5F67u

/* Item unlock tables: stride 8 bytes each; first u32 == 1 means locked, 0 means unlocked. */
#define METRO_UNLOCK_ITEM_STRIDE       8u
#define METRO_UNLOCK_GEARS_BASE        0x0019F604u
#define METRO_UNLOCK_GEARS_COUNT       6u
#define METRO_UNLOCK_NOTES_BASE        0x0019F634u
#define METRO_UNLOCK_NOTES_COUNT       6u
#define METRO_UNLOCK_CHARS_BASE        0x0019F664u
#define METRO_UNLOCK_CHARS_COUNT       30u
#define METRO_UNLOCK_MOVIES_BASE       0x0019F754u
#define METRO_UNLOCK_MOVIES_COUNT      5u
#define METRO_UNLOCK_IMAGES_BASE       0x0019F77Cu
#define METRO_UNLOCK_IMAGES_COUNT      100u
#define METRO_UNLOCK_OST1_BASE         0x0019FA9Cu
#define METRO_UNLOCK_OST1_COUNT        22u
#define METRO_UNLOCK_OST2_BASE         0x0019FB4Cu
#define METRO_UNLOCK_OST2_COUNT        22u
#define METRO_UNLOCK_OST3_BASE         0x0019FBFCu
#define METRO_UNLOCK_OST3_COUNT        14u
#define METRO_UNLOCK_EFFECTORS_BASE    0x0019FC74u
#define METRO_UNLOCK_EFFECTORS_COUNT   22u

#define METRO_GLYPH_RULES_INC          "editions/ce_kr_glyphs.inc"

/* High-FPS lane extrapolation constants (measured in 2 songs @ 1x/2x, 480x272) */
#define METRO_LANE_K                   48.0f        /* pixels per beat at speed 1.0x */
#define METRO_LANE_LINE_Y              199.0f       /* judgment line Y in 480x272 */
