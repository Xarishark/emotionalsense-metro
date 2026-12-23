#!/usr/bin/env python3
"""EmotionalSense-Metro launcher (window and CLI).

Examples:
    python3 -m launcher                                                 # open the window
    python3 launcher/metro_launcher.py --check-iso /path/to/game.iso   # identify disc
    python3 launcher/metro_launcher.py --iso /path/to/game.iso --prepare --data /tmp/metro
    python3 launcher/metro_launcher.py --run --data /tmp/metro [-- --frames 600]
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
from pathlib import Path
from typing import Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))
import metro_appupdate  # noqa: E402
import metro_config  # noqa: E402
import metro_chd  # noqa: E402
import metro_edition  # noqa: E402
import metro_kit  # noqa: E402
import metro_migrate  # noqa: E402
import metro_pipeline  # noqa: E402
import metro_texdl  # noqa: E402
import metro_texpack  # noqa: E402


ISSUES_URL = "https://github.com/burnermanx/emotionalsense-metro/issues/new"


class ProgressLines:
    """`--progress-lines`: the preparation as `progress <0..1> <step>` lines on
    stdout, the protocol of RecompLauncher/Quiver's window-less setup step."""

    def __init__(self, out=None, lo: float = 0.0, hi: float = 1.0):
        self.out = out or sys.stdout
        self.last = -1.0
        self.lo, self.hi = lo, hi

    def progress(self, f: float, what: str = "") -> None:
        f = max(0.0, min(1.0, f))
        if f - self.last >= 0.005 or f >= 1.0 > self.last:
            self.emit(f, what)

    def emit(self, f: float, what: str) -> None:
        self.last = f
        print(f"progress {self.lo + f * (self.hi - self.lo):.3f} {what}".rstrip(),
              file=self.out, flush=True)


def _open_window(data_dir: Path, jobs: int, update_error: str = "") -> bool:
    """Open the launcher window instead of failing (a frontend started us
    without a disc or before preparation); False when there is no display/Tk."""
    if sys.platform.startswith("linux") and not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
        return False
    try:
        import tkinter  # noqa: F401
        import metro_gui
    except ImportError:
        return False
    metro_gui.run_gui(data_dir, jobs, None, update_error)
    return True


def crash_reports(edata: Path) -> list:
    """The crash/hang reports the game wrote in an edition's data folder, oldest first."""
    return sorted((Path(edata) / "crashes").glob("crash-*.txt"))


_USER_DIR = re.compile(r"(?i)((?:^|[\\/])(?:home|users)[\\/])[^\\/]+")


def scrub_paths(text: str) -> str:
    """Hide the user name in paths (/home/<n>, /Users/<n>, C:\\Users\\<n>) and the home folder itself, as the game's reports do."""
    home = str(Path.home())
    if len(home) >= 3:
        text = text.replace(home, "~").replace(home.replace("\\", "/"), "~")
    return _USER_DIR.sub(lambda m: m.group(1).replace("\\", "/") + "~", text)


def _header(path: Path, limit: int = 0) -> dict:
    """The `key: value` lines at the top of a report (up to the first blank line or [section])."""
    info: dict = {}
    try:
        for n, line in enumerate(Path(path).read_text(encoding="utf-8", errors="replace").splitlines()):
            if limit and n >= limit:
                break
            if line.startswith("[") or not line.strip():
                if info:
                    break
                continue
            k, _, v = line.partition(": ")
            if v and k not in info:
                info[k] = scrub_paths(v)
    except OSError:
        pass
    return info


def crash_summary(path: Path) -> dict:
    """The header fields of a crash report (kind, edition, disc, version, os, renderer, gpu, options...)."""
    return _header(path)


def issue_url(path: Path) -> str:
    """A new-issue URL (crash.yml form) with a short summary filled in. The report is attached by the user; nothing is sent from here."""
    from urllib.parse import quote
    i = crash_summary(path)
    kind = i.get("kind", "crash")
    summary = (f"Kind: {kind} ({i.get('detail', '')})\nEdition: {i.get('edition', '?')} ({i.get('disc', '?')})\n"
               f"Version: {i.get('version', '?')}\nOS: {i.get('os', '?')}\nRenderer: {i.get('renderer', '?')}\nGPU: {i.get('gpu', '?')}\n"
               f"Options: {i.get('options', '')}\nReport file: {path.name} (attached below)")
    return (f"{ISSUES_URL}?template=crash.yml&title={quote('[crash] ' + i.get('edition', '') + ' ' + kind + ' ' + i.get('version', ''))}"
            f"&summary={quote(summary)}")


def renderer_report(edata: Path, since: float = 0.0):
    """After a game run: (path, result) when the game wrote <edata>/logs/renderer.log in this run (newer than `since`) and Vulkan did
    not start (software renderer, or no run with --renderer vulkan); else None."""
    path = Path(edata) / "logs" / "renderer.log"
    try:
        if path.stat().st_mtime < since - 2:
            return None
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines()[:12]:
            if line.startswith("result: "):
                result = line[8:].strip()
                return (path, result) if result.startswith(("software-fallback", "failed")) else None
    except OSError:
        pass
    return None


def renderer_issue_url(path: Path, result: str) -> str:
    """A new-issue URL for a Vulkan that did not start (no form: a plain title and summary). Nothing is sent from here."""
    from urllib.parse import quote
    info = _header(path, 6)
    summary = (f"Vulkan did not start ({result}).\nEdition: {info.get('edition', '?')}\nVersion: {info.get('version', '?')}\n"
               f"Report file: {Path(path).name} (attach it below)\n")
    return f"{ISSUES_URL}?title={quote('[vulkan] did not start ' + info.get('version', ''))}&body={quote(summary)}"


def report_dialog(title: str, text: str, yes_no: str, platform: str = sys.platform, which=shutil.which, run=subprocess.run,
                  tk_ask=None) -> bool:
    """A plain operating-system dialog with two choices; True when the player picked "Open folder" (the first). Windows: MessageBoxW
    (Yes/No, `yes_no` explains them); Linux: zenity, else kdialog, else tkinter's message box. Nothing is sent anywhere."""
    if platform == "win32":
        import ctypes
        return ctypes.windll.user32.MessageBoxW(None, text + "\n\n" + yes_no, title, 0x4 | 0x10 | 0x10000) == 6   # YESNO | ICON_ERROR | TOPMOST; 6 = IDYES
    open_, close = _t("crash.open_folder"), _t("crash.close")
    if which("zenity"):
        return run(["zenity", "--question", "--no-markup", "--title", title, "--text", text, "--ok-label", open_,
                    "--cancel-label", close, "--width", "560"], check=False).returncode == 0
    if which("kdialog"):
        return run(["kdialog", "--title", title, "--yes-label", open_, "--no-label", close, "--yesno", text], check=False).returncode == 0
    if tk_ask is None:
        from tkinter import messagebox
        tk_ask = messagebox.askyesno
    return bool(tk_ask(title, text + "\n\n" + yes_no))


def _t(key: str, **kw) -> str:
    import metro_i18n
    return metro_i18n.t(key, **kw)


def report_dialogs(edata: Path, code: int, before: set, started: float, dialog=None, opener=None) -> int:
    """After a game run: one dialog for a new crash report (a freeze report from a run that then ended normally is no crash) and one for
    a Vulkan that did not start. "Open folder" opens the report's folder. Returns how many dialogs were shown."""
    dialog = dialog or report_dialog
    if opener is None:
        import metro_gui
        opener = metro_gui.open_folder
    shown = []
    new = [p for p in crash_reports(edata) if p not in before]
    if new and not (code == 0 and crash_summary(new[-1]).get("kind") == "hang"):
        shown.append(("crash", new[-1]))
    found = renderer_report(edata, started)
    if found:
        shown.append(("renderer", found[0]))
    for kind, path in shown:
        folder = path.parent
        body = _t("crash.body" if kind == "crash" else "renderer.body", file=path.name, folder=str(folder))
        if dialog(_t("crash.title" if kind == "crash" else "renderer.title"), body + "\n\n" + ISSUES_URL[:-4], _t("crash.yesno")):
            try:
                opener(folder)
            except OSError:
                pass
    return len(shown)


REBUILD_STEPS = ("check", "decrypt", "toolkit", "recomp", "compile")   # from the disc already extracted: no image


def stale_editions(data_dir: Path) -> list:
    """Built editions whose build is another version's (the program was updated), or an older kind of build (the executable that
    Windows ran before the shell): rebuilt before they run, from the disc already extracted."""
    out = []
    for k, e in metro_edition.EDITIONS.items():
        if not e.supported:
            continue
        built = metro_config.game_binary(data_dir, k).is_file()
        old_exe = (metro_edition.edition_dir(Path(data_dir), k) / "game" / metro_config.GAME_BIN).is_file()
        if not (built or old_exe):
            continue
        opts = metro_pipeline.PipelineOptions(iso=Path("."), data_dir=data_dir, edition=k)
        try:
            meta = json.loads(metro_pipeline.Pipeline(opts).prepared_file.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            continue
        if not built or meta.get("version") != metro_pipeline.VERSION:
            out.append(k)
    return out


def rebuild(data_dir: Path, edition: str, jobs: int, log, progress, cancelled=lambda: False) -> None:
    opts = metro_pipeline.PipelineOptions(iso=Path("."), data_dir=data_dir, edition=edition, jobs=jobs)
    metro_pipeline.Pipeline(opts, log=log, progress=progress, cancelled=cancelled).run(only=list(REBUILD_STEPS))


def rebuild_kept(data_dir: Path, jobs: int, log, progress) -> list:
    """`--prepare` without a disc image, for a frontend: every game whose disc is already extracted is brought up to this version, with
    no window. Returns the editions that are ready; [] when nothing was kept (the caller then asks for the disc)."""
    stale, kept = stale_editions(data_dir), []
    for k in (k for k, e in metro_edition.EDITIONS.items() if e.supported):
        edata = metro_edition.edition_dir(Path(data_dir), k)
        done = metro_pipeline.Pipeline(metro_pipeline.PipelineOptions(iso=Path("."), data_dir=data_dir, edition=k)).is_prepared()
        # .extracted.json is written last: without it the extraction was cut short
        whole = (edata / ".extracted.json").is_file() and (edata / "disc/PSP_GAME/SYSDIR/EBOOT.BIN").is_file()
        if done or k in stale or whole:
            kept.append((k, done))
    todo = [k for k, done in kept if not done]
    for i, k in enumerate(todo):
        rebuild(data_dir, k, jobs, log, lambda f, s, i=i: progress((i + f) / len(todo), s))
    for k, _done in kept:
        metro_config.mark_prepared(data_dir, k)
    return [k for k, _done in kept]


def update_and_restart(data_dir: Path, open_launcher=None) -> int:
    try:
        shown = [-1]

        def progress(f: float) -> None:
            if int(f * 10) != shown[0]:
                shown[0] = int(f * 10)
                print(f"Updating: {shown[0] * 10}%", flush=True)
        print("Downloading the update", flush=True)
        cmd = metro_appupdate.apply(data_dir, metro_pipeline.VERSION, progress)
    except (metro_appupdate.UpdateError, metro_texdl.TexPackError, OSError, ValueError) as e:
        print(f"error: the update failed, nothing was changed: {e}", file=sys.stderr)
        if open_launcher:               # "Update" closed the game: say why on screen, not only on a console nobody sees
            open_launcher(str(e))
        return 1
    metro_appupdate.restart(cmd + sys.argv[1:])
    return 0


def other_games(data_dir: Path, edition: str) -> tuple:
    """(edition data, game) of every ready edition but `edition`: the texture pack and its upscaler cover them all."""
    return tuple((metro_edition.edition_dir(data_dir, k), metro_config.game_binary(data_dir, k))
                 for k in metro_config.ready_editions(data_dir) if k != edition)


def run_game(data_dir: Path, cfg: dict, extra_args: list, call=subprocess.call, calibrate: bool = False,
             open_launcher=None) -> int:
    """Runs the game. Its in-game "Restart the game" (exit code 76) starts it again with launcher.json read afresh, so the options
    changed in the game apply; "Open the launcher" (75) ends here, which is the CLI's way of opening it."""
    cmd_extra = list(extra_args)
    if calibrate and "--calibrate" not in cmd_extra:
        cmd_extra.append("--calibrate")
    for k in stale_editions(data_dir):
        print(f"The program was updated: recompiling {metro_edition.short_name(k)} (a few minutes)", flush=True)
        try:
            rebuild(data_dir, k, os.cpu_count() or 4, print, lambda f, s: None)
        except metro_pipeline.PipelineError as e:
            print(f"error: {e}", file=sys.stderr)
            return 1
    restarted = False
    while True:
        metro_appupdate.start(data_dir, cfg, metro_pipeline.VERSION, log=lambda s: print(s, file=sys.stderr))
        # the background upscaler lives exactly as long as this game process (every restart, exception and Ctrl+C included)
        auto = metro_texpack.start_auto(metro_edition.edition_dir(data_dir, cfg["edition"]), metro_config.game_binary(data_dir, cfg["edition"]),
                                        cfg, log=lambda s: print(s, file=sys.stderr, flush=True), others=other_games(data_dir, cfg["edition"]))
        try:
            rc = call(metro_config.build_launch_cmd(data_dir, cfg, cmd_extra),
                      env=metro_config.build_run_env(cfg, calibrate=calibrate, restarted=restarted))
        finally:
            if auto:
                auto.stop()
        if rc == metro_config.GAME_EXIT_UPDATE:
            return update_and_restart(data_dir, open_launcher)
        if rc == metro_config.GAME_EXIT_OPEN_LAUNCHER and open_launcher:
            open_launcher()         # under a frontend there was no window to come back to, and players opened the program by hand
        if rc != metro_config.GAME_EXIT_RESTART:
            return 0 if rc == metro_config.GAME_EXIT_OPEN_LAUNCHER else rc
        restarted = True
        cfg = metro_config.load_config(data_dir)
        cmd_extra = []


def _texpack(data_dir: Path, args, progress=None) -> int:
    """`--build-texpack` / `--process-texqueue`. With `progress` (a frontend's preparation) stdout is left to its lines."""
    out = sys.stderr if progress else sys.stdout
    cfg = _apply_cli_overrides(metro_config.load_config(data_dir), args)
    edata = metro_edition.edition_dir(data_dir, args.edition)
    exe = metro_config.game_binary(data_dir, args.edition)
    if not exe.is_file():
        print(f"error: game binary not found at {exe}; run with --iso <image> --prepare first", file=sys.stderr)
        return 1
    stop = threading.Event()
    signal.signal(signal.SIGINT, lambda *_: stop.set())   # Ctrl-C cancels at the next step; finished work is kept
    try:
        job = metro_texpack.Job(edata, exe, cfg["tex_model"], progress=progress or (lambda f: print(f"[{f * 100:3.0f}%]", file=out, flush=True)),
                                step=lambda s: print(f"== {s}", file=out, flush=True), cancelled=stop.is_set,
                                log=lambda s: print(s, file=out, flush=True), edition=args.edition)
    except metro_texpack.TexPackError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    print(f"{cfg['tex_model']}: {metro_texpack.dump_estimate_text(cfg['tex_model'])}", file=out)
    print(metro_texdl.ATTRIBUTION, file=out)
    try:
        n = job.run() if args.build_texpack else job.run_queue()
        print(json.dumps({"textures": n, "pack": metro_texpack.pack_textures(edata, cfg["tex_model"]), "model": cfg["tex_model"]}), file=out)
        return 0
    except metro_texdl.Cancelled:
        print("cancelled (finished steps are kept; run again to resume)", file=sys.stderr)
        return 130
    except Exception as e:
        print(f"error: {e}", file=sys.stderr)
        return 1


def _own_data(asked: Optional[Path], data_dir: Path) -> bool:
    """The player's real folder (ours or a frontend's), not one chosen by hand for a test or a script."""
    if not metro_config.packaged() or os.environ.get("EMOTIONALSENSE_METRO_DATA", "").strip():
        return False
    if asked is None:
        return True
    frontend = [metro_config.app_dir() / metro_config.FRONTEND_DIR]
    if os.environ.get("RECOMPLAUNCHER_DATA"):
        frontend.append(Path(os.environ["RECOMPLAUNCHER_DATA"]))
    return any(Path(data_dir).resolve() == f.resolve() for f in frontend)


def _settle_data(data_dir: Path, quiet: bool) -> bool:
    """Before anything reads the data folder: it must be writable, holds the caches, and takes what older versions kept
    in the user's folder. False (with the reason shown) when it cannot be written: never a silent fall back."""
    if data_dir.resolve() == (metro_config.app_dir() / metro_config.FRONTEND_DIR).resolve():
        os.environ.setdefault("RECOMPLAUNCHER_DATA", str(data_dir))    # a managed install: no self-update, here or in the game
    env = metro_config.cache_env(data_dir)
    try:
        metro_migrate.migrate(data_dir, log=lambda s: print(s, file=sys.stderr))   # before anything is made in it
        for d in (data_dir, Path(env["TMPDIR"]), Path(env["XDG_CACHE_HOME"])):
            d.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=data_dir, prefix=".w-"):
            pass
    except OSError as e:
        import metro_i18n
        if isinstance(e, metro_migrate.MigrateError):
            text = metro_i18n.t("data.move_failed", old=str(e.src), path=str(data_dir), error=str(e))
        else:
            text = metro_i18n.t("data.not_writable", path=str(data_dir), error=str(e))
        print(f"error: {text}", file=sys.stderr)
        if not quiet:
            try:
                import tkinter
                from tkinter import messagebox
                root = tkinter.Tk()
                root.withdraw()
                messagebox.showerror("EmotionalSense-Metro", text)
                root.destroy()
            except Exception:       # noqa: BLE001  no Tk or no display: the message above is all there is
                pass
        return False
    os.environ.update(env)
    tempfile.tempdir = env["TMPDIR"]
    return True


def _disc(text: str) -> tuple:
    """`--disc ce_kr=<image>`: one argument, so a frontend can leave out the games the player did not choose a disc for."""
    key, sep, image = text.partition("=")
    if key not in metro_edition.EDITIONS or not sep or not image:
        raise argparse.ArgumentTypeError(f"expected EDITION=IMAGE, with EDITION one of {', '.join(sorted(metro_edition.EDITIONS))}")
    return key, Path(image)


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="emotionalsense-metro-launcher",
        description="EmotionalSense-Metro launcher and ISO -> native binary pipeline (CE-KR / ULKS-46190).",
    )
    p.add_argument("--iso", type=Path, help="Path to player's disc image (ISO/CHD/CSO/ZSO, read-only)")
    p.add_argument("--disc", type=_disc, action="append", default=None, metavar="EDITION=IMAGE",
                   help="with --prepare: the disc image of that edition (as --iso with --edition), once per game; another game's disc is refused")
    p.add_argument("--data", type=Path, default=None, help="Data directory (default: beside the program; the frontend's recompdata when there is one)")
    p.add_argument("--kit", type=Path, default=None, help="Build kit directory (default: next to the launcher or <repo>/kit)")
    p.add_argument("--progress-lines", action="store_true",
                   help="with --prepare: print 'progress <0..1> <step>' lines on stdout for a frontend")
    p.add_argument("--selftest", action="store_true",
                   help="compile and run the runtime selftest with the kit (no disc needed)")
    p.add_argument("--edition", default=None, choices=sorted(metro_edition.EDITIONS),
                   help="Edition to run or build (default: the one in launcher.json; --prepare takes it from the disc)")
    p.add_argument("--prepare", action="store_true", help="Run full ISO -> build pipeline (CLI); the edition is read from the disc")
    p.add_argument("--run", action="store_true", help="Run the prepared game")
    p.add_argument("--check-iso", type=Path, metavar="IMAGE", help="Inspect ISO/CHD/CSO/ZSO without extracting")
    p.add_argument("--status", action="store_true", help="Print preparation status for --data")
    p.add_argument("--jobs", "-j", type=int, default=os.cpu_count() or 4, help="Parallel build jobs")
    p.add_argument("--force", action="store_true", help="Re-run extraction and decryption steps")
    p.add_argument("--pspdecrypt", type=Path, default=None, help="Path to pspdecrypt executable (GPL-3.0)")
    p.add_argument("--allegrexrecomp", type=Path, default=None, help="Path to allegrexrecomp executable")
    p.add_argument("--shots", type=Path, metavar="DIR",
                   help="Write screenshots of every screen in both themes to DIR (no display needed) and exit")
    p.add_argument("--smoke", action="store_true", help="Open the window, press a few keys, close it (needs a display)")

    # Host options supported by game/host.c
    p.add_argument("--renderer", choices=metro_config.RENDERER_VALUES, default=None, help="Renderer backend")
    p.add_argument("--scale", type=int, choices=range(0, 9), default=None, help="Window scale (0=auto, 1..8)")
    p.add_argument("--internal-scale", type=int, choices=range(0, 9), default=None, help="Internal scale (1..8, 0 = by the screen)")
    p.add_argument("--fullscreen", choices=metro_config.FULLSCREEN_VALUES, default=None, help="Window mode")
    p.add_argument("--fps", type=int, default=None, help="FPS limit (0=default)")
    p.add_argument("--verbose", action="store_true", default=None, help="Enable verbose game log")
    p.add_argument("--perf", action="store_true", default=None, help="Enable performance log")
    p.add_argument("--trace-audio", action="store_true", default=None, help="Enable audio trace")
    p.add_argument("--speed", choices=metro_config.RESPECT_VALUES, default=None,
                   help="Auto Velocity: BPM-normalized lane speed, 0.1 steps via L/R (Club Tour stays original)")
    p.add_argument("--fever", choices=metro_config.RESPECT_VALUES, default=None,
                   help="Clazziquai Edition: Auto Fever and no lane speed-up in Fever (Club Tour stays original; Black Square always original)")
    p.add_argument("--score", choices=metro_config.RESPECT_VALUES, default=None,
                   help="Respect 1,000,000-point score (Club Tour stays original)")
    p.add_argument("--judgment", choices=metro_config.JUDGMENT_VALUES, default=None,
                   help="Judgment windows: the disc's (original) or a wider MAX 100%% (respect, default; Club Tour stays original)")
    p.add_argument("--unlock-all", choices=metro_config.UNLOCK_VALUES, default=None,
                   help="Unlock all songs, modes and items without overwriting records (default: on)")
    p.add_argument("--key-match", choices=metro_config.BS_PLAY["key_match"], default=None,
                   help="Black Square: strict judgement, a wrong key at a note's time is a BREAK (default: strict)")
    p.add_argument("--green-notes", choices=metro_config.BS_PLAY["green_notes"], default=None,
                   help="Black Square: green notes become ordinary notes and never mute the music (default: normal)")
    p.add_argument("--link-charts", choices=metro_config.UNLOCK_VALUES, default=None,
                   help="Clazziquai Edition: use the Link Disc charts of the Black Square disc (default: on)")
    p.add_argument("--app-update-check", choices=metro_config.UNLOCK_VALUES, default=None,
                   help="Look for a newer release once a day and say so on the title screen (default: on; never under RecompLauncher or Quiver)")
    p.add_argument("--buttons", choices=metro_config.BUTTONS_VALUES, default=None,
                   help="Button glyph style in menus (default: auto = the controller used last; Vulkan renderer only)")
    p.add_argument("--confirm", choices=metro_config.CONFIRM_VALUES, default=None,
                   help="Menu confirm button outside active song (default: original)")
    p.add_argument("--high-fps", default=None,
                   help="High-FPS lane extrapolation: auto, off, on, or Hz > 60 (default: auto)")
    p.add_argument("--vrr", choices=metro_config.VRR_VALUES, default=None,
                   help="Variable refresh rate (G-Sync, FreeSync): auto (detected where the system says; not on Windows), on, off (default: auto)")
    p.add_argument("--tex-pack", default=None,
                   help="Texture pack: auto (on when <data>/texpack has one), on, off, or custom directory (default: auto)")
    p.add_argument("--tex-filter", choices=metro_config.TEX_FILTER_VALUES, default=None,
                   help="Real-time 4x texture filter (default: off; Vulkan only)")
    p.add_argument("--tex-model", choices=metro_config.TEX_MODEL_VALUES, default=None,
                   help="AI upscaler model for --build-texpack / --process-texqueue: avideo4 (any Vulkan GPU) or dat2 (CUDA/DirectML, else CPU) (default: avideo4)")
    p.add_argument("--texpack-auto", choices=("on", "off"), default=None,
                   help="Upscale the textures the game queues while it runs, outside songs only (default: on; needs the pack built and the tools downloaded)")
    p.add_argument("--audio-buf", default=None,
                   help="Audio prefill/device buffer: auto (32 ms), low (16 ms), normal, high (40 ms), or 5..100 ms")
    p.add_argument("--audio-offset", type=int, default=None, metavar="MS",
                   help="Score delay vs the music in ms, -200..300 (default 0; positive when the sound arrives late)")
    p.add_argument("--video-offset", type=int, default=None, metavar="MS",
                   help="Visual note shift in ms, -200..200 (default 0; compensates display latency)")
    p.add_argument("--calibrate", action="store_true",
                   help="Launch directly into the in-engine Audio/Video calibration flow")
    p.add_argument("--build-texpack", action="store_true",
                   help="Build the AI texture pack from your disc (downloads the --tex-model tools and model, runs the game "
                        "headless along scripts/dump/, upscales, compresses to BC7; resumable, Ctrl-C cancels)")
    p.add_argument("--process-texqueue", action="store_true",
                   help="Upscale the textures the game queued in <data>/texqueue/ into <data>/texpack/ (resumable)")
    p.add_argument("--theme", choices=metro_config.THEME_VALUES, default=None,
                   help="Launcher look: system (the OS's light/dark), light (Clazziquai) or dark (Black Square); saved in launcher.json")
    p.add_argument("--language", choices=metro_config.LANGUAGE_VALUES, default=None,
                   help="Launcher language: auto (the system's), en, pt-BR, es, ja or ko; saved in launcher.json")
    p.add_argument("--version", "-V", action="store_true", help="Print launcher version")
    return p


def _split_extra(argv: list[str]) -> tuple[list[str], list[str]]:
    if "--" in argv:
        idx = argv.index("--")
        return argv[:idx], argv[idx + 1:]
    return argv, []


def _apply_cli_overrides(cfg: dict, args: argparse.Namespace) -> dict:
    merged = dict(cfg)
    if args.edition is not None:
        merged["edition"] = args.edition
    for key in ("renderer", "scale", "internal_scale", "fullscreen", "fps", "verbose", "perf", "trace_audio",
                *metro_config.RESPECT_KEYS, "unlock_all", *metro_config.BS_PLAY, "link_charts", "buttons", "confirm", "high_fps", "vrr",
                "tex_pack", "tex_filter", "tex_model", "texpack_auto", "audio_buf", "audio_offset", "video_offset", "theme", "language", "app_update_check"):
        val = getattr(args, key)
        if val is not None:
            merged[key] = val
    return metro_config.validate_config(merged)


def main(argv: Optional[list[str]] = None) -> int:
    raw = list(sys.argv[1:] if argv is None else argv)
    own_args, extra_args = _split_extra(raw)
    args = build_parser().parse_args(own_args)

    if args.version:
        print(f"emotionalsense-metro-launcher {metro_pipeline.VERSION}")
        return 0

    if args.selftest:
        kit_dir = args.kit or metro_kit.default_kit_dir()
        try:
            metro_kit.selftest(kit_dir, args.jobs)
        except Exception as e:
            print(f"selftest failed: {e}", file=sys.stderr)
            return 1
        print("selftest OK")
        return 0

    if args.disc is not None:
        args.edition, args.iso = args.disc[0]

    data_dir = args.data if args.data is not None else metro_config.default_data_dir()
    if not (args.check_iso or args.shots or args.smoke) and _own_data(args.data, data_dir):
        if not _settle_data(data_dir, quiet=args.progress_lines):
            return 1
    _kit = args.kit or metro_kit.default_kit_dir()
    metro_chd.set_libchdr_dir(_kit if _kit.exists() else None)
    if args.edition is None and not args.prepare:        # the default edition: the saved one, if it is ready
        args.edition = metro_config.settle_edition(data_dir, metro_config.load_config(data_dir))["edition"]

    if args.check_iso is not None:
        try:
            sfo, ed = metro_pipeline.inspect_image(args.check_iso)
        except Exception as e:
            print(f"error: {e}", file=sys.stderr)
            return 1
        print(f"TITLE: {sfo.get('TITLE', '?')}")
        print(f"DISC_ID: {sfo.get('DISC_ID', '?')}")
        print(f"DISC_VERSION: {sfo.get('DISC_VERSION', '?')}")
        print(f"EDITION: {ed.key if ed else 'unsupported'}")
        return 0 if (ed is not None and ed.supported) else 1

    if args.status:
        edata = metro_edition.edition_dir(data_dir, args.edition)
        exe = metro_config.game_binary(data_dir, args.edition)
        prep = edata / "prepared.json"
        info = {
            "data_dir": str(edata),
            "edition": args.edition,
            "binary_exists": exe.is_file(),
            "binary": str(exe),
            "prepared": prep.is_file(),
        }
        if prep.is_file():
            try:
                info["prepared_meta"] = json.loads(prep.read_text(encoding="utf-8"))
            except (OSError, ValueError):
                pass
        print(json.dumps(info, indent=2, sort_keys=True))
        return 0

    if (args.process_texqueue or args.build_texpack) and not args.prepare:    # with --prepare it runs after it
        return _texpack(data_dir, args)

    if args.prepare:
        import metro_i18n
        metro_i18n.set_language(args.language or metro_config.load_config(data_dir)["language"])
        lines = ProgressLines(hi=0.5 if args.build_texpack else 1.0) if args.progress_lines else None

        def textures(lo: float = 0.5, hi: float = 1.0) -> None:     # optional: a failure is reported and never fails the preparation
            if args.build_texpack:
                _texpack(data_dir, args, ProgressLines(lo=lo, hi=hi).progress if lines else None)

        log = (lambda s: print(s, file=sys.stderr)) if lines else print
        prog = lines.progress if lines else (lambda f, s: None)
        ready = []
        if args.iso is None and lines and args.edition is None:
            try:
                ready = rebuild_kept(data_dir, args.jobs, log, prog)
            except Exception as e:
                print(f"error: {e}", file=sys.stderr)
                return 1
        if ready:
            lines.emit(1.0, "done")
            for i, args.edition in enumerate(ready):
                textures(0.5 + 0.5 * i / len(ready), 0.5 + 0.5 * (i + 1) / len(ready))
            args.edition = metro_config.load_ready(data_dir)["edition"]
            if not args.run:
                return 0
        elif args.iso is None:
            if args.edition is None:
                args.edition = metro_config.settle_edition(
                    data_dir, metro_config.load_config(data_dir))["edition"]
            prep_opts = metro_pipeline.PipelineOptions(
                iso=Path("."), data_dir=data_dir, edition=args.edition, jobs=args.jobs,
                force=args.force, pspdecrypt=args.pspdecrypt,
                allegrexrecomp=args.allegrexrecomp, kit_dir=args.kit)
            prep = (metro_pipeline.Pipeline(prep_opts, log=log, progress=prog)
                    if lines else metro_pipeline.Pipeline(prep_opts))
            if prep.is_prepared():
                metro_config.mark_prepared(data_dir, args.edition, done=True)
                if lines:
                    lines.emit(1.0, "done")
                textures()
                if not args.run:
                    return 0
            else:
                if _open_window(data_dir, args.jobs):
                    return 0 if prep.is_prepared() else 2
                print("error: --prepare requires --iso <disc_image>", file=sys.stderr)
                return 2
        else:
            todo = []
            for edition, iso in args.disc or [(args.edition, args.iso)]:    # every disc is checked before any is prepared
                try:
                    _sfo, ed = metro_pipeline.inspect_image(iso)
                except Exception as e:
                    if args.disc and lines:
                        print(f"wrong-input {edition} {e}", flush=True)
                    print(f"error: {e}", file=sys.stderr)
                    return 1
                if args.disc and (ed is None or ed.key != edition):
                    want = metro_edition.EDITIONS[edition]
                    why = f"This is {ed.title if ed else _sfo.get('TITLE', 'another disc')}. Choose {want.title}, {want.disc_id} version {want.disc_version}."
                    if lines:           # RecompLauncher asks for that file again (the input's id is the edition's key)
                        print(f"wrong-input {edition} {why}", flush=True)
                    print(f"error: {why}", file=sys.stderr)
                    return 1
                if edition is None:
                    if ed is None or not ed.supported:
                        print(f"error: {iso} is not a supported disc (see --check-iso)", file=sys.stderr)
                        return 1
                    edition = ed.key
                todo.append((edition, iso))
            for i, (args.edition, iso) in enumerate(todo):
                opts = metro_pipeline.PipelineOptions(
                    iso=iso,
                    data_dir=data_dir,
                    edition=args.edition,
                    jobs=args.jobs,
                    force=args.force,
                    pspdecrypt=args.pspdecrypt,
                    allegrexrecomp=args.allegrexrecomp,
                    kit_dir=args.kit,
                )
                try:
                    share = lambda f, s, i=i: prog((i + f) / len(todo), s)
                    pipe = metro_pipeline.Pipeline(opts, log=log, progress=share) if lines else metro_pipeline.Pipeline(opts)
                    exe = pipe.run()
                except Exception as e:
                    print(f"error: {e}", file=sys.stderr)
                    return 1
                saved = metro_config.load_config(data_dir)
                cfg = _apply_cli_overrides(saved, args)
                # the only game ready is the default; with two, the saved choice stays
                cfg["edition"] = args.edition if len(metro_config.ready_editions(data_dir)) == 1 else saved["edition"]
                metro_config.save_config(data_dir, cfg)
                print(f"Prepared: {exe}", file=sys.stderr if lines else sys.stdout)
            for i, (args.edition, _iso) in enumerate(todo):
                textures(0.5 + 0.5 * i / len(todo), 0.5 + 0.5 * (i + 1) / len(todo))
            if not args.run:
                return 0

    if args.run or args.calibrate:
        cfg = _apply_cli_overrides(metro_config.load_config(data_dir), args)
        exe = metro_config.game_binary(data_dir, cfg["edition"])
        if not exe.is_file() and cfg["edition"] not in stale_editions(data_dir):   # an older build is rebuilt by run_game, not asked for again
            if _open_window(data_dir, args.jobs):
                return 0
            print(f"error: game binary not found at {exe}; run with --iso <image> --prepare first", file=sys.stderr)
            return 2
        return run_game(data_dir, cfg, extra_args, calibrate=args.calibrate,
                        open_launcher=lambda error="": _open_window(data_dir, args.jobs, error))

    if args.shots is not None:
        import metro_gui
        files = metro_gui.shots(args.shots, data_dir, langs=sorted({"en", metro_config.load_config(data_dir)["language"]} - {"auto"}))
        print(f"{len(files)} screenshots in {args.shots}")
        return 0

    # Default: the window. A theme or language given here is kept, like the options.
    if args.theme is not None or args.language is not None:
        metro_config.save_config(data_dir, _apply_cli_overrides(metro_config.load_config(data_dir), args))
    try:
        import metro_gui
        if args.smoke:
            return metro_gui.smoke(data_dir)
        return metro_gui.run_gui(data_dir, args.jobs, args.iso)
    except ImportError as e:        # tkinter or Pillow missing
        print(f"The window needs Tk and Pillow ({e}). Use the command line (--help).", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
