"""Move what older versions kept in the user's folder (%LOCALAPPDATA%, ~/.local/share) next to the program.

The new folder wins: a save that exists in both places stays as it is in the new one and the old one goes to
`<data>/save-backup/<time>/`. Nothing is deleted. A move that fails stops the launcher (MigrateError): starting the
game without the save would make a new profile that then wins over the real one. The big folders (disc, built game) are only ever renamed, never copied:
they hold links to themselves."""

from __future__ import annotations

import os
import shutil
import sys
import time
from pathlib import Path
from typing import Callable, List

import metro_config
import metro_edition

RECORDS = ("metro_scores.json", "metro_speed.json")     # per edition, beside the save
BACKUP = "save-backup"
moved_to: List[Path] = []      # set by a move, for the window to say so
backed_up: List[Path] = []     # the save-backup folders that got an old save


class MigrateError(OSError):
    def __init__(self, src: Path, cause: OSError):
        super().__init__(str(cause))
        self.src = src


def old_dirs(data: Path) -> List[Path]:
    """Where earlier versions kept their data."""
    out: List[Path] = []
    if sys.platform.startswith("win"):
        for var in ("LOCALAPPDATA", "APPDATA"):
            if os.environ.get(var):
                out.append(Path(os.environ[var]) / "emotionalsense-metro")
    else:
        if os.environ.get("XDG_DATA_HOME"):
            out.append(Path(os.environ["XDG_DATA_HOME"]) / "emotionalsense-metro")
        out.append(Path.home() / ".local" / "share" / "emotionalsense-metro")
    out.append(metro_config.app_dir() / metro_config.DATA_NAME)     # left behind if RecompLauncher took the folder over
    res: List[Path] = []
    for p in out:
        if p.is_dir() and p.resolve() != Path(data).resolve() and p.resolve() not in [q.resolve() for q in res]:
            res.append(p)
    return res


def _has_data(d: Path) -> bool:
    return any((d / n).exists() for n in ("ms", "editions", "launcher.json", "prepared.json", "disc", *RECORDS))


def _move_file(src: Path, dst: Path) -> None:
    """A file or a save folder. Across drives the copy gets its name only when whole, and the original goes only after
    that: a `.moving` leftover is always a partial copy of something still in its place."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    try:
        os.rename(src, dst)
        return
    except OSError:
        pass
    part = dst.with_name(dst.name + ".moving")
    if part.is_dir():
        shutil.rmtree(part)
    elif part.exists():
        part.unlink()
    if src.is_dir():
        shutil.copytree(src, part, symlinks=True)
    else:
        shutil.copy2(src, part)
    os.rename(part, dst)
    if src.is_dir():
        shutil.rmtree(src)
    else:
        src.unlink()


def migrate(data: Path, log: Callable[[str], None] = print) -> bool:
    """-> True when something was moved."""
    data = Path(data)
    stamp = time.strftime("%Y%m%d-%H%M%S")
    moved = False
    for n, src in enumerate(old_dirs(data)):
        if not _has_data(src):
            continue
        try:
            if not data.exists() or not any(data.iterdir()):
                try:
                    if data.exists():
                        data.rmdir()
                    data.parent.mkdir(parents=True, exist_ok=True)
                    os.rename(src, data)
                    log(f"moved {src} -> {data}")
                    moved = True
                    moved_to.append(data)
                    continue
                except OSError:                     # another drive, or in use: the player's own files only
                    data.mkdir(parents=True, exist_ok=True)
            if _merge(src, data, data / BACKUP / f"{stamp}-{n}", log):
                moved = True
                moved_to.append(data)
        except OSError as e:
            log(f"error: could not move everything from {src}: {e} (it stays there)")
            raise MigrateError(src, e) from e
    return moved


def _merge(src: Path, data: Path, backup: Path, log) -> bool:
    moved = False

    def take(a: Path, b: Path, rel: Path) -> None:
        """A save: to its place when that is free, else to the backup."""
        nonlocal moved
        if not a.exists():
            return
        to = b if not b.exists() else backup / rel
        _move_file(a, to)
        if to != b and backup not in backed_up:
            backed_up.append(backup)
        log(f"moved {a} -> {to}")
        moved = True

    if not (data / "disc").exists() and not (data / "prepared.json").exists() and (src / "prepared.json").is_file():
        # the new folder has settings but no game: the prepared one comes too (renamed only; prepared.json last)
        for entry in sorted(src.iterdir(), key=lambda p: p.name == "prepared.json"):
            if entry.name in ("ms", "editions", "launcher.json") or (data / entry.name).exists():
                continue
            try:
                os.rename(entry, data / entry.name)
            except OSError:             # another drive: it is prepared again from the disc
                break
            log(f"moved {entry} -> {data / entry.name}")
            moved = True

    keys = [k for k in metro_edition.EDITIONS if k != metro_edition.DEFAULT]
    # saves: whole folders (PARAM.SFO belongs with its data); the shared Memory Stick, then the older per-edition ones
    for ms in [src / "ms"] + [src / "editions" / k / "ms" for k in keys]:
        saves = ms / "PSP" / "SAVEDATA"
        for save in sorted(saves.iterdir()) if saves.is_dir() else []:
            take(save, metro_edition.shared_ms(data) / "PSP" / "SAVEDATA" / save.name, save.relative_to(src))
    for k in metro_edition.EDITIONS:
        a, b = metro_edition.edition_dir(src, k), metro_edition.edition_dir(data, k)
        if k != metro_edition.DEFAULT and a.is_dir() and not b.exists():
            try:                                    # a whole edition the new folder lacks: no need to prepare it again
                b.parent.mkdir(parents=True, exist_ok=True)
                os.rename(a, b)
                log(f"moved {a} -> {b}")
                moved = True
                continue
            except OSError:
                pass
        for name in RECORDS:
            take(a / name, b / name, (a / name).relative_to(src))
        for folder in ("texpack", "texpack-avideo4", "texpack-dat2"):
            pack = b / folder
            if (a / folder).is_dir() and not (pack.is_dir() and any(pack.iterdir())):
                if pack.is_dir():
                    pack.rmdir()
                _move_file(a / folder, pack)
                log(f"moved {a / folder} -> {pack}")
                moved = True
    if (src / "launcher.json").is_file() and not (data / "launcher.json").exists():
        _move_file(src / "launcher.json", data / "launcher.json")
        moved = True
    return moved
