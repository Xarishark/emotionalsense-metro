# Noto Sans for `sceLibFont`, and the host's dialogs (CE-KR)

Round 23. Two things that share one text engine (`game/mfont.c`): the text the game asks of `sceLibFont`, and the dialogs the
host draws on the title screen ("Quit the game?" and the options of the recomp). Nothing of the game's art or of the PSP's own
font (PGF) is used or read: the shapes are distance functions and the glyphs come from Noto Sans.

## Fonts
`third_party/noto/` (SIL OFL 1.1, both licences and the URL and sha256 of every original in `SOURCE.txt`): Noto Sans Regular and
Bold (Latin, Greek, Cyrillic), Noto Sans CJK KR Regular (Hangul) and Noto Sans CJK JP Regular (kana, CJK punctuation, fullwidth
forms and the 2965 kanji of JIS X 0208 level 1). They are **subsets** made by `scripts/subset_noto.sh` (`pyftsubset`, glyphs
dropped, nothing redrawn, no hinting, no layout tables: `stb_truetype` reads neither) from the unmodified downloads; the
downloads stay out of the repository. A code point goes to the first face that has it (Latin, Hangul, Japanese).

| File | Size | Covers |
|---|---|---|
| `NotoSans-Regular-sub.ttf` | 68.9 KB | U+0020..024F, Greek, Cyrillic, general punctuation, arrows, a few symbols |
| `NotoSans-Bold-sub.ttf` | 68.9 KB | the same, bold (dialog titles and answers) |
| `NotoSansCJKkr-Regular-sub.otf` | 1.49 MB | Hangul syllables (all 11172) and jamo |
| `NotoSansCJKjp-Regular-sub.otf` | 0.70 MB | kana, CJK punctuation, fullwidth forms, 2965 kanji |

Total 2.33 MB, embedded at configure time (`game/CMakeLists.txt`, the same way as Lato): the Linux release binary went from
18,338,976 to 20,696,528 bytes (+2.36 MB). The Japanese face is the JP one (not the KR one, which would draw the kanji with Korean
shapes). **Kanji outside JIS level 1 and all of Han in Korean text are not shipped:** a code point no face has is blank, half an
em wide, and the trace counts it (see below).

## `sceLibFont`
`game/hle_djmax.c`. `GetCharInfo` returns real, proportional metrics and `GetCharGlyphImage` rasterises the glyph with
`stb_truetype`, anti-aliased, into the format the game asks for (4 bit, 4 bit reversed, 8, 24, 32 bit; the game only uses 4 bit:
`fmt=0`), taking the maximum with what is already in the buffer (neighbouring glyphs may overlap by a pixel).
The game never sets a size or a style (no `sceFontSetResolution`/`SetFontStyle` call is imported, and the battery counts no
`(unimplemented)`), so there is one size: **14 px em, Bold** (`METRO_FONT_EM`), cell 16 rows, baseline 13 (user request after the first version, 12 px Regular: it looked smaller and thinner than the old 8x8 font, capital 8.6 px against 9 and words too loose). Capital height 10.0 px against 9 of the 8x8 font, x-height 7.6 against 6; word space / mean letter advance (the game's space step taken as 8 px) 1.05 against 1.12 for the 8x8 (9/8) and 1.32 for 12 px Regular. Only the Latin face has a Bold weight in the subsets: Hangul, kana and kanji stay Regular (a Bold CJK pair would add about 2.2 MB). Things measured while doing it, none
of which the old bitmap font could show:
- `(x0, y0)` in the glyph request is the top left of the **bitmap**: the game has already added `bitmapLeft` and taken `bitmapTop` off
  its own baseline (it is `maxGlyphAscender + 2 - bitmapTop` in y). The old stub drew from there too.
- The game steps its pen by **`sfp26Width` + 1 pixel** (accumulated in fractions, floor at the use); it never reads `advanceH`
  (+40) in `SceFontCharInfo`, nor any of the `GetFontInfo` fields (each was set to 30 in turn: x did not move). So `width` is written as
  `advance - 1`. The space is not asked of the font at all: the game puts a fixed 7 to 9 pixels there, wider than Noto's
  natural 3.5 px, so words are loosely spaced (as they were with the 8x8 font).
- The struct was also wrong in the old stub: `advanceH` is at +40, not +48. Fixed to the real order (`width, height, ascender,
  descender, bearingHX, bearingHY, advanceH, bearingVX, bearingVY, advanceV`).
- Coverage goes through a gamma of 0.75, otherwise 4-bit thin strokes wash out on the game's light boxes.

## What the game asks for
`EMOTIONALSENSE_METRO_TRACE_FONT=1` logs every distinct code point asked for, "no face has it" for the ones the subset lacks, and a
summary by range at exit (`font: N distinct code points asked for, M missing`).

Measured on copies of the data, software renderer (the null renderer draws no text at all), 0 missing in every case:

| Language, screen | Distinct code points | Ranges |
|---|---|---|
| Korean, Club Tour first-run messages (scene 16) | 60 | ASCII 9, Hangul 51 |
| Korean, "return to title screen?" (Select Music) | 12 | Hangul 11, `?` |
| English, "return to title screen?" | 15 | ASCII 15 |
| Japanese, "return to title screen?" | 11 | kana 9, kanji 1 (U+623B), fullwidth `?` 1 |

The Japanese case is why the JP face exists: with Hangul and kana only, U+623B was the one missing code point. The other routes
(`menus`, `season2`, `arcade_2b_play`, `season2_smoke`, `play_2b`) draw no `sceLibFont` text at all. **Not measured:** the Japanese
Club Tour messages and any other message box a route did not reach (the Japanese profile was made from a Korean one through the
game's own Option > LANGUAGE; on a fresh profile the choice was not saved by my script), so kanji beyond JIS level 1 there would show
up blank and in the trace. The text that goes through `sceLibFont` is only the game's *message boxes*; song titles, menus, scores
and the "OK/Cancel" bars are the game's own textures.

## The dialogs (`game/dialog.c`)
Look measured on the game's own question box (the user's capture): panel 449 x 141 units, `#EEEEEE`, radius 6, a gold border
about 1.5 units wide (dark at the top left, bright at the bottom right) that blends into the grey; answers on bars of 97 x 25
units, `#990000`, whose ends fade out over 23 units, the chosen text white and the other black. All sizes are units of the
480 x 272 frame times the overlay's scale, so `--internal-scale` sharpens them. The text is Noto Sans at run time (`mfont_draw`):
no pre-generated masks.

- **Quit the game?** Cancel (the game's own, so cross, or circle with `--confirm cross`) or **Esc** on the **title proper** opens it, **No**
  selected. Left/Right/Up/Down pick, confirm acts, cancel or Esc close. **Yes** ends the game cleanly: the host leaves its main
  loop and exits with code 0, so a launcher waiting for it comes back.
- **The title proper** is told by the scene machine: scene `METRO_SCENE_TITLE` whose object has vtable `0x00137124` and
  byte `+0xB7` = 1 (`game/editions/ce_kr.h`). After START the same scene draws the mode list (byte 0): cancel there goes back to the
  title by itself and is left alone. (Measured by dumping the object every 10 vblanks across title, carousel and mode list; the only
  other word that changes is the carousel's index.) 20 steady reads are needed before a press counts.
- **Options:** SELECT on the title proper. L/R change the tab, Up/Down the row, Left/Right the value; SELECT, cancel or Esc close.
  Each change is written at once to `<data>/launcher.json` (`es_json_set`, flat JSON, temp file + rename) and applied if the option
  is **live**; the others show "Takes effect after restarting the game." The values shown are what the game started with (the
  host seeds them), then `launcher.json`, then the launcher's default; once opened they stay as the player left them.

  | Tab | Row | Values | Live |
  |---|---|---|---|
  | Game | Auto velocity (`speed`) | Original, Respect | yes |
  | Game (Clazziquai only) | Auto fever (`fever`) | Original, Respect | yes |
  | Game | Score (`score`) | Original, Respect | yes |
  | Game | Judgment windows (`judgment`) | Original, Portable 3, Respect | yes |
  | Game | Unlock everything (`unlock_all`) | On, Off | restart |
  | Game (Black Square only) | Wrong key on a note (`key_match`) | Counts (original), Strict (BREAK) | live |
  | Game (Black Square only) | Green notes (`green_notes`) | Original, Normal | live |
  | Controls | Button symbols (`buttons`) | PlayStation, Xbox, Nintendo, Keyboard | restart |
  | Controls | Confirm button (`confirm`) | Circle (original), Cross | restart |
  | Video and audio | High frame rate (`high_fps`) | Auto, Off, On, 75, 90, 120, 144, 240 Hz | restart |
  | Video and audio | AI texture pack (`tex_pack`) | Off, On | restart |
  | Video and audio | Texture filter (`tex_filter`) | Off, Lanczos 4x | restart |
  | Video and audio | Audio buffer (`audio_buf`) | Auto, Low, Normal, High | restart |

  On the Black Square the Fever row is hidden (`METRO_HAS_FEVER=0`, Round 66): Score becomes the second Game row and the
  `bs_options_dialog` route exercises that layout, while the CE keeps `options_dialog`.

  Not in the dialog: `audio_offset` (a number, the launcher keeps it as one and the host reads it from the command line), the
  keyboard map (the Metro launcher has none), a custom texture pack path, the renderer and window options (launcher only).
- **Closing with changes that need a restart (2026-12-14):** if a restart-only option differs from what the game started with and
  something can restart it (the shell, or a launcher that waits), SELECT/back/Esc asks "Restart to apply the changes?" with
  RESTART and CANCEL (the default). RESTART restarts as the row below does; CANCEL writes the old values back to launcher.json and
  closes; back on the box returns to the options. Routes: `scripts/check_shell_restart.sh ce:b bs:b ce:undo bs:undo`.
- **Restart the game / Open the launcher** end every tab, only when a launcher started the game (`EMOTIONALSENSE_LAUNCHER_BACK=1`,
  which `metro_config.build_run_env` sets). Restart asks "Restart the game?" (Yes/No) and exits with code **76**; the launcher
  starts it again with `launcher.json` read afresh, so every option applies. Open the launcher exits with **75**: the GTK launcher
  shows its window again (and takes the options from `launcher.json`, otherwise its next Play would save the old ones over them);
  the command line launcher ends. Any other code is passed on.
  **In the shell** (one window, `docs/shell.md`) Restart does not exit: the screen fades out, the game returns `METRO_RUN_RESTART` (14) and the
  shell runs the same edition again in the same process and window. The launcher's old command line and `EMOTIONALSENSE_METRO_*`
  values for the options of this dialog are dropped for the restarted game (the dialog's `launcher.json` is the truth), and both
  editions read and write the launcher's root `launcher.json` (`--config <root>`, the host's `cfgdir`), not the edition folder's.
  Outside the shell (`--nowindow`, tools and routes; an old plain executable) nothing changes: code 76 for the launcher.
- **On the title**, bottom left: "Press [SELECT] for options" (the symbol follows `--buttons`: the pill with the word, the View
  button for Xbox, the minus for Nintendo), bottom right: the version. Both are drawn dark with a white halo: the game's title
  is a light picture.
- **Language:** English only. The P3's strings exist in five languages, but the Metro's options and rows are different ones and
  the launcher has no translations; adding them is a table, not code.
- **Off switch:** `EMOTIONALSENSE_METRO_EXIT_DIALOG=0` (no dialog, no hint, the filter passes the pad through).

## The one overlay
`psprecomp` takes one overlay function. `game/overlay.c` (`metro_overlay_add(draw, gen)`) registers once and calls its clients in
order: the tribute (`game/tribute.c`) and the dialogs today, with room for four (the Round 24 upscaler notice is the third). A
client's `gen` is 0 while it has nothing to draw and otherwise changes with its picture; the dispatcher reports 0 when every client
is idle and a hash of the numbers otherwise, so the window keeps its layer while nothing changes. A client without `gen` makes the
whole answer 0 (the window then calls the overlay every frame).

No apresentador Vulkan direto (`psprecomp/src/vk_present_impl.h`), o passe de overlay é limitado por scissor à caixa dos
pixels com alfa do layer (margem de 2 px) — os pixels transparentes não contribuem no blend premultiplicado. No PC a
imagem saiu idêntica com e sem o scissor (`EMOTIONALSENSE_VK_PRESENT_SHOT`); `EMOTIONALSENSE_OVERLAY_FULL=1` restaura a
caixa inteira para A/B ou rollback.

## Tests
- `scripts/routes/exit_dialog.script`: title, cancel opens, cancel closes, opens again, Left, confirm: exit code 0.
- `scripts/routes/options_dialog.script`: SELECT, four changes in three tabs, close, quit; `check_scripts.sh` then reads
  `launcher.json` in the scratch copy and requires the four values.
- `scripts/routes/options_restart.script` (with `EMOTIONALSENSE_LAUNCHER_BACK=1`): "Restart the game" exits with 76.
- `scripts/check_shell_restart.sh` (`scripts/routes/shell_restart.script`, CE and BS, a small real Vulkan window for about 20 s): through the shell,
  changes Button symbols, Texture filter and Audio buffer, restarts, and requires one process, one window, run 1 with code 14, run 2 with the
  new values in its `options:` line and the root `launcher.json` updated.
- `EMOTIONALSENSE_SHOT_OVERLAY=1` makes the captures carry the overlay.
- Launcher: `launcher/tests/test_config_cli.py` (`TestRunGame`).

## Black Square (Round 33)
The game's own OPTION screen (the carousel entry before Link Disc: item 29 in the BS, 15 in the CE, `METRO_TITLE_ITEM_LINK - 3`) runs inside the title scene with the same object and the same `+0xEF`/`+0xB7` byte, and its levels (the list, DISPLAY, ...) leave no readable sign: nothing in the title object, the global data or the heap tells the carousel from the OPTION screen or its sub-levels (searched with `TRACE_SCENE=2` and memory diffs on the BS). The carousel item stays OPTION in every level, so a pad cancel with OPTION selected never opens the quit box (it is the game's back); Esc still asks. The other title extras (the "Press for options" hint, SELECT opening the port's options, R in shell mode, the update popup) are not gated and still act inside the OPTION screen: a known limit. Hand-tracking the level (enter on START, leave on cancel) was tried first and failed when going back from a sub-level. Route `bs_option_cancel` (a level in and back, then LEFT and cancel: one box). Measured on the BS and the CE (`METRO_APP_PTR` 0x134240 + 0xB0 reads 15 on OPTION in the CE).

The title scene object of the BS has the same device (vtable `0x00143B1C`, byte `+0xEF`, in `bs_kr.h` since Round 30), so `METRO_HAS_DIALOG` is on and the box needs nothing else. Route `bs_exit_dialog` (quit box: cancel opens it, CIRCLE closes it, YES exits with code 0) and `bs_options_dialog` (four options in three tabs, `launcher.json` updated) are the CE routes run on the BS data. The `buttons` row is still shown in the BS box although `buttons` is compiled out there (Round 34); it saves its value and has no effect.
