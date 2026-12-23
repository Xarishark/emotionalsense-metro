# Changelog: EmotionalSense-Metro

All notable changes to this project are documented here. The format is
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project
follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

Nothing derived from the game is ever published: no executable, no generated C,
no extracted data, no textures. Releases carry the launcher and the source; you
build the rest from your own disc.

Each version opens with a few plain lines for players (no flags, variables or
numbers): they become the release notes on GitHub. The technical list under
`###` headings stays here.

## [Unreleased]

## [0.1.0] - 2026-12-24

- **A new way to play two DJMAX Portable classics on PC and Android.** Clazziquai Edition and Black Square
  (Korea) are recompiled from your own disc into a native game. Nothing from the game is downloaded: you
  choose your disc, the launcher builds the game for your computer or phone, and from then on you play
  without an emulator.
- **Both editions, one library.** Play Clazziquai Edition and Black Square, use the Link Disc charts and the
  shared save, and switch between them from the title screen on both PC and Android.
- **The launcher follows your system.** It speaks English, Portuguese, Spanish, Japanese and Korean, has a
  light look in the spirit of Clazziquai Edition and a dark look in the spirit of Black Square, and ships
  with the new official app icon across Windows, Linux and Android.
- **The rules you expect from a modern DJMAX.** Respect Auto Velocity, Auto Fever and the million-point score
  are optional; the original PSP rules are one click away. Unlock all songs and items, choose the button
  symbols, adjust the audio buffer and run at high frame rates on fast screens.
- **Built-in audio and video calibration.** Measure sound and display timing inside the game itself, verify
  everything on a built-in playable test pattern, and tune it whenever you switch screens or headphones
  (with a one-time prompt after preparing the game).
- **Your save stays yours.** The launcher keeps the PSP save in one place, backs it up, and never uploads
  anything. Crash reports are written locally and only sent when you choose to open an issue.
- **Android: native Compose launcher and adaptive touch controls.** Choose your disc with the system file
  picker, prepare it on the device, switch editions in one tap, and play with adaptive curved-fan touch
  controls (including a floating analog stick and gentle haptic feedback), a refreshed classic pad, or a
  physical gamepad (which automatically hides the on-screen overlay).
- **Updates for the AppImage.** The AppImage carries its update information; tools such as AppImageUpdate
  can install the next release without downloading it by hand.
- **Link Disc mode works.** With both games prepared, the Black Square plays the Clazziquai songs as on the PSP, with no
  disc to swap. On Linux, Steam Deck and Windows, the Link Disc entry of either title menu goes straight to it.
  On Android it is reached from the Black Square menu; the Clazziquai entry says so.
- **The game tells you about new versions** (copies downloaded from GitHub). A dialog on the title screen offers the
  update, and **Check for updates** in the in-game options asks right away. The launcher downloads it, checks it and
  recompiles the game; no need to choose your disc again (on Android, press Prepare and Install once after updating). The daily check can be turned off in the launcher; under
  RecompLauncher or Quiver it never runs.
- **The song's title card stays for 2 seconds** before the gameplay, however fast the song loads.
- **Clazziquai Edition: menus no longer race after a failed song or on the pause screen.** Black Square gets Auto Fever
  back and plays the full Son of Sun by default.
- **Safer preparation, on PC and Android.** The launcher first checks that your disc image is identical to the
  original disc, and only then writes anything. A bad dump is refused and your install stays as it was.
- **New option: judgment windows**, in the launcher and in the in-game options. *Respect* (default) uses DJMAX Respect V's windows
  (fan-measured), the same milliseconds in every song; *Portable 3* makes MAX 100% easier to hit; *Original* is the
  disc's own timing. Club Tour always uses the original.
- **Button symbols on the Clazziquai Edition's Club Tour** (PC): its map and popups now show your controller's buttons
  instead of the PlayStation ones.
- **Notes scroll more smoothly on 60 Hz screens** (PC). "Auto" frame rate now does this by itself; choose "Fixed" for the
  original 60 fps. "Unlimited" goes up to the
  screen's refresh rate.
- **The gear is now upscaled by AI** instead of looking soft, with the gentler avideo4 model even when your pack uses
  DAT2. A texture pack made before this is rebuilt the next time you build it.
- **The gear keeps its shape with the AI texture pack**: its see-through corners no longer show as a grey rectangle.
- **One texture pack build now covers every game you added**, and the upscaling between songs serves them all.
- **Keyboard keys can be changed on the computer**, in the launcher (Options, Controls) and in the game's own options.
  The same keys apply to both games.
- **On Windows the two games now switch inside the same window, as on Linux.** Press the switch button on the title
  screen to go from Clazziquai to Black Square and back (when both discs and both saves exist); Link Disc,
  "Restart the game" and "Open the launcher" work the same way. The game is prepared once per disc as before; the
  first start after updating rebuilds a game made by an earlier version, without asking for the disc again.
- **On a Steam Deck, lower the screen's refresh rate to sixty hertz.** At the higher rate the falling notes
  shake; this is a known issue.
- **On Windows the game now closes when you quit it.** The crash-report logger could wait forever for itself on the
  way out, leaving the game running in the background with no window.
- **Your data now lives beside the program.** The first start moves it from the old user folder; if the same
  save is in both places, the one beside the program stays and the other is kept in `save-backup/`. This also
  stops RecompLauncher installs from asking for the game twice.
- **When "Update" fails, the launcher now opens and says why** instead of the game just closing.
- **The launcher's window fits small Windows screens with display scaling on.**
- **On a fresh Windows, the update check and the texture downloads no longer fail** on the site's certificate.
- **Preparing your second game no longer changes which one starts first.**
- **Do not delete the program's folder when you update by hand:** your saves are inside it now.
- **If your saves cannot be moved there, the launcher now stops and says why** instead of starting without them.
- **HD textures turn on by themselves** when there is a pack, including one you made, and the launcher offers to
  build it right after preparing the game.
- **The launcher works with a controller alone.** On a Steam Deck or another handheld it has its own file browser
  for choosing the disc, and a DualSense (or any pad) now works in it on Windows. "Add another disc" goes away
  once both games are there.
- **The speed slider no longer shows through** the screen fade, the song's title card or a dialog over the pause screen
  (Respect speed).
- **New textures are upscaled between songs with DAT2 too**, not only with avideo4.
- **Each AI texture model keeps its own pack**, so you can switch between avideo4 and DAT2 and compare them. Picking a model
  with no pack, in the launcher or in the game, offers to build it when you return to the launcher.
- **Internal resolution is automatic by default** (it follows the screen, up to 4x; at most 2x on Android). If you had 1x
  saved from before, it becomes automatic once.
- **One "Frame rate limit" option**, automatic by the screen's refresh rate.
- **HD textures can be built on the Steam Deck** (and from the AppImage in general): the upscaler crashed there.
- **The loading screen no longer freezes** while the game is rebuilt after an update.
- **A VRR option** (G-Sync / FreeSync) in the launcher, the in-game menu and RecompLauncher. On Windows, turn it
  on by hand.
- **× / A now confirms and ○ / B cancels** by default (on a Nintendo controller, A confirms and B cancels), and the
  button symbols start as Xbox's, changing to PlayStation's for a PS3, PS4 or PS5 pad. The option can still keep ○.
- **In RecompLauncher, Clazziquai Edition and Black Square are now two games**, each with its own tile, disc and play
  time. If you already play there, your saves, settings and prepared games stay as they are, and the update needs no
  disc. The "Edition to play" option is gone: the tile you press is the game that starts. If you had prepared only one
  of the two, pressing the other may open this program's own window, which asks for that disc.

### Added

- Linux x86-64 launcher as an AppImage (with `gh-releases-zsync` update information and the `.zsync` file; release candidates keep `-rcN` in the version and also follow newer
  candidates)
  and as a `.tar.gz`; Windows x86-64 launcher as a `.zip`; Android arm64 and x86_64 APKs.
- Build kit per PC target (zig on Linux, llvm-mingw on Windows): the compiler, SDL2, LGPL FFmpeg, libchdr,
  `pspdecrypt` (GPL-3.0, separate process), `allegrexrecomp`, the runtime and game sources, and the
  per-edition host objects. The kit builds the game from the player's own disc on the player's machine.
- Portable build kit manifests (`scripts/make_manifest.py`, `scripts/make_kit.py`), the kit compiler
  (`launcher/metro_kit.py`), launcher packaging (`scripts/build_launcher.py`), release helper
  (`scripts/release.sh`) and the legal/name guard (`scripts/release_guard.py`).
- `recomplauncher.json` at the top of each package and at the AppImage root, for RecompLauncher and Quiver
  Launcher: inputs, prepare/start commands, the `done` marker (`<data>/metro_prepared.json`), saves, config,
  and the Metro options as settings.
- The launcher opens its window instead of failing when a frontend starts it without a disc or before the
  game is prepared.
- `--progress-lines` for window-less preparation by a frontend and `--selftest` for the kit.
- CI (`linux`, `mingw`) and a release workflow that builds the source tarball, the Linux and Windows
  packages (and the Android APK), guards every artefact and drafts the release.
- `LICENSE` (MIT), `CHANGELOG.md`, `THIRD_PARTY_NOTICES.md` and the third-party licence texts under
  `licenses/`.
- In-engine audio and video calibration (`game/calibrate.c`, `game/calib_song.c`, and opt-in `psp_audio_host_*`
  helpers in `psprecomp`): infinite audio click loop until 16 valid taps, native video calibration stage,
  playable 4B test chart with holds, synced A/V offsets, empty-save boot handling (`metro_skip_opening`), and
  Black Square `analog_intro=skip` guard during calibration.
- One-time post-prepare / post-texture-pack calibration prompt (`calib_prompted`) across PC and Android in all
  5 locales.
- Official project icon (`launcher/assets/icon.png`, `game/app_icon.h`, Android adaptive icon + mipmaps) across
  Windows, Linux/AppImage, and Android.
- Android adaptive touch controls (`TouchControlsOverlay.kt`): curved-fan C3-A layouts (2B/4B/5B/6B/4BFX/6BFX)
  plus refreshed classic pad, CE white/gold and BS black/ruby themes, blue/red/cyan lane highlights, floating
  drag-anywhere analog stick with fast fade-out, screen-aware menu buttons, configurable haptic feedback with
  multi-tier fallback, and automatic hiding when a physical or built-in gamepad is detected.
- Android partial-install alert when tapping **Install module** with only one of two discs prepared.

### Security

- The disc image (ISO, CSO/ZSO, CHD) is checked by size and SHA-256 before anything is written, on PC and Android.
  Installs made before this check keep working; they are checked the next time an image is read.
- Disc images with unsafe file names are refused.
- The program now connects to GitHub to look for new versions (once a day, can be turned off; Android gains the
  Internet permission for it). Downloads are checked against the release's `SHA256SUMS`.
- Extracting another image replaces the whole `disc/` folder (saves in `ms/` are not touched); the module and the
  settings file are written atomically.
- Android: the launcher's internal requests (install result, game restart) no longer accept other apps.

### Changed

- `recomplauncher.json` lists the two editions as `games` (`clazziquai`, `blacksquare`), each with its own input; the saves stay one
  shared list. New `--disc EDITION=IMAGE` for `--prepare`. `--prepare --progress-lines` without an image rebuilds every edition from its
  extracted disc after an update, where it used to open the window. The manifest no longer offers a folder as the disc (never read).
- Windows plays through the shell (`shell/main.c`): each edition is `metro_game_<edition>.dll` (it exports only `metro_game_run`), loaded
  with `LoadLibraryEx` and freed with `FreeLibrary`; the shell is `emotionalsense-metro-shell.exe`. The Windows kit builds the DLL and the shell
  (`shared`, `lib_format`, `shared_ldflags` in `target.json`), `release_guard.py` refuses `metro_game_*.dll`, and `check_win_syntax.py` also
  checks the game as a library and the shell. A thread of the shell makes and pumps the window on Windows: made by the main thread, the
  game's window thread deadlocked in `SDL_SetWindowTitle` (a Win32 window answers cross-thread calls only from its owner thread). Run
  under Wine (null and Vulkan renderers), not yet on a real Windows.
- `es_crash_shutdown` on Windows (exception filter, SIGABRT handler and abort behaviour put back, watchdog ended); the stdout/stderr tee is
  not started inside the shell on Windows.
- `tex_pack` is `auto` by default (`on`, `off` as before); RecompLauncher shows it and can build the pack while
  preparing.
- New `vrr` setting and `--vrr` / `EMOTIONALSENSE_METRO_VRR`.
- Default data folder: `$RECOMPLAUNCHER_DATA`, else `recompdata/` or `EmotionalSense-Metro-data/` beside the
  program (`launcher/metro_migrate.py` moves the old one).

- The launcher builds with the kit compiler instead of requiring CMake, a C compiler and `-dev` packages on
  the player's machine. A source checkout without a kit still falls back to the system toolchain.
- Windows packaging and the Windows pipeline are supported (`pspdecrypt.exe`, `.exe` tools, DLLs beside the
  game).
- Documentation: new README with the download table, requirements, first use, controls, options, data
  location and common problems; `docs/launcher.md`, `docs/diagnostics.md` and the Android documentation
  updated.
- New launcher defaults: the million-point score on both editions, Auto Fever on Clazziquai Edition only,
  and on Black Square autocorrect off (`key_match` `strict`) and green notes off (`green_notes` `normal`);
  speed stays `original`. Explicit choices already saved, including `original`, are kept. The Black Square
  never enables Auto Fever (the native path is unreliable): the option is hidden in the launcher, on Android
  and in the in-game options dialog, and the host ignores it whatever the source.
- Android launcher migrated to a native **Jetpack Compose** UI (`MetroComposeUi.kt`) with Android 16 edge-to-edge
  support (`enableEdgeToEdge` + predictive back), sun/moon theme toggle icons keeping the light (Clazziquai)
  and dark (Black Square) themes across portrait and landscape layouts, a 1-tap **Clazziquai | Black Square**
  switcher (main screen and Options), and top-center title-screen buttons for in-game options and seamless
  fade-to-black disc swapping.
- Android: the header button cycles the theme through Auto, Light and Dark (PR #18).

- Black Square: Auto Fever (`Respect`) is back: the Fever fires by itself when the gauge is full and the lane keeps your speed. The Fever
  itself comes from the effector picked on song select (Triangle): with OFF there is no Fever, x7 is still charged by hand. With the AUTO x5
  effector, Respect lets the game's own auto fire and gives it the button's gauge sizes (the game's auto asks for more).
- Black Square: the full-length Son of Sun is always in the Arcade and Freestyle lists (the video-end pacing fix of R50 resolved
  its broken combo and score); it is no longer an option.
- Black Square: Respect Fever now also starts by itself with the x7 effector.
- RecompLauncher manifest: judgment, audio and video offset and the 24/60 ms audio buffers.

### Fixed

- The launcher no longer stalls at 71% during recompilation: a silent child process blocked the output read,
  freezing the progress bar and the cancel button. Output is drained on its own thread and the recomp step
  reports real milestones.
- Keysounds (notes) in both editions are no longer cancelled out on mono phone speakers: Pentavision's pan
  formula passes a negative left volume (`-4032` / `-2539`) to `__sceSasSetVolume`, which inverted the left
  channel's phase by 180° and cancelled ~98.5% when downmixed to mono; `hle_SasSetVolume` now keeps the
  magnitude without phase inversion.
- Android: choosing "Restart the game" from the in-game options dialog no longer aborts with
  `reset requires all guest threads to have ended` (restarts are relayed via `LauncherActivity` after the
  `:game` process exits).
- Calibration: with a texture pack on, its screens were not drawn (the overlay registry held 4 clients, the calibration was the 5th).
- Calibration: a tap later than 250 ms changed sign (280 ms read as -220 ms); the tap window now covers the whole audio offset range.
- Calibration: cancelling while a stage was still loading opened it anyway; the 4B test average no longer adds up earlier runs;
  "Finish early" keeps the taps already made; "Reset offsets" goes to the result screen to be saved; a failed save is logged.
- CE: GAME OVER and the pause menu (where the SOUND EQUALIZER setting jumped by several values per press) are paced again: the pad read
  waits for the vblank sample, as on the PSP (`METRO_CTRL_READ_BLOCKS`, as the Black Square since R50).
- Android: the install confirmation shows up when you return to the launcher, and Cancel ends a pending install;
  "Calibrate" works with the game still open in the background; "Prepare" after a preparation is about the edition on
  screen, not the last image picked.
