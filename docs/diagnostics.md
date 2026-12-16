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
and reads `logs/renderer.log` (`renderer_report`, only if newer than the start of the run and not `vulkan`). For each new
crash report, and for a Vulkan that did not start, it shows a plain operating-system dialog (`report_dialog`), not a screen
of the launcher: `MessageBoxW` on Windows (Yes/No), `zenity`, else `kdialog`, else `tkinter.messagebox` on Linux. The text
says where the report is, that nothing is sent automatically, and gives `https://github.com/burnermanx/emotionalsense-metro/issues`.
Two choices: **Open folder** (opens the report's folder in the file manager) and **Close**.

- A freeze report from a run that then ended normally (exit 0) shows no dialog. If a crash and a Vulkan report both
  exist, the crash comes first, then the Vulkan one.
- The player attaches the report to the issue; `launcher/metro_launcher.py` also builds a pre-filled `issue_url` and
  `renderer_issue_url` (form `crash.yml`) for tools that want it, but no button opens it.
- The PC GUI only; the CLI (`--run`) prints nothing extra. On Android the launcher shares the `perf.log` and
  `renderer.log` files through the system share sheet (`LogShareProvider`); the crash-report dialog above is not
  in the Android app yet.

`.github/ISSUE_TEMPLATE/crash.yml` is the form the link points to. Tests: `launcher/tests/test_crash_report.py`.
