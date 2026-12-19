"""A newer release of this program: look for it, tell the game, and update when the player asks.

The launcher asks GitHub at most once a day and writes the newer version to <data>/new_version.txt; the game offers it in a
dialog on its title screen. The game's "Check for updates" asks right now: it creates <data>/update_check.req and reads
<data>/update_check.ans. "Update" ends the game (GAME_EXIT_UPDATE) and the launcher updates: an AppImage through AppImage's own
updater (appimageupdatetool, its embedded update information), a .zip / .tar.gz file by file, checked against SHA256SUMS.
Never under RecompLauncher or Quiver: they update the program, and RecompLauncher forbids doing it ourselves.
(Android has its own: AppUpdate.kt.) Adapted from the Portable 3's es_appupdate.
"""
from __future__ import annotations

import json
import os
import platform
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import threading
import time
import urllib.request
import zipfile
from pathlib import Path
from typing import Callable, Mapping, Optional

API = "https://api.github.com/repos/burnermanx/emotionalsense-metro/releases?per_page=30"
API_ENV = "EMOTIONALSENSE_METRO_UPDATE_URL"    # tests only: a local fake of the releases list
PRODUCT = "EmotionalSense-Metro"
NOTICE = "new_version.txt"      # in the data folder: the version the game announces
CACHE = "app_update.json"       # in the data folder: when GitHub was asked and what it had
REQUEST = "update_check.req"    # the game: check now
ANSWER = "update_check.ans"     # a version, "none" or "error"
MARKER = ".app_update_from"     # in the program folder: the *.old files to delete at the next start
DAY = 24 * 3600
# AppImage's updater, fetched only when the player asks for an update of an AppImage
TOOL_URL = ("https://github.com/AppImageCommunity/AppImageUpdate/releases/download/2.0.0-alpha-1-20251018/"
            "appimageupdatetool-x86_64.AppImage")
TOOL_SHA256 = "d976cdac667b03dee8cb23fb95ef74b042c406c5cbab3ff294d2b16efeaff84f"
_VER = re.compile(r"^v?(\d+)\.(\d+)\.(\d+)(?:-rc(\d+))?$")
_FINAL = 1 << 30                # a final release sorts after its candidates

Progress = Callable[[float], None]
Cancel = Callable[[], bool]


class UpdateError(RuntimeError):
    pass


def parse_version(s: str) -> Optional[tuple]:
    """(major, minor, patch, rc) of 'v0.1.0-rc3' / '0.1.0'; None for anything else (a dependency mirror's tag)."""
    m = _VER.match(str(s).strip())
    if not m:
        return None
    return (int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4)) if m.group(4) else _FINAL)


def is_newer(candidate: str, current: str) -> bool:
    a, b = parse_version(candidate), parse_version(current)
    return bool(a and b and a > b)


def newest(releases: list, current: str) -> Optional[dict]:
    """The highest release above `current`. A final install is only offered final releases, a candidate both."""
    cur = parse_version(current)
    if not cur:
        return None
    best, top = None, cur
    for r in releases:
        v = parse_version(r.get("tag_name", ""))
        if not v or v <= top or r.get("draft") or (cur[3] == _FINAL and (v[3] != _FINAL or r.get("prerelease"))):
            continue
        best, top = r, v
    return best


def managed(env: Mapping = os.environ) -> bool:
    """A launcher keeps this install (Quiver's "open the app's own window" leaves only RECOMPLAUNCHER_DATA)."""
    return bool(env.get("RECOMPLAUNCHER") or env.get("RECOMPLAUNCHER_DATA"))


def package_suffix(env: Mapping = os.environ) -> Optional[str]:
    """The tail of this install's package name, or None (a source checkout: nothing to update)."""
    if platform.machine().lower() not in ("x86_64", "amd64"):
        return None
    if env.get("APPIMAGE"):
        return "linux-x86_64.AppImage"
    if not getattr(sys, "frozen", False):
        return None
    if sys.platform.startswith("win"):
        return "windows-x86_64.zip"
    return "linux-x86_64.tar.gz" if sys.platform.startswith("linux") else None


def supported(env: Mapping = os.environ) -> bool:
    return not managed(env) and bool(package_suffix(env) or env.get(API_ENV))


def allowed(cfg: Mapping, env: Mapping = os.environ) -> bool:
    """The daily check. "Check for updates" in the game only needs supported()."""
    return supported(env) and str(cfg.get("app_update_check", "on")) != "off"


def _get(url: str, timeout: float = 8.0) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": "EmotionalSense-Metro-launcher", "Accept": "application/vnd.github+json"})
    kw = {}
    if url.startswith("https"):
        import metro_texdl
        kw["context"] = metro_texdl.ssl_context()
    with urllib.request.urlopen(req, timeout=timeout, **kw) as r:
        return r.read(8 << 20)


def _releases() -> list:
    return json.loads(_get(os.environ.get(API_ENV) or API))


def _write_notice(data: Path, current: str, latest: str) -> None:
    f = data / NOTICE
    if is_newer(latest, current):
        data.mkdir(parents=True, exist_ok=True)
        tmp = f.with_suffix(".tmp")
        tmp.write_text(latest.lstrip("v") + "\n", encoding="utf-8")
        os.replace(tmp, f)
    else:
        f.unlink(missing_ok=True)


def _cache(data: Path) -> dict:
    try:
        d = json.loads((data / CACHE).read_text(encoding="utf-8"))
        return d if isinstance(d, dict) else {}
    except (OSError, ValueError):
        return {}


def refresh(data: Path, current: str, now: float, log: Callable[[str], None] = lambda s: None,
            notice: bool = True) -> Optional[str]:
    """Ask GitHub and remember the answer: the newer version, "" for none, None when it could not be asked (only logged,
    and asked again next start). `notice` off: the game is not to bring it up by itself."""
    try:
        rel = newest(_releases(), current)
        latest = str(rel["tag_name"]).lstrip("v") if rel else ""
        data.mkdir(parents=True, exist_ok=True)
        (data / CACHE).write_text(json.dumps({"last": now, "latest": latest}) + "\n", encoding="utf-8")
        if notice:
            _write_notice(data, current, latest)
        return latest
    except Exception as e:                      # noqa: BLE001  never in the player's way
        log(f"update check failed: {e}")
        return None


def answer_request(data: Path, cfg: Mapping, current: str, log: Callable[[str], None] = lambda s: None) -> bool:
    """The game's "Check for updates", if it asked."""
    req = data / REQUEST
    if not req.exists():
        return False
    req.unlink()
    latest = refresh(data, current, time.time(), log, notice=allowed(cfg))
    tmp = data / (ANSWER + ".tmp")
    tmp.write_text(("error" if latest is None else latest or "none") + "\n", encoding="utf-8")
    os.replace(tmp, data / ANSWER)
    return True


_watched: set = set()


def _watch(data: Path, cfg: Mapping, current: str, log: Callable[[str], None]) -> None:
    """One thread for as long as the launcher lives (it waits for the game it started)."""
    if data in _watched:
        return
    _watched.add(data)
    (data / REQUEST).unlink(missing_ok=True)     # left by a run nobody answered

    def loop() -> None:
        while True:
            try:
                answer_request(data, cfg, current, log)
            except OSError as e:
                log(f"update check failed: {e}")
            time.sleep(0.5)
    threading.Thread(target=loop, daemon=True).start()


def start(data: Path, cfg: Mapping, current: str, now: Optional[float] = None,
          log: Callable[[str], None] = lambda s: None) -> Optional[threading.Thread]:
    """Before a game starts: listen to the game, the notice from the last answer, and (a day later) a new question."""
    data, now = Path(data), time.time() if now is None else now
    try:
        if supported():
            _watch(data, cfg, current, log)
        if not allowed(cfg):
            (data / NOTICE).unlink(missing_ok=True)
            return None
        c = _cache(data)
        _write_notice(data, current, str(c.get("latest", "")))
        if now - float(c.get("last") or 0) < DAY:
            return None
    except (OSError, ValueError) as e:
        log(f"update check failed: {e}")
        return None
    t = threading.Thread(target=refresh, args=(data, current, now, log), daemon=True)
    t.start()
    return t


# -- updating ----------------------------------------------------------------

def parse_sums(text: str) -> dict:
    """SHA256SUMS ('<hex>  <name>' or '<hex> *<name>') -> {name: hex}."""
    out = {}
    for ln in text.splitlines():
        m = re.match(r"^([0-9a-fA-F]{64}) [ *](.+)$", ln.strip("\r\n"))
        if m:
            out[m.group(2).strip()] = m.group(1).lower()
    return out


def find_package(current: str, suffix: str) -> dict:
    """{version, name, url, sha256} of the newer release's package for this install; UpdateError when there is none."""
    rel = newest(_releases(), current)
    if not rel:
        raise UpdateError("no newer release")
    ver = str(rel["tag_name"]).lstrip("v")
    name = f"{PRODUCT}-{ver}-{suffix}"
    assets = {a["name"]: a["browser_download_url"] for a in rel.get("assets", [])
              if "name" in a and "browser_download_url" in a}
    if name not in assets or "SHA256SUMS" not in assets:
        raise UpdateError(f"the release {ver} has no {name}")
    sha = parse_sums(_get(assets["SHA256SUMS"]).decode("utf-8", "replace")).get(name)
    if not sha:
        raise UpdateError(f"no checksum for {name}")
    return {"version": ver, "name": name, "url": assets[name], "sha256": sha, "zsync": assets.get(name + ".zsync")}


def _extract(pkg: Path, tmp: Path) -> Path:
    """Unpack into tmp (members outside it refused) and return the program folder inside."""
    shutil.rmtree(tmp, ignore_errors=True)
    tmp.mkdir(parents=True)
    root = tmp.resolve()

    def inside(name: str) -> None:
        t = (tmp / name).resolve()
        if t != root and root not in t.parents:
            raise UpdateError(f"unsafe path {name}")

    if pkg.name.endswith(".zip"):
        with zipfile.ZipFile(pkg) as z:
            for n in z.namelist():
                inside(n)
            z.extractall(tmp)
    else:
        with tarfile.open(pkg) as tf:
            for m in tf.getmembers():
                inside(m.name)
            tf.extractall(tmp, **({"filter": "data"} if hasattr(tarfile, "data_filter") else {}))
    top = list(tmp.iterdir())
    if len(top) != 1 or not top[0].is_dir():
        raise UpdateError("unexpected package layout")
    return top[0]


_move = shutil.move       # the tests make it fail half way


def install_tree(pkg: Path, appdir: Path) -> None:
    """Swap the program files one by one: an existing file is renamed to <name>.old (allowed for a running .exe / loaded
    DLL), the new one moves in; any failure undoes every step. Only files that are in the package are touched."""
    tmp = appdir.with_name(appdir.name + ".update")
    done: list = []
    try:
        src = _extract(pkg, tmp)
        for p in sorted(src.rglob("*")):
            if not (p.is_file() or p.is_symlink()):
                continue
            dst = appdir / p.relative_to(src)
            dst.parent.mkdir(parents=True, exist_ok=True)
            old = None
            if dst.exists() or dst.is_symlink():
                old = dst.with_name(dst.name + ".old")
                old.unlink(missing_ok=True)
                os.rename(dst, old)
            done.append((dst, old))
            _move(str(p), str(dst))
    except BaseException as e:
        for dst, old in reversed(done):
            try:
                if dst.exists() or dst.is_symlink():
                    dst.unlink()
                if old is not None:
                    os.rename(old, dst)
            except OSError:
                pass
        shutil.rmtree(tmp, ignore_errors=True)
        if isinstance(e, UpdateError):
            raise
        raise UpdateError(str(e)) from e
    shutil.rmtree(tmp, ignore_errors=True)
    (appdir / MARKER).write_text("".join(f"{o.relative_to(appdir)}\n" for _, o in done if o is not None), encoding="utf-8")


def cleanup_old(appdir: Path) -> int:
    """At the start after an update: delete the *.old files it left."""
    mk = appdir / MARKER
    try:
        names = mk.read_text(encoding="utf-8").splitlines()
    except OSError:
        return 0
    n = 0
    for rel in names:
        if rel.endswith(".old") and ".." not in Path(rel).parts and not Path(rel).is_absolute():
            try:
                (appdir / rel).unlink()
                n += 1
            except OSError:
                pass
    mk.unlink(missing_ok=True)
    return n


def run_appimage_tool(tool: Path, appimage: Path, progress: Progress, cancelled: Cancel, zsync: Optional[str] = None) -> None:
    """appimageupdatetool writes the new AppImage beside the old one, which it leaves as it was."""
    import metro_env
    env = metro_env.child_env()
    env["APPIMAGE_EXTRACT_AND_RUN"] = "1"       # it is an AppImage itself: no FUSE needed
    # the release we chose, not the channel in the AppImage: a dependency mirror published later would come first in it
    source = ["-u", "zsync|" + zsync] if zsync else []
    p = subprocess.Popen([str(tool), *source, str(appimage)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env,
                         cwd=str(appimage.parent))
    tail = b""
    while True:
        chunk = p.stdout.read1(4096)
        if not chunk:
            break
        tail = (tail + chunk)[-2000:]
        found = re.findall(rb"(\d+(?:\.\d+)?)% done", tail)
        if found:
            progress(min(1.0, float(found[-1]) / 100.0))
        if cancelled():
            p.kill()
    p.wait()
    if cancelled():
        import metro_texdl
        raise metro_texdl.Cancelled("cancelled")
    if p.returncode != 0:
        raise UpdateError("appimageupdatetool: " + " ".join(tail.decode("utf-8", "replace").split())[-300:])


def update_appimage(info: dict, data: Path, appimage: Path, progress: Progress, cancelled: Cancel,
                    run_tool=run_appimage_tool) -> None:
    """AppImage's own update (zsync, only the changed blocks), checked, then moved over the old file: the same path, so a
    Steam shortcut or a menu entry still starts it."""
    import metro_texdl
    tool = data / "tools" / "appimageupdatetool"
    metro_texdl.download(TOOL_URL, TOOL_SHA256, tool, lambda f: None, cancelled)
    tool.chmod(tool.stat().st_mode | stat.S_IXUSR)
    new = appimage.with_name(info["name"])
    if new == appimage:
        raise UpdateError("the new file would have the name of the running one")
    run_tool(tool, appimage, progress, cancelled, info.get("zsync"))
    if not new.is_file():
        raise UpdateError(f"the updater wrote no {info['name']}")
    if metro_texdl.sha256_file(new) != info["sha256"]:
        new.unlink()
        raise UpdateError("the downloaded file does not match SHA256SUMS")
    new.chmod(new.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    os.replace(new, appimage)


def apply(data: Path, current: str, progress: Progress = lambda f: None, cancelled: Cancel = lambda: False) -> list:
    """The whole update. Returns the command that starts the new program; a failure leaves the installed one as it was."""
    import metro_texdl
    appimage = os.environ.get("APPIMAGE")
    suffix = package_suffix()
    if managed() or not suffix:
        raise UpdateError("this install is not updated by the program itself")
    info = find_package(current, suffix)
    if appimage:
        update_appimage(info, Path(data), Path(appimage), progress, cancelled)
        cmd = [appimage]
    else:
        exe = Path(sys.executable)
        tmp = exe.parent.with_name(exe.parent.name + ".download")
        try:
            metro_texdl.download(info["url"], info["sha256"], tmp / info["name"], progress, cancelled)
            install_tree(tmp / info["name"], exe.parent)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
        cmd = [str(exe)]
    (Path(data) / NOTICE).unlink(missing_ok=True)
    return cmd


def restart(cmd: list) -> None:
    """Start the new program (the system's environment, not this bundle's); the caller quits."""
    import metro_env
    subprocess.Popen(cmd, env=metro_env.child_env(), cwd=str(Path(cmd[0]).parent),
                     start_new_session=not sys.platform.startswith("win"))
