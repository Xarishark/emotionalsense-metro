/* Guest metadata and confirmed code addresses for one edition of EmotionalSense-Metro:
 * DJMAX Portable Black Square (Korea, En/Ja/Ko), ULKS-46189, DISC_VERSION 1.13, FW 5.01.
 *
 * Round 30 (bring-up, docs/bringup-bs.md); nothing here is game content. Addresses are specific to this disc. No
 * METRO_HAS_<feature>: the CE-only host features (Respect, buttons, tribute, ...) are compiled out. */
#pragma once

#define METRO_EDITION_KEY          "bs_kr"
#define METRO_CTRL_READ_BLOCKS     1   /* R50: the BS main loop is paced by sceCtrlReadBufferPositive once the BGA has ended */
#define METRO_DISC_ID              "ULKS46189"
#define METRO_DISC_TITLE           "DJMAX Portable Black Square"

/* Korean release confirms with Circle in menus, as the CE (the menu footers read "X cancel / O confirm"). */
/* Host features this edition supports (see edition.h); each is turned on once measured on this disc (Round 33). */
#define METRO_HAS_DIALOG           1
#define METRO_HAS_AUDIO_OFFSET     1
#define METRO_HAS_UNLOCK           1
#define METRO_HAS_RESPECT          1
/* The title carousel's selected entry, at *METRO_APP_PTR + OFF: 17, 20, ... 35 in steps of 3 (step 0x0002D448; 17 CLUB TOUR) */
#define METRO_TITLE_ITEM_OFF    0x000000E8u
#define METRO_TITLE_ITEM_LINK   32u
#define METRO_LINK_SCENE_CHOOSE 7u            /* Link Disc menus: "Choose Link UMD" */
#define METRO_LINK_SCENE_INSERT 5u            /* "insert the disc", install, "disc verified" */
#define METRO_LINK_SCENE_TITLE  6u            /* the Link Disc title */
#define METRO_LINK_WAIT_BS_RA 0x000C89E8u   /* "Change UMD to BLACK SQUARE", leaving the Link Disc by the game's own exit */
#define METRO_LINK_WAIT_CE_RA 0x000CBC74u   /* the Link Disc screen that waits for the Clazziquai UMD (sceUmdGetDriveStat) */
#define METRO_HAS_FEVER            1   /* auto-fever by trigger (fever.c, R71). Fever needs a select-screen EFFECTOR (0x1ACDF4): 0 off, 1 x5, 2 auto x5, 3 x7 hold */
#define METRO_HAS_TRIBUTE          1
#define METRO_HAS_HFPS_MOTION      1
#define METRO_HAS_BUTTONS          1
#define METRO_HAS_TEXQUEUE         1
#define METRO_HAS_BSPLAY           1

#define METRO_NATIVE_CONFIRM_CROSS 0

#define METRO_GLYPH_RULES_INC          "editions/bs_kr_glyphs.inc"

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
#define METRO_SCENE_TOTAL_RESULT   0x1Bu        /* Arcade final result / Game Over screen */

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
/* Items: 8-byte entries, first u32 == 1 locked (0 unlocked), as the CE. Bases and counts from the user's CWCheat list for ULKS-46189
 * (2026-12-13; CWCheat addresses are 0x08800000-relative, ours 0x4000 lower): gears 0x1B01E0 x6, notes 0x1B0210 x6, player icons
 * 0x1B0240 x29, movies 0x1B0328 x3, images 0x1B0340 x100, OST 0x1B0660 x23 / 0x1B0718 x23 / 0x1B07D0 x16, effectors 0x1B0860 x20.
 * (Round 33 had one run from 0x1AC1D8, one entry early, and 54 effectors from 0x1AC850.) The cheat writes 0 unconditionally; we only
 * turn a 1 into 0. Songs: the cheat writes 916 entries from 0x1ADBC1 (low byte 0x65 = unlocked); we keep 918 (51 songs * 18). */
#define METRO_UNLOCK_ITEM_STRIDE       8u
#define METRO_UNLOCK_GEARS_BASE        0x001AC1E0u
#define METRO_UNLOCK_GEARS_COUNT       6u
#define METRO_UNLOCK_NOTES_BASE        0x001AC210u
#define METRO_UNLOCK_NOTES_COUNT       6u
#define METRO_UNLOCK_CHARS_BASE        0x001AC240u
#define METRO_UNLOCK_CHARS_COUNT       29u
#define METRO_UNLOCK_MOVIES_BASE       0x001AC328u
#define METRO_UNLOCK_MOVIES_COUNT      3u
#define METRO_UNLOCK_IMAGES_BASE       0x001AC340u
#define METRO_UNLOCK_IMAGES_COUNT      100u
#define METRO_UNLOCK_OST1_BASE         0x001AC660u
#define METRO_UNLOCK_OST1_COUNT        23u
#define METRO_UNLOCK_OST2_BASE         0x001AC718u
#define METRO_UNLOCK_OST2_COUNT        23u
#define METRO_UNLOCK_OST3_BASE         0x001AC7D0u
#define METRO_UNLOCK_OST3_COUNT        16u
#define METRO_UNLOCK_EFFECTORS_BASE    0x001AC860u
#define METRO_UNLOCK_EFFECTORS_COUNT   20u

/* ---- Respect (Round 33): speed, Fever, score, New Record. Every value was found by pairing the CE code with the BS code (cmp of the
 * functions, the callers' constants) and confirmed in a running 4B song (memory dumps of MainGame at 0x080036A8, TRACE_RESPECT). The
 * CE name is in brackets where it differs. Fields not listed keep the CE value because the BS code that reads them is identical. ---- */
#define METRO_GAME_STATE_BASE          0x001A9B80u  /* CE 0x0019D060; the bytes below keep the CE offsets (+5 mode, +6 chart, +7 pattern, +9 song, +0xA stage) */
#define METRO_GAME_MODE_BYTE           0x001A9B85u
#define METRO_GAME_DIFF_BYTE           0x001A9B86u
#define METRO_GAME_PATTERN_BYTE        0x001A9B87u
#define METRO_GAME_SONG_BYTE           0x001A9B89u
#define METRO_STAGE_INDEX_BYTE         0x001A9B8Au
#define METRO_GAME_MODE_CLUB_TOUR      12u          /* as the CE; the BS Club Tour was not walked */
#define METRO_SCENE_CLUB_TOUR          0x10u        /* as the CE; not measured on the BS */
#define METRO_MAX_FEVER_BYTE           0x001A9B94u
#define METRO_OPT_BASE                 0x001A9BC0u
#define METRO_OPT_SPEED_BYTE           0x001ACE04u  /* OPT_BASE + 0x3244 (CE + 0x2F10); 1 = 1.5x in the song select */
#define METRO_STAGE_RESULT_BASE        0x001AF5C0u  /* stride 100 and every field offset as the CE (the result code is the same, cmp) */
#define METRO_RESULT_STRIDE            100u
#define METRO_RESULT_OFF_RANK          0x00u
#define METRO_RESULT_OFF_MAX100        0x04u
#define METRO_RESULT_OFF_BREAK         0x08u
#define METRO_RESULT_OFF_MAX_COMBO     0x0Cu
#define METRO_RESULT_OFF_ACCURACY      0x10u
#define METRO_RESULT_OFF_SCORE         0x14u
#define METRO_RESULT_OFF_COUNTS        0x28u
#define METRO_RESULT_OFF_TOTAL_NOTES   0x5Cu
#define METRO_RESULT_OFF_MAX_FEVER     0x60u

/* MainGame (*METRO_APP_PTR) */
#define METRO_MG_OFF_BPM_BASE          0x000000A4u  /* f32 song base BPM (CE 0x9C) */
#define METRO_MG_OFF_BPM_CUR           0x00030D2Cu  /* f32 current BPM = ScorePlayer + 0x2574 (CE 0x30D1C) */
#define METRO_MG_OFF_SP_STATE          0x00030D3Cu  /* u32 = ScorePlayer + METRO_SP_OFF_STARTED (CE 0x30D28) */
#define METRO_MG_OFF_PANEL             0x00030D54u  /* CE 0x30D3C; its fields are the CE ones + 0x24 */
#define METRO_PANEL_OFF_BASE_SCALE     0x00001A4Cu  /* f32 */
#define METRO_PANEL_OFF_CUR_SPEED      0x00001A54u  /* f32[11] */
#define METRO_PANEL_OFF_TGT_SPEED      0x00001A80u  /* f32[11]; Panel::SetSpeed writes only the first METRO_PANEL_OFF_LANES of them */
#define METRO_PANEL_OFF_SPEED_IDX      0x00001AACu  /* u32 */
#define METRO_PANEL_OFF_SPEED_IDX_U8   0x00001B5Cu  /* u8 */
#define METRO_PANEL_OFF_PATTERN        0x00001B40u  /* u32 active pattern: 0=2B, 1=4B, 2=5B, 3=6B, 4=4BFX, 5=6BFX (CE 0x1B1C + 0x24) */
#define METRO_PANEL_OFF_LANES          0x00001B44u  /* u32 lane count of the mode (5 in 4B): the host writes only those lanes (the CE has no such limit) */
#define METRO_MG_OFF_JUDGE             0x000343F8u  /* CE 0x343AC */
#define METRO_JUDGE_OFF_WINDOW_MULT    0x00000204u  /* f32 difficulty factor the windows are multiplied by (CE 0x1B8) */
#define METRO_JUDGE_OFF_MAX_COMBO      0x0000014Cu  /* the Judge fields move by +0x3C (CE 0x10C) */
#define METRO_JUDGE_OFF_COMBO          0x00000150u
#define METRO_JUDGE_OFF_SCORE          0x00000158u  /* CE 0x11C */
#define METRO_JUDGE_OFF_COUNTS         0x00000164u  /* u32[14], CE 0x128 */
#define METRO_MG_OFF_FEVER             0x000348C0u  /* CE 0x34824 */
#define METRO_FEVER_OFF_ACTIVE         0x00000014u
#define METRO_FEVER_OFF_READY          0x00000015u
#define METRO_FEVER_OFF_NO_SPEEDUP     0x00000016u
#define METRO_FEVER_OFF_SPEED_BOOSTED  0x00000017u
#define METRO_FEVER_OFF_GAUGE_CUR      0x0000002Cu  /* u16; CE 0x28 (the BS object has one more word before it) */
#define METRO_FEVER_OFF_GAUGE_MAX      0x00000030u  /* u16; CE 0x2C */
#define METRO_FEVER_OFF_SAVED_SPD_IDX  0x00000034u
#define METRO_FEVER_OFF_LEVEL          0x00000044u  /* CE 0x40, as the gauge */
#define METRO_FEVER_OFF_LEVEL_ACC      0x00000045u
#define METRO_FEVER_OFF_MULTIPLIER     0x00000046u
#define METRO_FEVER_OFF_DISABLED       0x00000195u  /* CE 0x165 (FeverUpdate 0x00063FF4 reads 0x195/0x196/0x197 where the CE reads 0x165/0x166/0x167) */
#define METRO_FEVER_OFF_AUTO           0x00000196u
#define METRO_FEVER_OFF_TYPE2_HOLD     0x00000197u
#define METRO_FEVER_OFF_CHARGE_F32     0x0000019Cu

/* Return addresses of the calls to Panel::SetSpeedIndex (0x000688E8) inside Fever, found by the call sites' shape (CE in brackets) */
#define METRO_RA_FEVER_SPEED_END       0x00062640u  /* [0x0004CC1C] */
#define METRO_RA_FEVER_SPEED_UP_T2     0x00062FE4u  /* [0x0004D08C] */
#define METRO_RA_FEVER_SPEED_UP_T1     0x00063474u  /* [0x0004D36C] */
#define METRO_RA_FEVER_SPEED_BREAK     0x000645C0u  /* [0x0004DBA4] */
#define METRO_RA_FEVER_SPEED_BREAK2    0x00064684u  /* the BS break function (0x00064540) restores in two places */

/* The speed widgets of the selection and the play, as texture keys (EMOTIONALSENSE_DRAW_TRACE on the BS: bar 349,12..477,28; frame 371,3..435,35; digits at
 * 384..420, 10..22). The play's digits are the CE texture (same key, at x 419). */
#define METRO_SPEEDUI_BAR_KEY    0x7d375dc78d256903ull
#define METRO_SPEEDUI_BAR_RECT   300, 0, 480, 60
#define METRO_SPEEDUI_FRAME_KEY  0xb0b30c9cb77f7b65ull
#define METRO_SPEEDUI_FRAME_RECT 330, 0, 480, 60
#define METRO_SPEEDUI_SELDIG_KEY 0x5577774a8178b50dull
#define METRO_SPEEDUI_SELDIG_RECT 340, 8, 440, 36
#define METRO_SPEEDUI_HUDDIG_KEY 0x2a4ae07ac401adeaull
#define METRO_SPEEDUI_HUDDIG_RECT 300, 24, 900, 60
/* the pause slider reuses the frame and digit sprites: its box at the left of the menu (CE 124,133 / BS 125,123), digits 137..173 x 140..152 (BS 138..174 x 130..142) */
#define METRO_SPEEDUI_PAUSE_FRAME_RECT 100, 100, 220, 180
#define METRO_SPEEDUI_PAUSE_DIG_RECT 120, 110, 200, 160
#define METRO_SPEEDUI_PAUSE_RGB  0xA53431  /* colour of the digits in the pause slider's box */
#define METRO_PAUSE_SLIDER_VAL   0xB4u  /* the slider widget's value (game index 0..10), at the widget's +0xB4 */

/* Linker --wrap targets */
#define METRO_FN_FEVER_TICK            00064D98     /* Fever::Tick(fever, dt), called from Panel::Render (CE 0004C774) */
#define METRO_CALL_FEVER_TRIGGER       00063704     /* Fever trigger entry (CE 0004BAA8) */
#define METRO_FEVER_KEEP_NATIVE_AUTO   1            /* the trigger does not level up under the AUTO x5 effector: keep the game's own auto */
#define METRO_FEVER_AUTO_X7            1            /* 0x63704 dispatches the x7 effector to its own start, so auto covers it */
#define METRO_FEVER_OFF_ROWS           0x0000004Cu  /* 5 level rows of 22 bytes; u16 gauge max at +4 (button) and +6 (auto, dearer) */
#define METRO_FN_SPEED_DOWN            0006ECFC     /* CE 00051FE8 */
#define METRO_FN_SPEED_UP              0006ABC8     /* CE 00052074 */
#define METRO_FN_PANEL_SET_SPD_IDX     000688E8     /* CE 00052108 */
#define METRO_FN_SELECT_SPEED_STEP     000CCC18     /* CE 000B18D0 */
#define METRO_FN_PAUSE_SLIDER_UPDATE   00071C28     /* (widget): the pause slider's per-frame update; it calls the L/R step (CE 0x59864, BS 0x718A4) inside its own file */
#define METRO_FN_JUDGE_CALC_RESULT     0006801C     /* CE 00050890 */
#define METRO_FN_RESULT_RENDER         0007B818     /* CE 00063ED4 */
#define METRO_FN_HUD_SET_RECORD        000796A4     /* CE 000606E8 */
#define METRO_FN_MEMSET                0010660C     /* guest memset(dst, val, n): CE 000FA700 */
#define METRO_FN_LZO_DECOMPRESS        000F4178     /* guest lzo1x decompress(in, in_len, out, out_len*): CE 000E8048 */
#define METRO_PANEL_OFF_CUR_TICK       0x00001A48u  /* u32 visual tick read by Panel::Render (6728) */
#define METRO_FN_PANEL_RENDER          000704A8     /* Panel::Render(panel): cross-TU from metro_funcs_047.c */

/* ---- Supersonic tribute (Round 33; docs/tribute.md). Supersonic is in the 4B list of the BS (CE: 5B only), song byte 27 (the CE has 28).
 * Its 4B chart (MainGame + 0x20 -> events from +77740, 36 bytes, the CE layout; BPM event 156.0 at tick 0; 521 note events, lanes 3..6):
 * last note at tick 51168 (102.5 s), end of the score at tick 52992. The CE fades the UI 195 ticks after its last note (50973 -> 51168): same
 * margin here. The Panel fade is the game's own (event 0xF1 at 0x00077C68 writes Panel+0x3679 = 1 and +0x367C = 255, only when Panel+0x367A != 0;
 * the update at 0x0006AAAC takes the alpha down 8 per frame, CE 5). ---- */
#define METRO_CALIB_SONG_ID            1u           /* unlocked song ID used as host shell for native calibration MainGame */
#define METRO_TRIBUTE_SONG_ID          27u
#define METRO_TRIBUTE_SONG_ID_LINK     28u          /* in Link Disc mode the songs are numbered as on the Clazziquai disc */
#define METRO_TRIBUTE_FADE_TICK        51363u
#define METRO_PANEL_OFF_FADE_OUT       0x00003679u
#define METRO_PANEL_OFF_FADE_ALPHA     0x0000367Cu
#define METRO_SCENE_REQUEST_BYTE       0x00140464u  /* scene manager step 0x0002CCB0 (CE 0x00017FD4) */
#define METRO_SCENE_FADE_ALPHA         0x00140468u
#define METRO_SCENE_RESULT             0x1Au
#define METRO_FN_SCENE_STEP            0002CCB0

/* ---- High-FPS lane motion (Round 33; docs/high-fps.md) ----
 * K: the note position code (0x0006844C, `48.0 / ticks-per-beat`) is the CE's 0x00050C08; measured: 1.5x at 156 BPM scrolls 3.00..3.12 px per vblank
 * in consecutive guest frames (prediction 3.123 = 156/60 * 48 * 1.5 / 59.94). The red judgment line is the CE's sprite 3 pixels lower: rows
 * 199..204 here, 196..201 in the CE, so its centre is 202.0 (CE 199.0). */
#define METRO_LANE_K                   48.0f
#define METRO_LANE_LINE_Y              202.0f

/* Title extras (game/dialog.c): the BS title is dark, so the version and "Press [SELECT] for options" go white in the top left
 * corner, as in the Portable 3 (user request, 2026-12-13). */
#define METRO_TITLE_TEXT_TOPLEFT   1
#define METRO_DIALOG_BS            1   /* host dialogs in the game's own box style (black, #FF0033) */

/* ---- Black Square play options (Round 42; game/bsplay.c, docs/bs-play-options.md) ----
 * Notes are 36-byte events (u8 kind at +4, 1 = note; u8 lane code at +5; u16 type at +15). Lane codes 3..11 are the playable columns
 * (judge lane index 0..8), 12 a hidden note, 13 the analog lane (judged by the stick), 14 and up sounds only. Analog types: 1..4 one
 * direction, 5 any, 10 "green": the opening note, which unmutes the music when hit (every chart measured has exactly one, at tick 768). */
#define METRO_CHART_OFF_COUNT      140u         /* u32 number of events */
#define METRO_CHART_OFF_BPM        0x84u        /* f32 the song's first BPM */
#define METRO_CHART_OFF_NOTES      4958u        /* the per-lane 36-byte note table read by EventFetch/EventNext and updated by Judge */
#define METRO_CHART_OFF_EVENTS     77740u       /* the events, in time order */
#define METRO_SP_OFF_CHART         0u           /* ScorePlayer + 0 -> chart */
#define METRO_BGM_AUDIO_CHANNEL    8            /* host audio channel of the BGM (sceVaudio) */
#define METRO_OPENING_VOICE_MS     1700         /* "Try your ability. Do it!": from the opening note's time to its end (measured on the output, SuperSonic 4B) */
#define METRO_LANE_HIDDEN          12u          /* lanes from here on are not matched by key */
#define METRO_LANE_ANALOG          13u
#define METRO_EVENT_TYPE_GREEN     10u
#define METRO_EVENT_TYPE_ANALOG    5u           /* the ordinary analog note, any direction */
#define METRO_MUTE_ATTENUATION     (-5000)      /* Judge+412 / ScorePlayer+9596 at the start; 0 = full volume */
#define METRO_JUDGE_OFF_VOLUME     412u         /* the Judge here is the object 0x00067ABC takes in a0 (not MainGame + 0x343F8) */
#define METRO_JUDGE_OFF_HP         0x0000015Cu  /* f32 current HP/life (+0x160 is max_hp = 100.0f) */
#define METRO_JUDGE_OFF_SP         160u
#define METRO_JUDGE_OFF_BGM        228u
#define METRO_SP_OFF_VOLUME        9596u
#define METRO_LANE_SLOTS           9u
#define METRO_INPUT_OFF_PRESSED    2u           /* u16 of the frame's input state (s0 of the Judge's per-note step 0x00066E8C): buttons newly pressed, bit = lane index */
#define METRO_FN_SP_TICK           00077420     /* ScorePlayer tick getter (a0 = ScorePlayer): the hook of the strict key, see bsplay.c */
#define METRO_RA_NOTE_STEP         0x00066ED8u  /* its return site in the Judge's per-note step 0x00066E8C (BS-JP 0x0005C924 is its holds half) */
#define METRO_FN_JUDGE_RESET       00067ABC
#define METRO_FN_SP_INIT_VOLUME    00077918
#define METRO_FN_SP_RESET          00077968     /* ScorePlayer reset: clears +9576 and sets the volume */
#define METRO_FN_EVENT_FETCH       00075580     /* (chart, lane, which, ..., t1 = buffer for the 36-byte note, t2 = iterator) */
#define METRO_FN_EVENT_NEXT        00075764     /* (chart, 1, buffer, iterator): the next note of the lane, 0 at the end */
#define METRO_FN_BGM_VOLUME        00010EAC
#define METRO_RA_START_MUTE        0x00057714u  /* the call that mutes the BGM object when a song starts */

/* ---- Son of Sun (full version) in the Arcade (Round 43; docs/son-of-sun-full.md) ----
 * The 16 bytes of the AES key the EBOOT keeps for its .tpa/.tpk containers (the CE's METRO_LINK_KEY_ADDR 0x0012D3CC): read from the loaded module. */
#define METRO_SOS_KEY_ADDR         0x00139108u
