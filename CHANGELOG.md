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

### Changed

- Android launcher migrated to a native **Jetpack Compose** UI (`MetroComposeUi.kt`) with Android 16 edge-to-edge
  support (`enableEdgeToEdge` + predictive back), keeping the light (Clazziquai) and dark (Black Square) themes
  while supporting portrait and landscape layouts, a 1-tap **Clazziquai | Black Square** switcher (main screen and
  Options), and top-center title-screen buttons for in-game options and seamless fade-to-black disc swapping.

### Fixed

- Keysounds (notes) in both editions are no longer cancelled out on mono phone speakers: Pentavision's pan
  formula passes a negative left volume (`-4032` / `-2539`) to `__sceSasSetVolume`, which inverted the left
  channel's phase by 180° and cancelled ~98.5% when downmixed to mono; `hle_SasSetVolume` now keeps the
  magnitude without phase inversion.
- Android: choosing "Restart the game" from the in-game options dialog no longer aborts with
  `reset requires all guest threads to have ended` (restarts are relayed via `LauncherActivity` after the
  `:game` process exits).

## [0.1.0] - 2026-12-24

- **A new way to play two DJMAX Portable classics on PC and Android.** Clazziquai Edition and Black Square
  (Korea) are recompiled from your own disc into a native game. Nothing from the game is downloaded: you
  choose your disc, the launcher builds the game for your computer or phone, and from then on you play
  without an emulator.
- **Both editions, one library.** Play Clazziquai Edition and Black Square, use the Link Disc charts and the
  shared save, and switch between them from the title screen on the PC.
- **The launcher follows your system.** It speaks English, Portuguese, Spanish, Japanese and Korean, and has
  a light look in the spirit of Clazziquai Edition and a dark look in the spirit of Black Square.
- **The rules you expect from a modern DJMAX.** Respect Auto Velocity, Auto Fever and the million-point score
  are optional; the original PSP rules are one click away. Unlock all songs and items, choose the button
  symbols, adjust the audio buffer and the score delay, and run at high frame rates on fast screens.
- **Your save stays yours.** The launcher keeps the PSP save in one place, backs it up, and never uploads
  anything. Crash reports are written locally and only sent when you choose to open an issue.
- **Android: the same idea on your phone or tablet.** Choose your disc with the system file picker, prepare it
  on the device and play with touch controls or a gamepad. The APK carries only the launcher and the build
  kit, on ARM and x86.
- **Updates for the AppImage.** The AppImage carries its update information; tools such as AppImageUpdate
  can install the next release without downloading it by hand.

### Added

- Linux x86-64 launcher as an AppImage (with `gh-releases-zsync` update information and the `.zsync` file)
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

### Changed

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

### Fixed

- The launcher no longer stalls at 71% during recompilation: a silent child process blocked the output read,
  freezing the progress bar and the cancel button. Output is drained on its own thread and the recomp step
  reports real milestones.
