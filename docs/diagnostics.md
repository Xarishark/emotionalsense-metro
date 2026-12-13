# Diagnostics: crash and Vulkan reports

What the player can share when something goes wrong. Nothing is sent automatically.

## What the game writes

- **Crash or freeze:** `<data>/crashes/crash-<UTC date>-<time>.txt` (`<data>` is the edition's data folder: the data
  folder for Clazziquai Edition, `<data>/editions/bs_kr` for Black Square). Written by `game/crash.c` on a fatal signal
  (`kind: segv|abort|...`) or when the display stops for 20 s (`kind: hang`; `EMOTIONALSENSE_METRO_HANG_SECONDS`).
  The header has `kind`, `detail`, `time`, `edition`, `disc`, `version`, `psprecomp`, `target`, `os`, `renderer`, `gpu`
  and `options` (only the game's own `EMOTIONALSENSE_METRO_*` options, never other environment variables), followed by
  the guest registers and call stack, the last firmware calls and the last log lines. No save, no disc content, and the
  home folder is printed as `~`. `EMOTIONALSENSE_METRO_CRASH=0` turns it off.
- **Vulkan did not start:** `<data>/logs/renderer.log` (`game/host.c`), written on every start with `result:` equal to
  `vulkan`, `software-fallback` or `failed`.
- Tests: `EMOTIONALSENSE_METRO_CRASH_TEST=segv|abort|guest|hang` makes the game fail after 120 vblanks.

## What the launcher does

After each run the launcher compares `<data>/crashes` with the list from before the run (`metro_launcher.crash_reports`)
and reads `logs/renderer.log` (`renderer_report`, only if newer than the start of the run and not `vulkan`). If there is
something, it opens the report screen, in the launcher's own style (light and dark themes, keyboard and gamepad):

- **Open folder**, **Copy report** (to the clipboard, home folder hidden again), **Open issue on GitHub**, **Close**.
- "Open issue" opens the browser at `https://github.com/burnermanx/emotionalsense-metro/issues/new` with a title and a
  summary (edition, disc, version, system, renderer, GPU, options) filled in; the report itself is attached by the
  player. The repository is still private, so the screen also says to send the copied report to the author another way.
- A freeze report from a run that then ended normally (exit 0) shows no screen. If a crash and a Vulkan report
  both exist, the crash comes first, then the Vulkan one.
- The GUI only; the CLI (`--run`) prints nothing extra and the Android app is not covered yet (it would need the same
  folder listing in the app's UI).

`.github/ISSUE_TEMPLATE/crash.yml` is the form the link points to. Tests: `launcher/tests/test_crash_report.py` and
`TestCrashScreen` in `launcher/tests/test_gui.py`.
