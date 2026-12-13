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
import signal
import subprocess
import sys
import threading
from pathlib import Path
from typing import Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))
import metro_config  # noqa: E402
import metro_edition  # noqa: E402
import metro_pipeline  # noqa: E402
import metro_texdl  # noqa: E402
import metro_texpack  # noqa: E402


def run_game(data_dir: Path, cfg: dict, extra_args: list, call=subprocess.call) -> int:
    """Runs the game. Its in-game "Restart the game" (exit code 76) starts it again with launcher.json read afresh, so the options
    changed in the game apply; "Open the launcher" (75) ends here, which is the CLI's way of opening it."""
    while True:
        # the background upscaler lives exactly as long as this game process (every restart, exception and Ctrl+C included)
        auto = metro_texpack.start_auto(metro_edition.edition_dir(data_dir, cfg["edition"]), metro_config.game_binary(data_dir, cfg["edition"]),
                                        cfg, log=lambda s: print(s, file=sys.stderr, flush=True))
        try:
            rc = call(metro_config.build_run_cmd(data_dir, cfg, extra_args), env=metro_config.build_run_env(cfg))
        finally:
            if auto:
                auto.stop()
        if rc != metro_config.GAME_EXIT_RESTART:
            return 0 if rc == metro_config.GAME_EXIT_OPEN_LAUNCHER else rc
        cfg = metro_config.load_config(data_dir)
        extra_args = []


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="emotionalsense-metro-launcher",
        description="EmotionalSense-Metro launcher and ISO -> native binary pipeline (CE-KR / ULKS-46190).",
    )
    p.add_argument("--iso", type=Path, help="Path to player's disc image (ISO/CHD/CSO/ZSO, read-only)")
    p.add_argument("--data", type=Path, default=None, help="Data directory (default: ~/.local/share/emotionalsense-metro)")
    p.add_argument("--edition", default=None, choices=sorted(metro_edition.EDITIONS),
                   help="Edition to run or build (default: the one in launcher.json; --prepare takes it from the disc)")
    p.add_argument("--prepare", action="store_true", help="Run full ISO -> build pipeline (CLI); the edition is read from the disc")
    p.add_argument("--run", action="store_true", help="Run prepared emotionalsense-metro binary")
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
    p.add_argument("--internal-scale", type=int, choices=range(1, 9), default=None, help="Internal scale (1..8)")
    p.add_argument("--fullscreen", choices=metro_config.FULLSCREEN_VALUES, default=None, help="Window mode")
    p.add_argument("--fps", type=int, default=None, help="FPS limit (0=default)")
    p.add_argument("--verbose", action="store_true", default=None, help="Enable verbose game log")
    p.add_argument("--perf", action="store_true", default=None, help="Enable performance log")
    p.add_argument("--trace-audio", action="store_true", default=None, help="Enable audio trace")
    p.add_argument("--speed", choices=metro_config.RESPECT_VALUES, default=None,
                   help="Auto Velocity: BPM-normalized lane speed, 0.1 steps via L/R (Club Tour stays original)")
    p.add_argument("--fever", choices=metro_config.RESPECT_VALUES, default=None,
                   help="Auto Fever and no lane speed-up in Fever (Club Tour stays original)")
    p.add_argument("--score", choices=metro_config.RESPECT_VALUES, default=None,
                   help="Respect 1,000,000-point score (Club Tour stays original)")
    p.add_argument("--unlock-all", choices=metro_config.UNLOCK_VALUES, default=None,
                   help="Unlock all songs, modes and items without overwriting records (default: on)")
    p.add_argument("--buttons", choices=metro_config.BUTTONS_VALUES, default=None,
                   help="Button glyph style in menus (default: auto = the controller used last; Vulkan renderer only)")
    p.add_argument("--confirm", choices=metro_config.CONFIRM_VALUES, default=None,
                   help="Menu confirm button outside active song (default: original)")
    p.add_argument("--high-fps", default=None,
                   help="High-FPS lane extrapolation: auto, off, on, or Hz > 60 (default: auto)")
    p.add_argument("--tex-pack", default=None,
                   help="Texture pack: off, on (<data>/texpack), or custom directory (default: off)")
    p.add_argument("--tex-filter", choices=metro_config.TEX_FILTER_VALUES, default=None,
                   help="Real-time 4x texture filter (default: off; Vulkan only)")
    p.add_argument("--tex-model", choices=metro_config.TEX_MODEL_VALUES, default=None,
                   help="AI upscaler model for --build-texpack / --process-texqueue: avideo4 (any Vulkan GPU) or dat2 (CUDA/DirectML, else CPU) (default: avideo4)")
    p.add_argument("--texpack-auto", choices=("on", "off"), default=None,
                   help="Upscale the textures the game queues while it runs, outside songs only (default: on; needs the pack built and the tools downloaded)")
    p.add_argument("--audio-buf", default=None,
                   help="Audio prefill/device buffer: auto (32 ms), low (16 ms), normal, high (40 ms), or 5..100 ms")
    p.add_argument("--audio-offset", type=int, default=None, metavar="MS",
                   help="Score delay vs the music in ms, -200..200 (default 0; positive when the sound arrives late)")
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
                *metro_config.RESPECT_KEYS, "unlock_all", "buttons", "confirm", "high_fps",
                "tex_pack", "tex_filter", "tex_model", "texpack_auto", "audio_buf", "audio_offset", "theme", "language"):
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

    data_dir = args.data if args.data is not None else metro_config.default_data_dir()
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

    if args.process_texqueue or args.build_texpack:
        cfg = _apply_cli_overrides(metro_config.load_config(data_dir), args)
        edata = metro_edition.edition_dir(data_dir, args.edition)
        exe = metro_config.game_binary(data_dir, args.edition)
        if not exe.is_file():
            print(f"error: game binary not found at {exe}; run with --iso <image> --prepare first", file=sys.stderr)
            return 1
        stop = threading.Event()
        signal.signal(signal.SIGINT, lambda *_: stop.set())   # Ctrl-C cancels at the next step; finished work is kept
        try:
            job = metro_texpack.Job(edata, exe, cfg["tex_model"], progress=lambda f: print(f"[{f * 100:3.0f}%]", flush=True),
                                    step=lambda s: print(f"== {s}", flush=True), cancelled=stop.is_set,
                                    log=lambda s: print(s, flush=True), edition=args.edition)
        except metro_texpack.TexPackError as e:
            print(f"error: {e}", file=sys.stderr)
            return 1
        print(f"{cfg['tex_model']}: {metro_texpack.dump_estimate_text(cfg['tex_model'])}")
        print(metro_texdl.ATTRIBUTION)
        try:
            n = job.run() if args.build_texpack else job.run_queue()
            print(json.dumps({"textures": n, "pack": metro_texpack.pack_textures(edata), "model": cfg["tex_model"]}))
            return 0
        except metro_texdl.Cancelled:
            print("cancelled (finished steps are kept; run again to resume)", file=sys.stderr)
            return 130
        except Exception as e:
            print(f"error: {e}", file=sys.stderr)
            return 1

    if args.prepare:
        if args.iso is None:
            print("error: --prepare requires --iso <disc_image>", file=sys.stderr)
            return 2
        try:
            _sfo, ed = metro_pipeline.inspect_image(args.iso)
        except Exception as e:
            print(f"error: {e}", file=sys.stderr)
            return 1
        if args.edition is None:
            if ed is None or not ed.supported:
                print(f"error: {args.iso} is not a supported disc (see --check-iso)", file=sys.stderr)
                return 1
            args.edition = ed.key
        opts = metro_pipeline.PipelineOptions(
            iso=args.iso,
            data_dir=data_dir,
            edition=args.edition,
            jobs=args.jobs,
            force=args.force,
            pspdecrypt=args.pspdecrypt,
            allegrexrecomp=args.allegrexrecomp,
        )
        try:
            exe = metro_pipeline.Pipeline(opts).run()
        except Exception as e:
            print(f"error: {e}", file=sys.stderr)
            return 1
        cfg = _apply_cli_overrides(metro_config.load_config(data_dir), args)
        if len(metro_config.ready_editions(data_dir)) == 1:      # the only game ready is the default; with two, the saved choice stays
            cfg["edition"] = args.edition
        metro_config.save_config(data_dir, cfg)
        print(f"Prepared: {exe}")
        if not args.run:
            return 0

    if args.run:
        cfg = _apply_cli_overrides(metro_config.load_config(data_dir), args)
        exe = metro_config.game_binary(data_dir, cfg["edition"])
        if not exe.is_file():
            print(f"error: game binary not found at {exe}; run with --iso <image> --prepare first", file=sys.stderr)
            return 1
        return run_game(data_dir, cfg, extra_args)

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
