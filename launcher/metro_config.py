"""Launcher configuration (`launcher.json`) and host invocation helpers.

Only exposes options currently supported by `game/host.c`:
  renderer, scale, internal_scale, fullscreen, fps, verbose, perf, trace_audio, edition, speed, fever, score (original|respect).
Launcher-only keys (the game ignores them): theme, language.
"""

from __future__ import annotations

import json
import os
import sys
from pathlib import Path
from typing import Mapping, Optional

import metro_edition
import metro_keymap
import metro_env
import metro_texpack

# exit codes of the game (game/dialog.h): "Open the launcher" and "Restart the game" in the in-game options
GAME_EXIT_OPEN_LAUNCHER = 75
GAME_EXIT_RESTART = 76
GAME_EXIT_UPDATE = 77      # "Update to x.y.z" (metro_appupdate)

GAME_BIN = "EmotionalSense-Metro-game.exe" if sys.platform.startswith("win") else "EmotionalSense-Metro-game"

RENDERER_VALUES = ("auto", "vulkan", "software", "null")
FULLSCREEN_VALUES = ("auto", "1", "0")
RESPECT_VALUES = ("original", "respect")
RESPECT_KEYS = ("speed", "fever", "score")
JUDGMENT_VALUES = ("original", "portable3", "respect")
UNLOCK_VALUES = ("on", "off")
# Black Square play options: key -> (CLI/env/launcher.json name suffix is the key; values: original first, then the alternative)
BS_PLAY = {"key_match": ("original", "strict"), "green_notes": ("original", "normal")}
BUTTONS_VALUES = ("auto", "playstation", "xbox", "steamdeck", "nintendo", "keyboard")
CONFIRM_VALUES = ("auto", "cross", "circle")
HIGH_FPS_VALUES = ("auto", "off", "on", "75", "90", "120", "144", "240")
VRR_VALUES = ("auto", "on", "off")
TEX_PACK_VALUES = ("auto", "on", "off")
TEX_FILTER_VALUES = ("off", "lanczos")
TEX_MODEL_VALUES = ("avideo4", "dat2")
THEME_VALUES = ("system", "light", "dark")
LANGUAGE_VALUES = ("auto", "en", "pt-BR", "es", "ja", "ko")
AUDIO_OFFSET_RANGE = (-200, 300)
VIDEO_OFFSET_RANGE = (-200, 200)
AUDIO_BUF_VALUES = ("auto", "low", "normal", "high", "16", "24", "32", "40", "60")


def _valid_offset_range(v: object, lo: int, hi: int) -> Optional[int]:
    """Whole ms in lo..hi (bool and fractions are rejected), else None."""
    if isinstance(v, bool):
        return None
    try:
        n = int(str(v).strip())
    except ValueError:
        return None
    return n if lo <= n <= hi else None


def valid_audio_offset(v: object) -> Optional[int]:
    """Whole ms in -200..300 (bool and fractions are rejected), else None."""
    return _valid_offset_range(v, *AUDIO_OFFSET_RANGE)


def valid_video_offset(v: object) -> Optional[int]:
    """Whole ms in -200..200 (bool and fractions are rejected), else None."""
    return _valid_offset_range(v, *VIDEO_OFFSET_RANGE)


def is_valid_audio_buf(v: object) -> bool:
    s = str(v).strip().lower()
    if s in ("auto", "low", "normal", "high"):
        return True
    try:
        ms = int(s)
        return 5 <= ms <= 100
    except ValueError:
        return False


def is_valid_high_fps(v: object) -> bool:
    s = str(v).strip().lower()
    if s in ("auto", "off", "on"):
        return True
    try:
        hz = int(s)
        return 60 < hz <= 1000
    except ValueError:
        return False

CONFIG_DEFAULTS: dict = {
    "edition": metro_edition.DEFAULT,
    "renderer": "auto",       # auto (vulkan with software fallback), vulkan, software, null
    "scale": 0,               # window scale: 0 = auto, 1..8
    "internal_scale": 0,      # internal render scale: 0 = by the screen's resolution, 1..8
    "fullscreen": "auto",     # auto (remembered by game), 1 (fullscreen), 0 (window)
    "fps": 0,                 # 0 = default (60), >0 = custom limit
    "verbose": False,         # --verbose / EMOTIONALSENSE_METRO_LOG=1
    "perf": False,            # EMOTIONALSENSE_METRO_PERF=1
    "trace_audio": False,     # EMOTIONALSENSE_METRO_TRACE_AUDIO=1
    "speed": "original",      # original | respect (Auto Velocity; Club Tour always original)
    "fever": "respect",      # original | respect (Auto Fever, no lane speed-up)
    "score": "respect",      # original | respect (1,000,000-point score)
    "judgment": "respect",    # original | portable3 (wider MAX 100%) | respect (DJMAX Respect V windows); Club Tour always original
    "unlock_all": "on",       # on | off (unlock all songs/modes/items; preserves SD.BIN records)
    "key_match": "strict",     # original (a wrong key counts the note) | strict (BREAK, as in BS-JP) (Black Square)
    "green_notes": "normal",   # original | normal (green notes are ordinary and never mute the music) (Black Square)
    "link_charts": "on",         # on | off: Link Disc charts on the Clazziquai Edition (needs the Black Square disc prepared)
    "buttons": "auto",        # auto | playstation | xbox | steamdeck | nintendo | keyboard
    "keymap": "",             # keyboard keys that differ from the default: "cross=z,circle=x" (metro_keymap)
    "confirm": "auto",        # auto (cross; circle on a Nintendo pad) | cross | circle. An old "original" reads as auto
    "high_fps": "auto",       # auto | off | on | 75 | 90 | 120 | 144 | ...
    "vrr": "auto",            # variable refresh (G-Sync, FreeSync): auto (detected where the system says) | on | off
    "tex_pack": "auto",       # auto (on when there is a pack) | on | off | <custom path>
    "internal_scale_migrated": True,   # absent in a launcher.json from before `auto`: its 1 was only the old default
    "tex_pack_migrated": True,  # absent in a launcher.json from before `auto`: its "off" was only the old default
    "tex_filter": "off",      # off | lanczos (real-time 4x filter)
    "tex_model": "avideo4",   # avideo4 | dat2 (AI pack upscaler model)
    "texpack_auto": "on",     # on | off: upscale the textures the game queues while it runs, never during a song (launcher-side only)
    "audio_offset": 0,        # ms, -200..300: >0 delays notes/Judge against the music (sound arrives late)
    "video_offset": 0,        # ms, -200..200: >0 draws notes earlier on the lane (compensates display latency)
    "audio_buf": "auto",      # auto (32 ms desktop / 40 ms Android) | low | normal | high | 5..100 ms
    "theme": "system",        # launcher look: system (the OS's light/dark) | light (Clazziquai) | dark (Black Square)
    "language": "auto",       # launcher language: auto (the system's) | en | pt-BR | es | ja | ko
    "app_update_check": "on",   # on | off: look for a newer release once a day and tell the player on the title screen
    "calib_prompted": False,
}


DATA_NAME = "EmotionalSense-Metro-data"
FRONTEND_DIR = "recompdata"         # RecompLauncher's and Quiver's {data}, inside the game's folder


def app_dir() -> Path:
    """The folder the player sees: next to the .AppImage (never its mount point) or the .exe; the repository in a checkout."""
    appimage = os.environ.get("APPIMAGE")
    if appimage:
        return Path(appimage).resolve().parent
    if getattr(sys, "frozen", False):
        return Path(sys.executable).resolve().parent
    return Path(__file__).resolve().parent.parent


def packaged() -> bool:
    return bool(os.environ.get("APPIMAGE") or getattr(sys, "frozen", False))


def default_data_dir() -> Path:
    """Beside the program. A frontend's folder wins, also when the player opens the program by hand: one prepared game, not two."""
    for var in ("EMOTIONALSENSE_METRO_DATA", "RECOMPLAUNCHER_DATA"):
        env = os.environ.get(var, "").strip()
        if env:
            return Path(os.path.expanduser(env))
    frontend = app_dir() / FRONTEND_DIR
    return frontend if frontend.is_dir() else app_dir() / DATA_NAME


def cache_env(data: Path) -> dict[str, str]:
    """Keeps temporary files and the compiler's and drivers' caches inside the data folder (as the P3's es_portable)."""
    cache, tmp = Path(data) / "cache", Path(data) / "tmp"
    return {
        "TMPDIR": str(tmp), "TEMP": str(tmp), "TMP": str(tmp),
        "XDG_CACHE_HOME": str(cache),
        "MESA_SHADER_CACHE_DIR": str(cache / "mesa"),
        "__GL_SHADER_DISK_CACHE_PATH": str(cache / "gl"),
        "CUDA_CACHE_PATH": str(cache / "cuda"),
        "ZIG_GLOBAL_CACHE_DIR": str(cache / "zig-global"),
        "ZIG_LOCAL_CACHE_DIR": str(cache / "zig-local"),
        "PYTHONDONTWRITEBYTECODE": "1",
    }


def validate_config(raw: Mapping) -> dict:
    """Return a normalized config dict containing only known valid values."""
    cfg = dict(CONFIG_DEFAULTS)
    if "edition" in raw and str(raw["edition"]) in metro_edition.EDITIONS:
        cfg["edition"] = str(raw["edition"])
    if "renderer" in raw and str(raw["renderer"]) in RENDERER_VALUES:
        cfg["renderer"] = str(raw["renderer"])
    if "scale" in raw:
        try:
            v = int(raw["scale"])
            if 0 <= v <= 8:
                cfg["scale"] = v
        except (TypeError, ValueError):
            pass
    if "internal_scale" in raw:
        try:
            v = int(raw["internal_scale"])
            if 0 <= v <= 8:
                cfg["internal_scale"] = v
        except (TypeError, ValueError):
            pass
    if "fullscreen" in raw:
        v = str(raw["fullscreen"]).lower()
        if v in ("window", "false"):
            v = "0"
        elif v in ("fullscreen", "true"):
            v = "1"
        if v in FULLSCREEN_VALUES:
            cfg["fullscreen"] = v
    if "fps" in raw:
        try:
            v = int(raw["fps"])
            if v >= 0:
                cfg["fps"] = v
        except (TypeError, ValueError):
            pass
    for rkey in RESPECT_KEYS:
        if rkey in raw and str(raw[rkey]) in RESPECT_VALUES:
            cfg[rkey] = str(raw[rkey])
    if str(raw.get("judgment")) in JUDGMENT_VALUES:
        cfg["judgment"] = str(raw["judgment"])
    if "unlock_all" in raw:
        v = str(raw["unlock_all"]).lower()
        if v in ("on", "1", "true"):
            cfg["unlock_all"] = "on"
        elif v in ("off", "0", "false"):
            cfg["unlock_all"] = "off"
    for bkey, bvals in BS_PLAY.items():
        if bkey in raw and str(raw[bkey]) in bvals:
            cfg[bkey] = str(raw[bkey])
    for okey in ("link_charts", "app_update_check"):
        if okey in raw:
            v = str(raw[okey]).lower()
            if v in ("on", "1", "true"):
                cfg[okey] = "on"
            elif v in ("off", "0", "false"):
                cfg[okey] = "off"
    if "buttons" in raw and str(raw["buttons"]) in BUTTONS_VALUES:
        cfg["buttons"] = str(raw["buttons"])
    if "confirm" in raw and str(raw["confirm"]) in CONFIRM_VALUES:
        cfg["confirm"] = str(raw["confirm"])
    if "keymap" in raw:
        cfg["keymap"] = metro_keymap.normalize(str(raw["keymap"]))
    if "high_fps" in raw and is_valid_high_fps(raw["high_fps"]):
        cfg["high_fps"] = str(raw["high_fps"]).strip().lower()
    if str(raw.get("vrr")) in VRR_VALUES:
        cfg["vrr"] = str(raw["vrr"])
    if "tex_pack" in raw:
        v = str(raw["tex_pack"]).strip()
        if v:
            cfg["tex_pack"] = v
    if "tex_filter" in raw and str(raw["tex_filter"]) in TEX_FILTER_VALUES:
        cfg["tex_filter"] = str(raw["tex_filter"])
    if "tex_model" in raw and str(raw["tex_model"]) in TEX_MODEL_VALUES:
        cfg["tex_model"] = str(raw["tex_model"])
    if "texpack_auto" in raw:
        v = str(raw["texpack_auto"]).lower()
        if v in ("on", "1", "true"):
            cfg["texpack_auto"] = "on"
        elif v in ("off", "0", "false"):
            cfg["texpack_auto"] = "off"
    if "audio_buf" in raw and is_valid_audio_buf(raw["audio_buf"]):
        cfg["audio_buf"] = str(raw["audio_buf"]).strip().lower()
    if "audio_offset" in raw and valid_audio_offset(raw["audio_offset"]) is not None:
        cfg["audio_offset"] = valid_audio_offset(raw["audio_offset"])
    if "video_offset" in raw and valid_video_offset(raw["video_offset"]) is not None:
        cfg["video_offset"] = valid_video_offset(raw["video_offset"])
    if "theme" in raw and str(raw["theme"]) in THEME_VALUES:
        cfg["theme"] = str(raw["theme"])
    if "language" in raw and str(raw["language"]) in LANGUAGE_VALUES:
        cfg["language"] = str(raw["language"])
    for bkey in ("verbose", "perf", "trace_audio", "calib_prompted", "tex_pack_migrated", "internal_scale_migrated"):
        if bkey in raw:
            cfg[bkey] = bool(raw[bkey])
    return cfg


def _any_pack_built(data_dir: Path) -> bool:
    """With a built pack, an old "off" was the player's own choice."""
    return any(metro_texpack.pack_built(metro_edition.edition_dir(data_dir, k), m)
               for k in metro_edition.EDITIONS for m in TEX_MODEL_VALUES)


def load_config(data_dir: Path) -> dict:
    path = Path(data_dir) / "launcher.json"
    try:
        raw = json.loads(path.read_text(encoding="utf-8"))
        if isinstance(raw, dict):
            old = {}        # values that were only the old default
            if raw.get("tex_pack") == "off" and "tex_pack_migrated" not in raw and not _any_pack_built(Path(data_dir)):
                old.update(tex_pack="auto", tex_pack_migrated=True)
            if raw.get("internal_scale") == 1 and "internal_scale_migrated" not in raw:
                old.update(internal_scale=0, internal_scale_migrated=True)
            if old:
                raw = {**raw, **old}
                try:        # written back once: the in-game menu reads this file
                    write_atomic(path, json.dumps(raw, indent=2, sort_keys=True) + "\n")
                except OSError:
                    pass
            return validate_config(raw)
    except (OSError, ValueError):
        pass
    return dict(CONFIG_DEFAULTS)


PREPARED_MARKER = "metro_prepared.json"


def mark_prepared(data_dir: Path, edition: str, done: bool = True) -> None:
    """`<data>/metro_prepared.json` lists the editions prepared by the CLI/GUI:
    the `done` file of recomplauncher.json. `prepared.json` is kept per edition
    (ce_kr's is the data folder itself), so a frontend could not see the others.
    It is removed when a preparation of the edition starts and put back when it
    ends; no editions left, no file."""
    f = Path(data_dir) / PREPARED_MARKER
    try:
        have = [k for k in json.loads(f.read_text(encoding="utf-8")).get("editions", [])
                if k in metro_edition.EDITIONS]
    except (OSError, ValueError, AttributeError):
        have = []
    have = sorted((set(have) | {edition}) if done else (set(have) - {edition}))
    if have:
        Path(data_dir).mkdir(parents=True, exist_ok=True)
        f.write_text(json.dumps({"editions": have}) + "\n", encoding="utf-8")
    else:
        f.unlink(missing_ok=True)


def prepared_editions(data_dir: Path) -> list:
    f = Path(data_dir) / PREPARED_MARKER
    try:
        return [k for k in json.loads(f.read_text(encoding="utf-8")).get("editions", [])
                if k in metro_edition.EDITIONS]
    except (OSError, ValueError, AttributeError):
        return []


def save_config(data_dir: Path, cfg: Mapping) -> Path:
    norm = validate_config(cfg)
    path = Path(data_dir) / "launcher.json"
    write_atomic(path, json.dumps(norm, indent=2, sort_keys=True) + "\n")
    return path


def write_atomic(path: Path, text: str) -> None:
    """A temporary file in the same folder, then a rename: a killed process leaves the old file whole."""
    path = Path(os.path.realpath(path))            # a linked launcher.json stays a link
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(f"{path.name}.{os.getpid()}.tmp")
    try:
        tmp.write_text(text, encoding="utf-8")
        os.replace(tmp, path)
    finally:
        tmp.unlink(missing_ok=True)


def ready_editions(data_dir: Path) -> list[str]:
    """Keys of the editions whose game binary is built, in table order."""
    return [k for k, e in metro_edition.EDITIONS.items() if e.supported and game_binary(Path(data_dir), k).is_file()]


def load_ready(data_dir: Path) -> dict:
    """launcher.json with the default edition settled; written back when settling changed it."""
    raw = load_config(data_dir)
    cfg = settle_edition(data_dir, raw)
    if cfg != raw:
        save_config(data_dir, cfg)
    return cfg


def settle_edition(data_dir: Path, cfg: Mapping) -> dict:
    """The default edition must be one that is ready: if the chosen one is not (or none was), the first ready one is."""
    out = dict(cfg)
    ready = ready_editions(data_dir)
    if ready and out.get("edition") not in ready:
        out["edition"] = ready[0]
    return out


SHELL_BIN = metro_env.SHELL_BIN
SEP = metro_env.SEP
game_cmd = metro_env.game_cmd


def on_shell(platform: str = sys.platform) -> bool:
    """Linux and Windows run every game through the shell (the game is only a library); the rest keep the executable."""
    return platform.startswith(("linux", "win"))


def shell_binary(data_dir: Path) -> Path:
    return Path(data_dir) / "shell" / SHELL_BIN


def game_lib(data_dir: Path, edition: str, platform: str = sys.platform) -> Path:
    """The edition's game as a shared library (what the shell loads), next to where the executable would be."""
    return metro_edition.edition_dir(Path(data_dir), edition) / "game" / metro_env.game_lib_name(edition, platform)


def game_binary(data_dir: Path, edition: str = metro_edition.DEFAULT) -> Path:
    """What preparing an edition leaves: the library on Linux and Windows, the executable elsewhere."""
    if on_shell():
        return game_lib(data_dir, edition)
    return metro_edition.edition_dir(Path(data_dir), edition) / "game" / GAME_BIN


def edition_save(data_dir: Path, edition: str) -> Path:
    return metro_edition.shared_ms(Path(data_dir)) / "PSP" / "SAVEDATA" / metro_edition.EDITIONS[edition].disc_id / "SD.BIN"


def shell_editions(data_dir: Path, cfg: Mapping, platform: str = sys.platform) -> list[str]:
    """The editions the shell opens: every ready one with its library (one is enough; the L/R switch needs two and both saves, which the
    shell checks itself). [] where the executable is the way (neither Linux nor Windows)."""
    d = Path(data_dir)
    if not on_shell(platform):
        return []
    return [k for k in ready_editions(d) if game_lib(d, k, platform).is_file() and k.split("_")[0] in ("ce", "bs")]


def build_launch_cmd(data_dir: Path, cfg: Mapping, extra_args: Optional[list[str]] = None) -> list[str]:
    """What "Play" runs: the shell with every ready edition, or the plain game where there is no shell."""
    norm = validate_config(cfg)
    eds = shell_editions(data_dir, norm)
    if not eds:
        return build_run_cmd(data_dir, norm, extra_args)
    d = Path(data_dir)
    for k in eds:
        metro_edition.migrate_ms(d, k, log=lambda m: print(m, file=sys.stderr))
    ms = metro_edition.shared_ms(d)
    scale = norm["scale"] if norm["scale"] > 0 else 2
    start = norm["edition"] if norm["edition"] in eds else eds[0]
    cmd = [str(shell_binary(d)), "--start", start.split("_")[0], "--switch", "--window", f"{480 * scale}x{272 * scale}",
           "--config", str(d), "--fullscreen", {"1": "on", "0": "off"}.get(norm["fullscreen"], "auto")]
    for k in eds:
        s = k.split("_")[0]
        edata = metro_edition.edition_dir(d, k)
        cmd += ["--game", f"{s}={game_lib(d, k)}{SEP}{edata}{SEP}{ms}", "--save", f"{s}={edition_save(d, k)}", "--game-arg", f"{s}=--edition",
                "--game-arg", f"{s}={k}"]
        pack = _pack_arg(edata, norm, k)
        if pack != "off":
            cmd += ["--game-arg", f"{s}=--tex-pack", "--game-arg", f"{s}={pack}"]
    return cmd + ["--"] + _game_options(norm, None, all_editions=True) + list(extra_args or [])


def build_run_cmd(data_dir: Path, cfg: Mapping, extra_args: Optional[list[str]] = None) -> list[str]:
    """The game command line. It first moves an old per-edition Memory Stick into the shared one (never overwriting)."""
    norm = validate_config(cfg)
    edata = metro_edition.edition_dir(Path(data_dir), norm["edition"])
    exe = game_binary(Path(data_dir), norm["edition"])
    metro_edition.migrate_ms(Path(data_dir), norm["edition"], log=lambda m: print(m, file=sys.stderr))
    cmd = [str(exe), "--data", str(edata), "--ms", str(metro_edition.shared_ms(Path(data_dir))), "--edition", norm["edition"],
           "--config", str(data_dir)]   # the dialog writes the launcher's own launcher.json, not the edition folder's
    cmd += _game_options(norm, edata)
    if extra_args:
        cmd.extend(extra_args)
    return cmd


def _pack_arg(edata: Path, norm: Mapping, edition: str) -> str:
    """"off" is not passed: the game reads launcher.json itself and comes to the same."""
    if "tex_pack" in metro_edition.unavailable(edition):
        return "off"
    return metro_texpack.pack_arg(edata, norm["tex_pack"], norm["tex_model"])


def _game_options(norm: Mapping, edata: Optional[Path], all_editions: bool = False) -> list[str]:
    """The options both ways of running share; `edata` None leaves out the ones that are per edition (the shell passes those itself)."""
    cmd: list[str] = []
    if norm["renderer"] != "auto":
        cmd += ["--renderer", norm["renderer"]]
    if norm["scale"] > 0:
        cmd += ["--scale", str(norm["scale"])]
    cmd += ["--internal-scale", str(norm["internal_scale"])]   # always: without it the game draws at 1x
    if norm["fullscreen"] != "auto":
        cmd += ["--fullscreen", norm["fullscreen"]]
    if norm["fps"] > 0:
        cmd += ["--fps", str(norm["fps"])]
    for rkey in RESPECT_KEYS + ("judgment",):
        if norm[rkey] != "original" and (all_editions or norm["edition"] == metro_edition.EDITION_ONLY.get(rkey, norm["edition"])):
            cmd += [f"--{rkey}", norm[rkey]]
    if norm["unlock_all"] != "on":
        cmd += ["--unlock-all", norm["unlock_all"]]
    for bkey in BS_PLAY:
        if norm[bkey] != "original" and (all_editions or norm["edition"] == metro_edition.EDITION_ONLY[bkey]):
            cmd += ["--" + bkey.replace("_", "-"), norm[bkey]]
    if norm["buttons"] != "auto":
        cmd += ["--buttons", norm["buttons"]]
    if norm["confirm"] != "auto":
        cmd += ["--confirm", norm["confirm"]]
    if norm["high_fps"] != "auto":
        cmd += ["--high-fps", norm["high_fps"]]
    if norm["vrr"] != "auto":
        cmd += ["--vrr", norm["vrr"]]
    pack = _pack_arg(edata, norm, norm["edition"]) if edata is not None else "off"
    if pack != "off":
        cmd += ["--tex-pack", pack]
    if norm["tex_filter"] != "off":
        cmd += ["--tex-filter", norm["tex_filter"]]
    if norm["audio_buf"] != "auto":
        cmd += ["--audio-buf", norm["audio_buf"]]
    if norm["audio_offset"]:
        cmd += ["--audio-offset", str(norm["audio_offset"])]
    if norm["video_offset"]:
        cmd += ["--video-offset", str(norm["video_offset"])]
    if norm["verbose"]:
        cmd.append("--verbose")
    return cmd


def build_run_env(cfg: Mapping, base: Optional[Mapping[str, str]] = None, calibrate: bool = False,
                  restarted: bool = False) -> dict[str, str]:
    norm = validate_config(cfg)
    env = metro_env.game_env(base)
    env["EMOTIONALSENSE_LAUNCHER_BACK"] = "1"      # the in-game options then offer "Restart the game" and "Open the launcher"
    if restarted:
        env["EMOTIONALSENSE_UPDATE_SHOWN"] = "1"   # not a new opening: the update dialog does not come up again
    for rkey in RESPECT_KEYS + ("judgment",):
        if norm[rkey] != "original" and norm["edition"] == metro_edition.EDITION_ONLY.get(rkey, norm["edition"]):
            env[f"EMOTIONALSENSE_METRO_{rkey.upper()}"] = norm[rkey]
    if norm["unlock_all"] != "on":
        env["EMOTIONALSENSE_METRO_UNLOCK_ALL"] = norm["unlock_all"]
    for bkey in BS_PLAY:
        if norm[bkey] != "original" and norm["edition"] == metro_edition.EDITION_ONLY[bkey]:
            env[f"EMOTIONALSENSE_METRO_{bkey.upper()}"] = norm[bkey]
    if norm["link_charts"] == "off":
        env["EMOTIONALSENSE_METRO_LINK_CHARTS"] = "0"
    if norm["buttons"] != "auto":
        env["EMOTIONALSENSE_METRO_BUTTONS"] = norm["buttons"]
    if norm["confirm"] != "auto":
        env["EMOTIONALSENSE_METRO_CONFIRM"] = norm["confirm"]
    if norm["high_fps"] != "auto":
        env["EMOTIONALSENSE_METRO_HIGH_FPS"] = norm["high_fps"]
    if norm["vrr"] != "auto":
        env["EMOTIONALSENSE_METRO_VRR"] = norm["vrr"]
    if norm["tex_pack"] != "off":
        env["EMOTIONALSENSE_METRO_TEX_PACK"] = norm["tex_pack"]
    if norm["tex_filter"] != "off":
        env["EMOTIONALSENSE_METRO_TEX_FILTER"] = norm["tex_filter"]
    if norm["audio_buf"] != "auto":
        env["EMOTIONALSENSE_METRO_AUDIO_BUF"] = norm["audio_buf"]
    if norm["audio_offset"]:
        env["EMOTIONALSENSE_METRO_AUDIO_OFFSET"] = str(norm["audio_offset"])
    if norm["video_offset"]:
        env["EMOTIONALSENSE_METRO_VIDEO_OFFSET"] = str(norm["video_offset"])
    if calibrate:
        env["EMOTIONALSENSE_METRO_CALIBRATE"] = "1"
    if norm["verbose"]:
        env["EMOTIONALSENSE_METRO_LOG"] = "1"
    if norm["perf"]:
        env["EMOTIONALSENSE_METRO_PERF"] = "1"
    if norm["trace_audio"]:
        env["EMOTIONALSENSE_METRO_TRACE_AUDIO"] = "1"
    return env
