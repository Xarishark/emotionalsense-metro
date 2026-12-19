# devbridge: remote tests on the Steam Deck (development only)

`scripts/devbridge.py` sends a build to another device over SSH + rsync, starts the game there, and brings logs back in a form an AI
(or you) can read. Python stdlib only; uses the system `ssh` and `rsync`. Nothing runs on the device besides what SteamOS already has.
It is a developer tool: it is not part of releases or the launcher.

**Legal.** The data pushed (`disc/`, `module/`, `ms/`, the game binary) is derived from your own game and goes only to your own
device. Nothing is sent to any external service, and nothing is committed. By default only LAN hosts are accepted (RFC1918,
`.local`, loopback, link-local); anything else needs `--allow-remote`. Use a **copy** of the data (never your real save folder).

## One-time setup on the Deck (Desktop mode)
```
passwd                          # set a password (needed once for ssh-copy-id)
sudo systemctl enable --now sshd
```
On the PC: `ssh-keygen -t ed25519` (if needed), `ssh-copy-id deck@steamdeck.local`. devbridge uses keys only (`BatchMode`), never a password.

## Flow
```
scripts/devbridge.py pair deck@steamdeck.local      # checks key, SDL2, Vulkan, glibc; saves ~/.config/emotionalsense-metro/devbridge.json
scripts/devbridge.py push --data <copy of the launcher data> [--pack texpack.bin] [--build sniper]
scripts/devbridge.py install-shortcut               # once, for Game mode
scripts/devbridge.py run [--mode desktop|game] -- --renderer vulkan --high-fps auto --verbose
scripts/devbridge.py status | tail [-f] | stop
scripts/devbridge.py logs                           # -> ~/.cache/metro-study/remote/<host>/<date-time>/ (session.json, game.out, logs/)
```
Linux plays through the shell (round 47): `push` sends `bin/libmetro_game_<edition>.so` (the default is `<data>/game/`, `METRO_EDITION` picks the edition) and `bin/emotionalsense-metro-shell` (from `<data>/shell/`, or beside `--game`'s `../shell/`), and `run-dev.sh` opens the shell with the options after `--`.
With `<data>/editions/bs_kr/game/libmetro_game_bs_kr.so` present, `push` also sends Black Square and `run-dev.sh` starts both games
with the title switch. `next-run.env` (optional, on the device) holds `export` lines for options the launcher passes only in the
environment, such as `EMOTIONALSENSE_METRO_SON_OF_SUN_FULL=1`. Everything lives under `~/emotionalsense-metro-dev/` on the device (`bin/`, `data/`, `run-dev.sh`, `next-run.args`, `game.out`,
`run.pid`, `run.exit`). `push` is incremental (`rsync --partial`). A `module -> disc` link is recreated, not duplicated.

`session.json` has device, OS, glibc, GPU, build commit, mode, options, start/end, exit code, average and minimum FPS (`shown/s` of
the perf log, so it needs `--perf`/`--verbose` and a real renderer; the `null` renderer shows none) and the last error lines.

## Modes
- **Desktop**: `run` starts `run-dev.sh` with `systemd-run --user` (falls back to `nohup`), using the session's `DISPLAY`.
- **Game (gamescope)**: `install-shortcut` writes `run-dev.sh` and registers it as the non-Steam game "EmotionalSense-Metro (dev)":
  with Steam closed it edits `shortcuts.vdf` (backup `.bak-<time>` first); with Steam open it uses `steamos-add-to-steam`. The id
  (`crc32("exe"+name) | 0x80000000`, id64 `(id << 32) | 0x02000000`) goes into the profile. `run --mode game` writes `next-run.args`
  and runs `steam -ifrunning steam://rungameid/<id64>` through the user session bus; the game opens in gamescope like any game,
  with the Steam overlay and controls. `stop` kills the runner (Steam returns to the library).
- `run` without `--mode` detects gamescope (`gamescope` process or `GAMESCOPE_WAYLAND_DISPLAY` in the user environment).
- If Steam refuses the remote `rungameid`, `run` says so; press Play on the shortcut in the Deck's library (options are already in
  `next-run.args`) and use `status`/`logs` as usual. This is the manual fallback.

## glibc and `--build sniper`
A binary built on a recent PC may need a newer glibc than SteamOS has (the dev machine here produced one needing 2.43). `push`
checks `objdump -T` against the device and refuses with a message. `push --build sniper` rebuilds the tree in the Steam Runtime
"sniper" SDK container (`podman` or `docker`; image `registry.gitlab.steamos.cloud/steamrt/sniper/sdk`, pulled on first use) into
`~/.cache/metro-study/devbridge-build/`, using `<data>/gen`. Set `METRO_EDITION` for other editions.

## Tests
`python3 -m unittest launcher.tests.test_devbridge` (no network). End to end without sshd: `pair <name> --transport local --remote <dir>`
runs the same commands through `sh -c` instead of `ssh`.

Not implemented: on-device app, Android (use adb), Windows remote (Windows OpenSSH should work with the same idea; untested).
