"""Sanitized environment for subprocesses spawned by the launcher.

Removes frozen-bundler library paths (e.g. PyInstaller _MEIPASS) and optional
Steam runtime overrides so system Vulkan drivers, FFmpeg, SDL2 and build tools
resolve against the host system libraries.
"""

from __future__ import annotations

import os
import sys
from pathlib import Path
from typing import Mapping, Optional

def shell_name(platform: str = sys.platform) -> str:
    return "emotionalsense-metro-shell" + (".exe" if platform.startswith("win") else "")


def game_lib_name(edition: str, platform: str = sys.platform) -> str:
    """The edition's game as a shared library: a DLL on Windows (CMake and the kit make no "lib" prefix there), a shared object elsewhere."""
    return f"metro_game_{edition}.dll" if platform.startswith("win") else f"libmetro_game_{edition}.so"


SHELL_BIN = shell_name()
SEP = "\x1f"   # the shell's --game separator: a path may hold a comma

PATH_VARS = ("LD_LIBRARY_PATH", "LIBPATH", "DYLD_LIBRARY_PATH", "SHLIB_PATH")
RUNTIME_VARS = ("TCL_LIBRARY", "TK_LIBRARY", "TCLLIBPATH", "PYTHONHOME", "PYTHONPATH", "PYTHONUSERBASE")

STEAM_DIRS = frozenset((
    "steam-runtime", "ubuntu12_32", "ubuntu12_64", "steamrt32", "steamrt64", "steamrt",
    "pinned_libs_32", "pinned_libs_64", "libcurl_compat_32", "libcurl_compat_64",
))


def _roots(env: Mapping[str, str]) -> list[str]:
    roots: list[str] = []
    for r in (getattr(sys, "_MEIPASS", None), env.get("_MEIPASS2"), env.get("_PYI_APPLICATION_HOME_DIR")):
        if r:
            roots.append(os.path.normpath(r))
    if getattr(sys, "frozen", False):
        roots.append(os.path.normpath(os.path.dirname(sys.executable)))
    return roots


def _inside(path: str, roots: list[str]) -> bool:
    p = os.path.normpath(path)
    return any(p == r or p.startswith(r + os.sep) for r in roots)


def child_env(base: Optional[Mapping[str, str]] = None) -> dict[str, str]:
    """Return a copy of `base` (default: os.environ) without frozen-runtime overrides."""
    env = dict(os.environ if base is None else base)
    roots = _roots(env)
    for var in PATH_VARS:
        orig = env.pop(var + "_ORIG", None)
        if orig is not None:
            if orig:
                env[var] = orig
            else:
                env.pop(var, None)
        elif var in env and roots:
            kept = [d for d in env[var].split(os.pathsep) if d and not _inside(d, roots)]
            if kept:
                env[var] = os.pathsep.join(kept)
            else:
                env.pop(var, None)
    for var in RUNTIME_VARS:
        if var in env and roots and any(_inside(d, roots) for d in env[var].split(os.pathsep) if d):
            env.pop(var)
    for var in [v for v in env if v.startswith("_PYI_") or v == "_MEIPASS2"]:
        env.pop(var)
    return env


def _steam_path(path: str) -> bool:
    return any(c in STEAM_DIRS for c in path.replace("\\", "/").split("/"))


def _steam_preload(entry: str) -> bool:
    return os.path.basename(entry.replace("\\", "/")).startswith("gameoverlayrenderer")


def game_env(base: Optional[Mapping[str, str]] = None) -> dict[str, str]:
    """Environment for the game executable: `child_env` minus Steam runtime/overlay
    overrides (unless EMOTIONALSENSE_METRO_KEEP_STEAM_ENV=1)."""
    env = child_env(base)
    if env.get("EMOTIONALSENSE_METRO_KEEP_STEAM_ENV", "") not in ("", "0"):
        return env
    for var in PATH_VARS:
        if var in env:
            kept = [d for d in env[var].split(os.pathsep) if d and not _steam_path(d)]
            if kept:
                env[var] = os.pathsep.join(kept)
            else:
                env.pop(var, None)
    if "LD_PRELOAD" in env:
        kept = [e for e in env["LD_PRELOAD"].replace(":", " ").split() if not _steam_preload(e)]
        if kept:
            env["LD_PRELOAD"] = " ".join(kept)
        else:
            env.pop("LD_PRELOAD")
    return env


def game_cmd(artifact: Path, args: list) -> list:
    """The command that runs a prepared game with `args` and no window of the shell's (tools, routes, the texture dump): on Linux the
    shell with --nowindow loads the library, which opens its own window as the executable did; an executable (an older build) runs itself.
    The shell is the one under the data folder that holds the artifact (<data>/[editions/<k>/]game/<artifact>)."""
    artifact = Path(artifact)
    if artifact.suffix not in (".so", ".dll"):
        return [str(artifact), *args]
    shell = next((p / "shell" / SHELL_BIN for p in artifact.parents if (p / "shell" / SHELL_BIN).is_file()), Path(SHELL_BIN))
    edata = artifact.parent.parent
    return [str(shell), "--nowindow", "--game", f"g={artifact}{SEP}{edata}", "--start", "g", "--", *args]
