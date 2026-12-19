#!/usr/bin/env python3
"""devbridge: development-only remote test bench (Steam Deck, Linux PCs) over SSH + rsync.

    devbridge.py pair <user@host>            check SSH key, SDL2, Vulkan, glibc; save the profile
    devbridge.py push --data DIR [--game BIN] [--pack FILE] [--build sniper]
    devbridge.py install-shortcut            (once) non-Steam shortcut for Game mode (gamescope)
    devbridge.py run [--mode desktop|game] [game options...]
    devbridge.py status | stop | logs | tail [-f]

Python stdlib only. `--transport local` runs the same commands without ssh (tests, same machine).
Game data only ever goes to the user's own device; nothing is sent to any external service.
See docs/devbridge.md.
"""
from __future__ import annotations

import argparse
import ipaddress
import json
import os
import re
import shlex
import shutil
import struct
import subprocess
import sys
import time
import zlib
from datetime import datetime
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
PROFILE = Path(os.environ.get("DEVBRIDGE_PROFILE", "~/.config/emotionalsense-metro/devbridge.json")).expanduser()
CACHE = Path(os.environ.get("DEVBRIDGE_CACHE", "~/.cache/metro-study/remote")).expanduser()
BIN = "emotionalsense-metro-shell"   # what runs on the device; the game is libmetro_game_<edition>.so beside it
SHORTCUT_NAME = "EmotionalSense-Metro (dev)"
SNIPER_IMAGE = "registry.gitlab.steamos.cloud/steamrt/sniper/sdk"
DATA_DIRS = ("disc", "module", "ms")

# Runs on the device, in both modes: options come from next-run.args (shell-quoted).
RUNNER = r"""#!/bin/sh
d=$(cd "$(dirname "$0")" && pwd)
eval "set -- $(cat "$d/next-run.args" 2>/dev/null)"
rm -f "$d/run.exit" "$d/run.end" "$d/data/logs/perf.log"
[ -f "$d/next-run.env" ] && . "$d/next-run.env"   # export lines for what only the launcher would set (e.g. Son of Sun full)
date +%s > "$d/run.start"
echo $$ > "$d/run.pid"
s=$(printf '\037'); ce="$d/bin/libmetro_game_ce_kr.so"; bs="$d/bin/libmetro_game_bs_kr.so"
cd "$d/data" || exit 1
if [ -f "$ce" ] && [ -f "$bs" ] && [ -d editions/bs_kr ]; then   # both games: the title shortcut switches between them
  ms="$d/data/ms"; sv="$ms/PSP/SAVEDATA"
  set -- --start bs --switch --config "$d/data" --fullscreen auto \
    --game "ce=$ce$s$d/data$s$ms" --save "ce=$sv/ULKS46190/SD.BIN" --game-arg ce=--edition --game-arg ce=ce_kr \
    --game "bs=$bs$s$d/data/editions/bs_kr$s$ms" --save "bs=$sv/ULKS46189/SD.BIN" --game-arg bs=--edition --game-arg bs=bs_kr \
    -- "$@"
else
  lib=$(ls "$d"/bin/libmetro_game_*.so | head -1)
  ed=${lib##*libmetro_game_}; ed=${ed%.so}
  set -- --start g --game "g=$lib$s$d/data" --game-arg "g=--edition" --game-arg "g=$ed" --fullscreen auto -- "$@"
fi
"$d/bin/emotionalsense-metro-shell" "$@" > "$d/game.out" 2>&1 &
c=$!
trap 'kill $c 2>/dev/null' TERM INT
wait $c
r=$?
wait $c 2>/dev/null
echo $r > "$d/run.exit"
date +%s > "$d/run.end"
rm -f "$d/run.pid"
"""

# ---------------------------------------------------------------- host filter

def host_allowed(target: str) -> bool:
    """LAN only: RFC1918, loopback, link-local, .local, localhost."""
    h = target.rsplit("@", 1)[-1]
    if h.startswith("[") and "]" in h:
        h = h[1:h.index("]")]
    elif h.count(":") == 1:
        h = h.split(":")[0]
    if h.lower() == "localhost" or h.lower().endswith(".local"):
        return True
    try:
        ip = ipaddress.ip_address(h)
    except ValueError:
        return False
    return ip.is_private or ip.is_loopback or ip.is_link_local


# ---------------------------------------------------------------- steam shortcut

def shortcut_appid(exe: str, name: str) -> int:
    """Steam's id for a non-Steam shortcut: crc32(quoted exe + name) | 0x80000000."""
    return (zlib.crc32((f'"{exe}"' + name).encode()) & 0xFFFFFFFF) | 0x80000000


def shortcut_id64(appid: int) -> int:
    return (appid << 32) | 0x02000000


def vdf_parse(b: bytes, i: int = 0):
    """Minimal binary VDF (types 0 map, 1 string, 2 int32, 8 end). Returns (dict, next index)."""
    out = {}
    while i < len(b):
        t = b[i]; i += 1
        if t == 8:
            return out, i
        j = b.index(b"\0", i); key = b[i:j].decode("utf-8", "replace"); i = j + 1
        if t == 0:
            out[key], i = vdf_parse(b, i)
        elif t == 1:
            j = b.index(b"\0", i); out[key] = b[i:j].decode("utf-8", "replace"); i = j + 1
        elif t == 2:
            out[key] = struct.unpack_from("<I", b, i)[0]; i += 4
        else:
            raise ValueError(f"unsupported VDF type {t}")
    return out, i


def vdf_dump(d: dict) -> bytes:
    o = b""
    for k, v in d.items():
        kb = str(k).encode() + b"\0"
        if isinstance(v, dict):
            o += b"\0" + kb + vdf_dump(v)
        elif isinstance(v, int):
            o += b"\2" + kb + struct.pack("<I", v)
        else:
            o += b"\1" + kb + str(v).encode() + b"\0"
    return o + b"\x08"


def shortcuts_find(vdf: dict, exe: str):
    for e in vdf.get("shortcuts", {}).values():
        if e.get("Exe", e.get("exe", "")).strip('"') == exe:
            return e
    return None


def shortcuts_add(vdf: dict, exe: str, name: str, start_dir: str) -> int:
    appid = shortcut_appid(exe, name)
    sc = vdf.setdefault("shortcuts", {})
    sc[str(len(sc))] = {"appid": appid, "AppName": name, "Exe": f'"{exe}"', "StartDir": f'"{start_dir}"',
                        "icon": "", "ShortcutPath": "", "LaunchOptions": "", "IsHidden": 0, "AllowDesktopConfig": 1,
                        "AllowOverlay": 1, "OpenVR": 0, "Devkit": 0, "LastPlayTime": 0, "tags": {}}
    return appid


# ---------------------------------------------------------------- binary compatibility

def parse_glibc(s: str):
    m = re.findall(r"(\d+)\.(\d+)", s)
    return tuple(int(x) for x in m[-1]) if m else None


def required_glibc(binary: Path):
    """Highest GLIBC_x.y symbol version the binary needs (objdump -T), or None."""
    p = subprocess.run(["objdump", "-T", str(binary)], capture_output=True, text=True)
    v = [tuple(map(int, m)) for m in re.findall(r"GLIBC_(\d+)\.(\d+)", p.stdout)]
    return max(v) if v else None


def sniper_cmd(runtime: str, gen: Path, build: Path, edition: str, tree: Path = REPO):
    """Container command that builds the game against the Steam Runtime sniper SDK."""
    inner = (f"cmake -S /src -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DMETRO_GEN_DIR=/gen "
             f"-DMETRO_EDITION={edition} -DMETRO_SHELL_LIB=ON && cmake --build /build --target emotionalsense-metro {BIN} -j")
    return [runtime, "run", "--rm", "-v", f"{tree}:/src:ro", "-v", f"{gen}:/gen:ro", "-v", f"{build}:/build",
            SNIPER_IMAGE, "sh", "-c", inner]


# ---------------------------------------------------------------- transport

class Bridge:
    def __init__(self, host: str, remote: str, local: bool, ssh_opts=()):
        self.host, self.remote, self.local, self.ssh_opts = host, remote.rstrip("/"), local, list(ssh_opts)

    def ssh_cmd(self, cmd: str, tty=False):
        if self.local:
            return ["sh", "-c", cmd]
        return ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=8", *self.ssh_opts, *(["-t"] if tty else []), self.host, cmd]

    def rsync_cmd(self, srcs, dst: str, to_remote: bool, extra=()):
        base = ["rsync", "-a", "--partial", *extra]
        if not self.local:
            base += ["-e", "ssh -o BatchMode=yes " + " ".join(map(shlex.quote, self.ssh_opts))]
            pre = self.host + ":"
        else:
            pre = ""
        if to_remote:
            return base + [str(s) for s in srcs] + [pre + dst]
        return base + [pre + s for s in srcs] + [dst]

    def sh(self, cmd: str, check=True, input=None) -> subprocess.CompletedProcess:
        p = subprocess.run(self.ssh_cmd(cmd), capture_output=True, text=True, input=input)
        if check and p.returncode:
            raise SystemExit(f"remote command failed ({p.returncode}): {cmd}\n{p.stderr.strip()}")
        return p

    def rs(self, srcs, dst, to_remote, extra=(), ok=(0,)):
        r = subprocess.run(self.rsync_cmd(srcs, dst, to_remote, extra))
        if r.returncode not in ok:
            raise SystemExit(f"rsync failed ({r.returncode})")

    def q(self, name: str) -> str:
        return shlex.quote(f"{self.remote}/{name}")


def load_profile():
    try:
        return json.loads(PROFILE.read_text())
    except (OSError, ValueError):
        raise SystemExit(f"no profile at {PROFILE}: run `devbridge.py pair <user@host>` first")


def save_profile(p: dict):
    PROFILE.parent.mkdir(parents=True, exist_ok=True)
    PROFILE.write_text(json.dumps(p, indent=2) + "\n")


def bridge_from(p: dict) -> Bridge:
    return Bridge(p["host"], p["remote"], p.get("transport") == "local", p.get("ssh_opts", []))


# ---------------------------------------------------------------- commands

PROBE = r"""echo "uname=$(uname -sr)"
. /etc/os-release 2>/dev/null; echo "os=${PRETTY_NAME:-unknown}"
echo "glibc=$(ldd --version 2>&1 | head -1)"
echo "sdl2=$(ldconfig -p 2>/dev/null | grep -c 'libSDL2-2.0.so.0')"
echo "vulkan=$(ldconfig -p 2>/dev/null | grep -c 'libvulkan.so.1')"
echo "gpu=$(vulkaninfo --summary 2>/dev/null | sed -n 's/^ *deviceName *= *//p' | head -1)"
echo "home=$HOME"
"""


def cmd_pair(a):
    local = a.transport == "local"
    if not local and not host_allowed(a.target) and not a.allow_remote:
        raise SystemExit(f"{a.target} is not on the local network (RFC1918, .local, link-local); pass --allow-remote to override")
    remote = a.remote or ("~/emotionalsense-metro-dev" if not local else str(Path("~/.cache/metro-study/devbridge-remote").expanduser()))
    b = Bridge(a.target, remote, local, a.ssh_opt or [])
    p = b.sh(PROBE, check=False)
    if p.returncode:
        raise SystemExit(f"cannot reach {a.target} with a key ({p.stderr.strip()}).\n"
                         "Create and install a key once (this tool never stores a password):\n"
                         f"  ssh-keygen -t ed25519   # if you have none\n  ssh-copy-id {a.target}\n"
                         "On the Deck, set a password with `passwd` and enable sshd: `sudo systemctl enable --now sshd`.")
    info = dict(l.split("=", 1) for l in p.stdout.splitlines() if "=" in l)
    if info.get("sdl2") == "0":
        print("warning: libSDL2 not found on the device")
    if info.get("vulkan") == "0":
        print("warning: Vulkan loader (libvulkan.so.1) not found on the device")
    glibc = parse_glibc(info.get("glibc", ""))
    home = info.get("home", "")
    if remote.startswith("~"):
        remote = home + remote[1:]
    prof = {"host": a.target, "remote": remote, "transport": a.transport, "allow_remote": bool(a.allow_remote),
            "ssh_opts": a.ssh_opt or [], "glibc": ".".join(map(str, glibc)) if glibc else None,
            "uname": info.get("uname"), "os": info.get("os"), "gpu": info.get("gpu") or None}
    save_profile(prof)
    print(f"paired {a.target}: {prof['os']}, glibc {prof['glibc']}, GPU {prof['gpu']}\nprofile: {PROFILE}")


def install_runner(b: Bridge):
    b.sh(f"mkdir -p {b.q('bin')} {b.q('data')} && cat > {b.q('run-dev.sh')} && chmod +x {b.q('run-dev.sh')}", input=RUNNER)


def build_commit(tree=REPO) -> str:
    p = subprocess.run(["git", "-C", str(tree), "describe", "--always", "--dirty"], capture_output=True, text=True)
    return p.stdout.strip() or "unknown"


def cmd_push(a):
    prof = load_profile()
    b = bridge_from(prof)
    data = Path(a.data).expanduser().resolve()
    edition = os.environ.get("METRO_EDITION", "ce_kr")
    game = Path(a.game).expanduser() if a.game else data / "game" / f"libmetro_game_{edition}.so"   # the shell is in ../shell/ beside it
    if a.build == "sniper":
        rt = shutil.which("podman") or shutil.which("docker")
        if not rt:
            raise SystemExit("--build sniper needs podman or docker (install one, e.g. `sudo pacman -S podman`)")
        bd = Path("~/.cache/metro-study/devbridge-build").expanduser(); bd.mkdir(parents=True, exist_ok=True)
        subprocess.run(sniper_cmd(Path(rt).name, data / "gen", bd, edition), check=True)
        game = bd / "game" / f"libmetro_game_{edition}.so"
    if not game.is_file():
        raise SystemExit(f"game binary not found: {game}")
    libs, subs = [game], [""]
    other = data / "editions" / "bs_kr" / "game" / "libmetro_game_bs_kr.so"
    if edition == "ce_kr" and other.is_file():   # Black Square rides along, the runner starts both
        libs.append(other)
        subs.append("editions/bs_kr/")
    have = parse_glibc(prof.get("glibc") or "")
    for lib in libs:
        need = required_glibc(lib)
        if need and have and need > have:
            raise SystemExit(f"the binary needs glibc {need[0]}.{need[1]} but the device has {have[0]}.{have[1]}.\n"
                             "Build against the Steam Runtime instead: push --build sniper (needs podman or docker).")
    install_runner(b)
    shell = game.parent.parent / "shell" / BIN
    if not shell.is_file():
        raise SystemExit(f"shell not found: {shell}")
    b.sh(f"rm -f {b.q('bin')}/libmetro_game_*.so")
    for lib in libs:
        b.rs([lib], f"{b.remote}/bin/{lib.name}", True)
    b.rs([shell], f"{b.remote}/bin/{BIN}", True)
    for sub in subs:
        disc = (data / sub / "disc").resolve()
        for d in DATA_DIRS:
            src = data / sub / d
            if src.exists() and src.resolve() == disc and d != "disc":  # `module` is a link to `disc`: do not duplicate it
                b.sh(f"cd {b.q('data')}/{sub} && rm -rf {d} && ln -s disc {d}")
            elif src.is_dir():
                b.sh(f"mkdir -p {b.q('data')}/{sub}{d}")
                b.rs([f"{src.resolve()}/"], f"{b.remote}/data/{sub}{d}/", True)
    if a.pack:
        b.rs([Path(a.pack).expanduser()], f"{b.remote}/data/", True)
    b.sh(f"echo {shlex.quote(build_commit())} > {b.q('BUILD')}")
    print(f"pushed to {prof['host']}:{b.remote} (build {build_commit()})")


def detect_mode(b: Bridge) -> str:
    p = b.sh("pgrep -x gamescope >/dev/null || pgrep -x gamescope-sessi >/dev/null "
             "|| systemctl --user show-environment 2>/dev/null | grep -q '^GAMESCOPE_WAYLAND_DISPLAY=' && echo game || echo desktop",
             check=False)
    return "game" if p.stdout.strip() == "game" else "desktop"


def write_meta(b: Bridge, prof: dict, mode: str, opts: list):
    meta = {"host": prof["host"], "uname": prof.get("uname"), "os": prof.get("os"), "glibc": prof.get("glibc"),
            "gpu": prof.get("gpu"), "build": None, "mode": mode, "options": opts,
            "start": datetime.now().astimezone().isoformat(timespec="seconds")}
    meta["build"] = b.sh(f"cat {b.q('BUILD')} 2>/dev/null", check=False).stdout.strip() or None
    b.sh(f"cat > {b.q('meta.json')}", input=json.dumps(meta))


def alive(b: Bridge) -> bool:
    return b.sh(f"p=$(cat {b.q('run.pid')} 2>/dev/null) && kill -0 $p 2>/dev/null", check=False).returncode == 0


def cmd_run(a):
    prof = load_profile()
    b = bridge_from(prof)
    if alive(b):
        raise SystemExit("a run is already active on the device (use `stop`)")
    mode = a.mode or detect_mode(b)
    opts = a.game_args
    if opts[:1] == ["--"]:
        opts = opts[1:]
    install_runner(b)
    b.sh(f"cat > {b.q('next-run.args')}", input=shlex.join(opts))
    write_meta(b, prof, mode, opts)
    b.sh(f"rm -f {b.q('run.exit')} {b.q('run.end')}")
    if mode == "game":
        if not prof.get("shortcut_id64"):
            raise SystemExit("no shortcut yet: run `install-shortcut` first, or use --mode desktop")
        env = "XDG_RUNTIME_DIR=/run/user/$(id -u) DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/$(id -u)/bus"
        b.sh(f"{env} steam -ifrunning steam://rungameid/{prof['shortcut_id64']} >/dev/null 2>&1 &", check=False)
        for _ in range(a.wait):
            if alive(b):
                print(f"started in Game mode (gamescope) via Steam, id {prof['shortcut_id64']}")
                return
            time.sleep(1)
        raise SystemExit("Steam did not start the shortcut remotely. On the Deck: Library > Non-Steam > "
                         f"\"{SHORTCUT_NAME}\" > Play (options are already in place); then use `status`/`logs`.")
    run = b.q("run-dev.sh")
    envs = "DISPLAY=${DISPLAY:-:0} XDG_RUNTIME_DIR=/run/user/$(id -u)"
    use_sd = a.spawn == "systemd" or (a.spawn == "auto" and not b.local)
    if use_sd:
        cmd = (f"if command -v systemd-run >/dev/null; then systemd-run --user --collect --unit=metro-dev "
               f"-E DISPLAY=${{DISPLAY:-:0}} -E WAYLAND_DISPLAY=${{WAYLAND_DISPLAY:-}} {run}; "
               f"else {envs} nohup {run} >/dev/null 2>&1 & fi")
    else:
        cmd = f"{envs} nohup {run} >/dev/null 2>&1 &"
    b.sh(cmd)
    for _ in range(a.wait):
        if alive(b) or b.sh(f"test -f {b.q('run.exit')}", check=False).returncode == 0:
            print("started in Desktop mode")
            return
        time.sleep(1)
    raise SystemExit("the game did not start; see `logs`")


def cmd_stop(a):
    b = bridge_from(load_profile())
    b.sh(f"p=$(cat {b.q('run.pid')} 2>/dev/null) && kill -TERM $p")
    for _ in range(15):
        if not alive(b):
            print("stopped")
            return
        time.sleep(1)
    raise SystemExit("still running after 15 s")


def cmd_status(a):
    b = bridge_from(load_profile())
    ex = b.sh(f"cat {b.q('run.exit')} 2>/dev/null", check=False).stdout.strip()
    print("running" if alive(b) else f"not running (exit code {ex or 'n/a'})")


PERF_RE = re.compile(r"perf\[\d+\]:.*?\bshown/s=([\d.]+)")
ERR_RE = re.compile(r"error|fatal|crash|assert|segfault|sigsegv|abort|failed", re.I)


def build_session(meta: dict, out_text: str, perf_text: str, exit_code, start, end) -> dict:
    fps = [float(x) for x in PERF_RE.findall(perf_text) if float(x) > 0]
    errs = [l for l in out_text.splitlines() if ERR_RE.search(l)][-10:]
    return {**meta, "start": meta.get("start") or start, "end": end, "exit_code": exit_code,
            "fps_avg": round(sum(fps) / len(fps), 1) if fps else None, "fps_min": min(fps) if fps else None,
            "error_tail": errs}


def cmd_logs(a):
    prof = load_profile()
    b = bridge_from(prof)
    dest = CACHE / re.sub(r"[^\w.-]", "_", prof["host"]) / datetime.now().strftime("%Y%m%d-%H%M%S")
    dest.mkdir(parents=True)
    r = b.remote
    b.rs([f"{r}/game.out", f"{r}/meta.json", f"{r}/BUILD", f"{r}/run.exit", f"{r}/run.end", f"{r}/next-run.args"],
         str(dest) + "/", False, ["--ignore-missing-args"])
    b.rs([f"{r}/data/logs/"], str(dest / "logs") + "/", False, ["--ignore-missing-args"], ok=(0, 23))  # 23: no logs/ yet
    rd = lambda n: (dest / n).read_text(errors="replace") if (dest / n).is_file() else ""
    perf = rd("logs/perf.log")
    meta = json.loads(rd("meta.json") or "{}")
    ec = rd("run.exit").strip()
    sess = build_session(meta, rd("game.out"), perf, int(ec) if ec else None, None,
                         datetime.fromtimestamp(int(rd("run.end"))).astimezone().isoformat(timespec="seconds") if rd("run.end").strip() else None)
    (dest / "session.json").write_text(json.dumps(sess, indent=2) + "\n")
    print(dest)


def cmd_tail(a):
    b = bridge_from(load_profile())
    c = b.ssh_cmd(f"tail -n 50 {'-f ' if a.follow else ''}{b.q('game.out')}")
    os.execvp(c[0], c)


STEAM_VDF = "$(ls -d ~/.steam/steam/userdata/*/config 2>/dev/null | head -1)/shortcuts.vdf"


def cmd_install_shortcut(a):
    prof = load_profile()
    b = bridge_from(prof)
    install_runner(b)
    exe = f"{b.remote}/run-dev.sh"
    vdf_path = b.sh(f"echo {STEAM_VDF}").stdout.strip()
    # shortcuts.vdf is binary: move it with rsync, not through a text pipe
    tmp = CACHE / "shortcuts.vdf"; tmp.parent.mkdir(parents=True, exist_ok=True)

    def pull():
        tmp.unlink(missing_ok=True)
        subprocess.run(b.rsync_cmd([vdf_path], str(tmp), False, ["--ignore-missing-args"]))
        return vdf_parse(tmp.read_bytes())[0] if tmp.is_file() else {"shortcuts": {}}

    vdf = pull()
    ent = shortcuts_find(vdf, exe)
    if ent is None:
        if b.sh("pgrep -x steam >/dev/null", check=False).returncode != 0:
            ts = int(time.time())
            b.sh(f"cp -p {shlex.quote(vdf_path)} {shlex.quote(vdf_path)}.bak-{ts} 2>/dev/null || true")
            shortcuts_add(vdf, exe, SHORTCUT_NAME, b.remote)
            tmp.write_bytes(vdf_dump(vdf))
            b.rs([tmp], vdf_path, True)
            ent = shortcuts_find(vdf, exe)
        elif b.sh("command -v steamos-add-to-steam", check=False).returncode == 0:
            b.sh(f"steamos-add-to-steam {shlex.quote(exe)}", check=False)
            for _ in range(15):
                time.sleep(1)
                ent = shortcuts_find(pull(), exe)
                if ent:
                    break
        else:
            raise SystemExit("Steam is running and steamos-add-to-steam is missing. Close Steam on the device and "
                             "re-run, or add the non-Steam game by hand (Add a Non-Steam Game > run-dev.sh).")
    if ent is None:
        raise SystemExit(f"shortcut not registered. Add {exe} as a non-Steam game by hand, named \"{SHORTCUT_NAME}\".")
    appid = ent.get("appid") or shortcut_appid(exe, ent.get("AppName", SHORTCUT_NAME))
    prof["shortcut_appid"], prof["shortcut_id64"] = appid, shortcut_id64(appid)
    save_profile(prof)
    print(f"shortcut ready, id64 {prof['shortcut_id64']} (restart Steam on the device if it was added with Steam closed)")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("pair"); p.add_argument("target"); p.add_argument("--remote")
    p.add_argument("--transport", choices=("ssh", "local"), default="ssh"); p.add_argument("--allow-remote", action="store_true")
    p.add_argument("--ssh-opt", action="append", help="extra ssh option, e.g. -p -o Port=2222")
    p.set_defaults(f=cmd_pair)
    p = sub.add_parser("push"); p.add_argument("--data", required=True); p.add_argument("--game"); p.add_argument("--pack")
    p.add_argument("--build", choices=("sniper",)); p.set_defaults(f=cmd_push)
    p = sub.add_parser("run"); p.add_argument("--mode", choices=("desktop", "game")); p.add_argument("--wait", type=int, default=20)
    p.add_argument("--spawn", choices=("auto", "systemd", "nohup"), default="auto")
    p.add_argument("game_args", nargs=argparse.REMAINDER, help="[--] game options"); p.set_defaults(f=cmd_run)
    for n, f in (("stop", cmd_stop), ("status", cmd_status), ("logs", cmd_logs), ("install-shortcut", cmd_install_shortcut)):
        sub.add_parser(n).set_defaults(f=f)
    p = sub.add_parser("tail"); p.add_argument("-f", dest="follow", action="store_true"); p.set_defaults(f=cmd_tail)
    a = ap.parse_args(argv)
    a.f(a)


if __name__ == "__main__":
    main()
