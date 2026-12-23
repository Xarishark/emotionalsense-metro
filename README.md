<p align="center">
  <img src="launcher/assets/icon.png" alt="EmotionalSense-Metro" width="160">
</p>

# EmotionalSense-Metro

[![ci](https://github.com/burnermanx/emotionalsense-metro/actions/workflows/ci.yml/badge.svg)](https://github.com/burnermanx/emotionalsense-metro/actions/workflows/ci.yml)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

> **DJMAX Portable Clazziquai Edition** (PSP, Korea) and **DJMAX Portable Black Square** (PSP, Korea) statically
> recompiled to a native game for Windows, Linux and Android, from your own disc. Built on
> [psprecomp](https://github.com/burnermanx/psprecomp), the same toolkit as EmotionalSense-P3.

> [!CAUTION]
> **No game data lives in this repository or in any download.** The ISO, everything extracted or decrypted from
> it, the C generated from the game's code and the binaries built from it are derived from *your own* disc.
> They stay on your machine and must never be committed or redistributed -- that includes the game you prepare.

## What you need

- Your own **ISO of DJMAX Portable Clazziquai Edition** (Korea `ULKS-46190`, version 1.04) or **DJMAX Portable
  Black Square** (Korea `ULKS-46189`, version 1.13), or a **CHD** made from it (PC), or a CSO/ZSO image. Other
  discs (including Black Square Japan) are refused for now. Android accepts ISO, CSO and ZSO (not CHD).
  The image must be identical to the original disc (size and SHA-256 are checked before anything is written).
- A computer with a Vulkan graphics driver (the software renderer works too, but slowly) or an **Android
  8.0+** phone or tablet (arm64 or x86_64).
- Nothing else: the compiler travels inside the launcher, so no CMake, git, compiler, `-dev` packages or
  network are needed to prepare the game.

## Download

Get the package for your system from the
[releases page](https://github.com/burnermanx/emotionalsense-metro/releases) and
check it against `SHA256SUMS`:

| System | Package |
|---|---|
| Windows x86-64 | `EmotionalSense-Metro-0.1.0-windows-x86_64.zip` |
| Linux x86-64 | `EmotionalSense-Metro-0.1.0-linux-x86_64.AppImage` or `...-linux-x86_64.tar.gz` |
| Android arm64 (8.0 or later) | `EmotionalSense-Metro-0.1.0-android-arm64.apk` |
| Android x86_64 (8.0 or later) | `EmotionalSense-Metro-0.1.0-android-x86_64.apk` |

A release also carries the source tarball and the source of the third-party GPL
tool the launcher runs (see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)).

The AppImage and the `tar.gz` hold the same launcher. Windows: unzip anywhere you
can write to (not `Program Files`) and run `EmotionalSense-Metro.exe`. Linux: make
the AppImage executable and run it, or unpack the `tar.gz` and run
`EmotionalSense-Metro/EmotionalSense-Metro`. Android: install the APK for your
device's architecture (arm64 or x86_64; allow installs from your browser or file
manager), open it, choose your disc image and press prepare; the game is recompiled
and compiled on the device (it takes several minutes)
and the APK itself carries nothing from the game. See [`docs/android.md`](docs/android.md)
for the Android architecture and what is not in this first Android build (no AI
texture pack, no CHD).

Both **RecompLauncher** and **Quiver Launcher** read the `recomplauncher.json` in
the package: they install the release, ask for your disc, prepare it with the
launcher and start the game. RecompLauncher shows Clazziquai Edition and Black Square
as two games, each with its own disc; they share one install and their saves. The AppImage also carries its update information and
its `.zsync` file is published beside it, so AppImageUpdate and similar tools can
install the next release. A release candidate carries its `-rcN` in the version and
also updates to newer candidates.

**Updates.** A copy downloaded from GitHub asks the releases page once a day whether
there is a newer version and offers it in a dialog on the title screen (*Update* or
*Later*); **Check for updates** in the in-game options asks right away. *Update*
downloads it, checks it against the release's `SHA256SUMS` (an AppImage is updated by
AppImage's own updater, fetched at that moment; on Android the system asks you to
confirm) and the game is recompiled for the new version from the disc data already
extracted (on Android, press *Prepare* and *Install* once after updating). The request carries no data about you. Turn the daily check off in the
launcher's options. Under RecompLauncher or Quiver it never runs: they update the game.

## First use

1. Start the launcher and choose your ISO, CHD, CSO or ZSO (on Android, ISO, CSO or ZSO). It extracts the disc,
   decrypts `EBOOT.BIN`, recompiles the game to C and compiles it with the compiler
   it carries. This happens once (about a minute on a modern machine) and again when
   the launcher or the disc changes.
2. Press **Play**. The language of the launcher follows the system (Portuguese of
   Brazil, English, Spanish, Japanese, Korean); the Spanish, Japanese and Korean
   texts are machine-written and need review by a native speaker.
3. The first start of a new data folder asks for a player name, like the PSP game.
4. Android: the same flow in the native Jetpack Compose launcher; the first preparation takes longer on a phone,
   and after preparation the launcher offers a one-time audio/video calibration prompt. With both discs
   prepared, switch editions in one tap in the launcher (or use the top-center title-screen buttons to swap
   discs or open in-game options); PC changes editions from the title screen's L/R switch inside the same
   window (when both saves exist). Android offers adaptive curved-fan touch controls (with a floating analog
   stick and configurable haptic feedback) or a classic pad, and automatically hides the overlay when a
   physical or built-in gamepad is connected; the AI texture pack is PC-only.

## Where your data lives

- **PC:** in `EmotionalSense-Metro-data/`, beside the program (the AppImage or the `.exe`), so keep it in a
  folder you can write to. Installed by RecompLauncher or Quiver Launcher, it is their `recompdata/` in the
  same folder. What earlier versions kept in `~/.local/share` or `%LOCALAPPDATA%` is moved there on the first
  start; nothing is deleted.
- **Updating by hand (zip or tar.gz):** your saves are inside the program's folder. Do not delete the old folder:
  extract the new version over it, or move `EmotionalSense-Metro-data/` to the new one first.
- **Android:** the app's private data folder; the disc is extracted there after you pick it with the system file picker.

`--data <folder>` chooses another folder. The folder holds the extracted disc, the generated C, the built game,
your PSP save (`ms/PSP/SAVEDATA/ULKS46190<>/SD.BIN` and `ULKS46189<>/SD.BIN`, shared between the two editions),
`launcher.json`, the logs and the crash reports. Black Square's own edition files live
under `editions/bs_kr/`. Nothing is written to the registry, and nothing is sent anywhere.

## Controls

| Keyboard | Controller | PSP |
|---|---|---|
| Arrows | D-pad | D-pad |
| Z / X / A / S | A / B / X / Y | × / ○ / □ / △ |
| Q / W | LB, LT / RB, RT | L / R |
| E / R | LT / RT | analog stick left / right |
| Enter / Backspace | Start / Back | Start / Select |
| Alt+Enter | | borderless full screen <-> window |
| F11 | | full screen at the rate chosen in the launcher <-> window |
| Esc | | on the title screen: quit the game (asks first) |

On the computer each key can be changed: the launcher's **Options > Controls > Keyboard**, or **Keyboard** in the
game's own options (SELECT on the title screen).

In the menus **× (A on an Xbox pad) confirms and ○ (B) cancels**; on a Nintendo controller A confirms and B cancels.
The launcher's **Confirm button** option can fix it to × or ○. It only applies to menus, never to the lanes (the
Korean discs themselves confirm with ○). Quitting from the title screen returns to the launcher.

Android supports **adaptive touch controls** (curved-fan gameplay layouts matching 2B/4B/5B/6B/FX with
lane-color highlights, a floating drag-anywhere analog stick, and screen-aware menu buttons), a refreshed
**classic pad** layout, configurable **haptic feedback**, or a physical/built-in gamepad (which
automatically hides the on-screen overlay).

## Options

Everything is in the launcher's Options screen and saved automatically. The same
options are available in the game menu (SELECT on the title) and the ones that need
a restart are applied by **Restart the game**.

| Option | What it does |
|---|---|
| Language | launcher and in-game prompts: Automatic, Portuguese (Brazil), English, Spanish, Japanese, Korean |
| Theme | the launcher's look: follow the system, the light Clazziquai Edition look or the dark Black Square look |
| Internal resolution | **Automatic** (follows the screen's resolution, up to 4x) or 1x to 8x; 1x is the PSP's 480x272 |
| Window scale / mode | window size and whether the game starts in a window or full screen |
| Frame rate limit | **Auto** follows the screen and smooths the notes when possible (on 60 Hz PC screens too); **Fixed** keeps the original 60 fps; **Unlimited** goes up to the screen's rate; timing and score do not change |
| Speed system | **Original**: the PSP speeds. **Respect**: Auto Velocity, steps of 0.1 from 1.0 to 7.0, the same look at any BPM |
| Fever mode | **Original**: the × button. **Respect**: the Fever starts by itself and the lane keeps your speed (on Black Square, pick a Fever effector with △ on song select: with OFF there is no Fever) |
| Scoring system | **Original**: the PSP score. **Respect**: your judgment percentage out of 1,000,000 |
| Unlock all songs / items | all songs, modes and items; what the game saves while it is on stays unlocked |
| Black Square: wrong-key judgement | **Original** counts the note; **Strict** makes a wrong key a BREAK, as in Black Square Japan |
| Black Square: green notes | **Original** mutes the music when missed; **Normal** makes them ordinary notes |
| Link Disc charts | Clazziquai Edition uses the Link Disc charts from the Black Square disc (needs the Black Square disc prepared) |
| Button symbols | **Auto** follows the controller used last (Xbox until one is seen; PlayStation for PS3/PS4/PS5 pads), or choose PlayStation, Xbox, Steam Deck, Nintendo or Keyboard |
| Confirm button | Automatic (×/A; A on Nintendo), × or ○, in menus, outside a song |
| Audio buffer / score delay | tune the audio prefill and the delay of notes against the music, by ear |
| Calibrate audio & video | built-in audio and video latency calibration plus a playable 4B test pattern (available in the launcher and in-game Options) |
| Touch controls & haptics (Android) | choose adaptive curved-fan controls, classic pad, or hidden, and set button vibration intensity (auto-hides when a gamepad is connected) |
| Texture filter / texture pack | real-time Lanczos filter and the optional AI texture pack (see below) |
| Renderer | Automatic (Vulkan with software fallback), Vulkan or software |

**Link Disc.** With both games prepared, the Black Square's Link Disc mode (the Clazziquai songs on the Black Square
engine) works: pick it in the Black Square title menu or, on Linux and Steam Deck, in either game's title menu.
There is no disc to swap.

### AI texture pack

The optional AI texture pack is built on your computer from your own disc: the
launcher runs the game headless along its dump routes, upscales the textures with
the model you chose and compresses them to BC7. The tools and models are downloaded
on demand; they are not shipped in the package. See [`docs/tex-upscale.md`](docs/tex-upscale.md).
The Android build does not include the AI texture pack.

## If the game crashes

The game writes a report to `<data>/crashes/crash-<date>-<time>.txt` (Black Square:
`<data>/editions/bs_kr/crashes/`) and the launcher then offers to open the folder or
open an issue on GitHub with a short summary filled in. Nothing is sent
automatically: read the report and attach it yourself. It lists the version, the
edition and disc, the game options and what the game was doing; it holds no save,
no disc content and no environment variables, and your home folder appears as `~`.
[`docs/diagnostics.md`](docs/diagnostics.md) describes the report.

## Common problems

- **"Unsupported or unknown disc"**: only the Korean Clazziquai Edition
  (`ULKS-46190`) and Black Square (`ULKS-46189`) are supported for now. Black
  Square Japan is not supported yet.
- **The launcher says the build kit is missing**: the `kit/` folder must stay next
  to the launcher. Do not separate them.
- **No picture or a very slow game**: the game uses Vulkan; update the graphics
  driver. Choose the software renderer as a fallback.
- **Steam Deck: the falling notes shake**: set the screen's refresh rate to 60 Hz (**⋯** button, Performance).
  At 90 Hz the extra frames make the notes shake; turning them off (**Frame rate limit**: 60) stops the shaking, but
  the notes look less smooth because 60 frames do not divide evenly into 90.
- **Choppy or late sound**: run **Calibrate audio & video** from the launcher or in-game Options to measure
  audio and display latency, and tune **Audio buffer**; see [`docs/diagnostics.md`](docs/diagnostics.md).
- **Free space / prepare time**: the extracted disc, generated C and game need
  several hundred MB in the data folder; Android preparation takes minutes on a
  phone. Keep the screen on during preparation.
- **Android: cannot install or update**: allow installs from your browser or file
  manager; the APK is signed by the project's own key (not Google's). Updates need
  the same key, so keep installing the APK from this repository's releases. Decline
  Play Protect's upload scan if it offers one.
- **Save not found after moving**: the save is in the data folder; copy the whole
  folder (or use `--data`). The launcher never writes to a read-only `psp-files/`
  folder.

## Build from source

```bash
git submodule update --init --recursive
cmake -B build -G Ninja && cmake --build build
(cd build && ctest)
python3 -m unittest discover -s launcher/tests
```

The game executable is not built in CI: it needs the player's own disc. The
launcher builds it with `python3 launcher/metro_launcher.py --iso <image> --prepare --data <folder>`
(or with the kit in a release package). Running the launcher from the source
checkout without a kit falls back to CMake and a system compiler.

The launcher package and the kit are assembled by `scripts/make_kit.py` and
`scripts/build_launcher.py`; `scripts/release.sh` prepares a version, and
`.github/workflows/release.yml` builds the packages and drafts the release.

## Third-party code and fonts

- [`psprecomp`](https://github.com/burnermanx/psprecomp) (MIT), the recompiler toolkit and runtime.
- [`stb_truetype.h`](https://github.com/nothings/stb) (Sean Barrett, MIT or public domain), in `third_party/stb/`.
- [Lato](https://www.latofonts.com/) Light and Bold (Lukasz Dziedzic, SIL Open Font License 1.1), in `third_party/lato/` with its
  `OFL.txt`; used for the Supersonic tribute text (see [docs/tribute.md](docs/tribute.md)).
- [Noto Sans](https://github.com/notofonts/latin-greek-cyrillic) Regular and Bold (The Noto Project Authors) and
  [Noto Sans CJK KR](https://github.com/notofonts/noto-cjk) Regular (Adobe), SIL Open Font License 1.1, as subsets (glyphs
  dropped, nothing redrawn) in `third_party/noto/` with both licences and the source URLs and sha256; they draw the text the game
  asks of `sceLibFont` and the host's dialogs (see [docs/options-dialog.md](docs/options-dialog.md)).

Packages also carry the licenses of the tools they run; see
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and `licenses/`.

The project is [MIT](LICENSE).

## AI texture models (downloaded on demand, never shipped)

The optional AI texture pack (`--build-texpack`, see [docs/tex-upscale.md](docs/tex-upscale.md)) downloads these from their official
releases, checks their sha256 and keeps them in `<data>/tools/` on your machine: Real-ESRGAN, realesr-animevideov3 and
realesrgan-ncnn-vulkan (BSD-3-Clause, Xintao Wang); ncnn (BSD-3-Clause, Tencent); ONNX Runtime (MIT, Microsoft);
4xTextureDAT2_otf by Philip Hofmann ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/),
<https://github.com/Phhofm/models>).

Sources, commits and hashes: `third_party/*/SOURCE.txt`.
