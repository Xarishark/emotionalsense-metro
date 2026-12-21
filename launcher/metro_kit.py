"""Compile the game with the compiler that travels in the kit.

No CMake, no system compiler, no -dev packages. The kit is a directory:

    kit/manifest.json         sources, defines, wraps (scripts/make_manifest.py)
    kit/target.json           compiler command, include dirs, libraries, output name
    kit/runtime/...           psprecomp, game and shell sources
    kit/compiler/, deps/, bin/

Linux and Windows build the game as a shared library per edition (a .so, a DLL)
and the shell that loads it. Compilation is parallel and
incremental: an object is rebuilt only when the hash of its source, of the
command line, or of the headers it can see changed. Nothing here knows what
the generated code is; it only globs metro_*.c in the directory it is given.
"""

from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Optional

import metro_env

ROOT = Path(__file__).resolve().parent.parent


class BuildError(RuntimeError):
    pass


@dataclass
class BuildResult:
    primary: Path
    shell: Optional[Path] = None
    run_files: list = None       # kit-relative libraries to copy beside the binary


def default_kit_dir() -> Path:
    """Where the launcher finds the kit: env, next to a frozen program, else <repo>/kit."""
    env = os.environ.get("EMOTIONALSENSE_METRO_KIT")
    if env:
        return Path(env)
    here = Path(__file__).resolve().parent
    if getattr(sys, "frozen", False):
        base = Path(getattr(sys, "_MEIPASS", here))
        exe = Path(sys.executable).resolve()
        for cand in (base / "kit", exe.parent / "kit", exe.parent.parent / "kit"):
            if cand.exists():
                return cand
    return here.parent / "kit"


class Kit:
    def __init__(self, root: Path):
        self.root = Path(root)
        try:
            self.manifest = json.loads((self.root / "manifest.json").read_text(encoding="utf-8"))
            self.target = json.loads((self.root / "target.json").read_text(encoding="utf-8"))
        except OSError as e:
            raise BuildError(f"incomplete kit in {self.root}: {e}")

    def path(self, rel: str) -> Path:
        return self.root / rel

    def cmd(self, key: str) -> list:
        """A command from target.json, with kit-relative paths resolved."""
        out = []
        for i, a in enumerate(self.target[key]):
            p = self.root / a
            if i == 0 and not p.exists() and (p.parent / (p.name + ".exe")).exists():
                p = p.parent / (p.name + ".exe")          # Windows kit
            out.append(str(p) if i == 0 and p.exists() else a)
        return out

    def tool(self, name: str) -> Path:
        exe = self.root / self.target["tools"][name]
        if not exe.exists():
            raise BuildError(f"tool missing from the kit: {exe}")
        return exe

    def run_files(self) -> list:
        out = []
        for rel in self.target.get("run_files", []):
            p = self.root / rel
            if p.exists() or p.is_symlink():
                out.append(p)
        return out


def find_system_lib(name: str) -> Path:
    """A library the player's system provides (the Vulkan loader): the kit does
    not carry it, a stub would hide a missing driver."""
    dirs = [d for d in metro_env.child_env().get("LD_LIBRARY_PATH", "").split(":") if d]
    dirs += ["/usr/lib/x86_64-linux-gnu", "/usr/lib/aarch64-linux-gnu", "/usr/lib64", "/usr/lib",
             "/lib/x86_64-linux-gnu", "/lib/aarch64-linux-gnu",
             "/lib64", "/lib", "/usr/local/lib"]
    for d in dirs:
        p = Path(d) / name
        if p.exists():
            return p
    raise BuildError(f"{name} not found: install the graphics driver / libvulkan")


def _digest(*parts: bytes) -> str:
    h = hashlib.sha256()
    for p in parts:
        h.update(len(p).to_bytes(8, "little"))
        h.update(p)
    return h.hexdigest()


def _headers_digest(kit: Kit, gen_dir: Path, inc_generated: Path) -> bytes:
    h = hashlib.sha256()
    rt = kit.path("runtime")
    for base in (rt, Path(gen_dir), Path(inc_generated)):
        for f in sorted(p for p in base.rglob("*") if p.suffix in (".h", ".inc") and p.is_file()):
            h.update(str(f.relative_to(base)).encode())
            h.update(f.read_bytes())
    return h.digest()


def write_version_header(kit: Kit, out_dir: Path) -> Path:
    inc = out_dir / "generated"
    inc.mkdir(parents=True, exist_ok=True)
    m = kit.manifest
    text = (
        "/* Written by the launcher from the kit manifest. */\n"
        "#ifndef EMOTIONALSENSE_METRO_VERSION_H\n#define EMOTIONALSENSE_METRO_VERSION_H\n"
        f'#define EMOTIONALSENSE_METRO_VERSION      "{m["version"]}"\n'
        f'#define EMOTIONALSENSE_METRO_VERSION_FULL "{m["version_full"]}"\n'
        f'#define EMOTIONALSENSE_METRO_PSPRECOMP    "{m["psprecomp_rev"]}"\n'
        "#endif\n")
    f = inc / "version.h"
    if not f.exists() or f.read_text(encoding="utf-8") != text:
        f.write_text(text, encoding="utf-8")
    return inc


def _expand_libs(kit: Kit, roles: list) -> list:
    libs: list = []
    for role in roles:
        for a in kit.target.get("libs", {}).get(role, []):
            if a.startswith("@find:"):
                a = str(find_system_lib(a[6:]))
                libs.append(a)
                continue
            p = kit.path(a)
            libs.append(str(p) if p.exists() else a)
    return libs


def _copy_run_files(kit: Kit, dst_dir: Path) -> None:
    for src in kit.run_files():
        dst = dst_dir / src.name
        if src.is_symlink():
            if dst.is_symlink() or dst.exists():
                dst.unlink()
            os.symlink(os.readlink(src), dst)
        elif src.exists() and (not dst.exists() or dst.stat().st_size != src.stat().st_size):
            shutil.copy2(src, dst)


def build_game(kit: Kit, gen_dir: Path, out_dir: Path, jobs: int,
               progress: Callable[[float, str], None] = lambda f, s: None,
               log: Callable[[str], None] = print,
               cancelled: Callable[[], bool] = lambda: False,
               only_runtime: bool = False, mode: str = "", edition: str = "") -> BuildResult:
    """Compile and link. mode "game" builds the edition's game (and the shell
    on Linux); mode "selftest" builds the runtime plus a test program and needs
    no game; mode "recompiler" builds allegrexrecomp."""
    mode = mode or ("selftest" if only_runtime else "game")
    only_runtime = mode != "game"
    m, t = kit.manifest, kit.target
    out_dir = Path(out_dir)
    obj_dir = out_dir / "obj"
    obj_dir.mkdir(parents=True, exist_ok=True)
    gen = sorted(Path(gen_dir).glob(m["generated_glob"])) if not only_runtime else []
    if not gen and not only_runtime:
        raise BuildError(f"no {m['generated_glob']} in {gen_dir}")
    cc = kit.cmd("cc")
    inc_generated = write_version_header(kit, out_dir)
    rt = kit.path("runtime")
    defs = [f"-D{d}" for d in m["defines"]]
    if mode == "game":
        try:
            wraps = m["editions"][edition]["wrap"]
        except KeyError:
            raise BuildError(f"this kit has no host table for the edition {edition}")
        defs.append(f'-DMETRO_EDITION_HEADER="editions/{edition}.h"')
        if t.get("shared"):
            defs.append("-DMETRO_SHELL_LIB=1")
    incs = ["-I" + str(rt / d) for d in m["include_dirs"]]
    incs += ["-I" + str(inc_generated), "-I" + str(Path(gen_dir))]
    if mode == "recompiler":
        incs += ["-I" + str(rt / "psprecomp" / "tools" / "allegrexrecomp")]
    incs += ["-isystem" + str(kit.path(d)) for d in t["include"]]
    base = cc + defs + incs + m["cflags"] + t.get("cflags", [])
    shell_base = cc + incs + m["cflags"] + t.get("cflags", [])
    hdr = _headers_digest(kit, gen_dir, inc_generated)
    runtime_set = {rt / s for s in m["runtime_sources"]}

    jobsl = []
    srcs = m["runtime_sources"] + {"game": m["game_sources"], "selftest": m["selftest_sources"],
                                   "recompiler": m["recompiler_sources"]}[mode]
    for src in [rt / s for s in srcs] + gen:
        extra = (m["generated_cflags"] if src in gen else
                 m["runtime_warnings"] if src in runtime_set else [])
        obj = obj_dir / (src.name + ".o") if src in gen else \
            obj_dir / (src.relative_to(rt).as_posix().replace("/", "_") + ".o")
        cmd = base + extra + ["-o", str(obj), "-c", str(src)]
        stamp = _digest(src.read_bytes(), " ".join(cmd).encode(), hdr)
        jobsl.append((src, obj, cmd, stamp))

    shell_jobs = []
    if mode == "game" and t.get("shared"):
        for rel in m.get("shell_sources", []):
            src = rt / rel
            obj = obj_dir / (src.relative_to(rt).as_posix().replace("/", "_") + ".o")
            cmd = shell_base + ["-o", str(obj), "-c", str(src)]
            stamp = _digest(src.read_bytes(), " ".join(cmd).encode(), hdr)
            shell_jobs.append((src, obj, cmd, stamp))

    pending = []
    for src, obj, cmd, stamp in jobsl + shell_jobs:
        sf = obj.with_suffix(".o.sha")
        if obj.exists() and sf.exists() and sf.read_text() == stamp:
            continue
        pending.append((src, obj, cmd, stamp))
    total = len(jobsl) + len(shell_jobs)
    log(f"compiling {len(pending)} of {total} files ({jobs} in parallel)")
    done = total - len(pending)
    t0 = time.time()
    errors = []

    def run(job):
        src, obj, cmd, stamp = job
        if cancelled():
            return None
        r = subprocess.run(cmd, capture_output=True, text=True, errors="replace", env=metro_env.child_env())
        if r.returncode != 0:
            return (src, (r.stderr or r.stdout)[-1500:])
        obj.with_suffix(".o.sha").write_text(stamp)
        return None

    with ThreadPoolExecutor(max_workers=max(1, jobs)) as ex:
        for res in ex.map(run, pending):
            done += 1
            progress(0.9 * done / max(total, 1), f"{done} / {total}")
            if res:
                errors.append(res)
                ex.shutdown(cancel_futures=True)
                break
    if cancelled():
        raise BuildError("cancelled")
    if errors:
        src, msg = errors[0]
        raise BuildError(f"failed to compile {src.name}:\n{msg}")
    log(f"objects ready in {time.time() - t0:.1f} s")

    objs = [o for _, o, _, _ in jobsl]
    rt_objs = [o for s, o, _, _ in jobsl if s in runtime_set]
    other = [o for s, o, _, _ in jobsl if s not in runtime_set]
    shell_objs = [o for _, o, _, _ in shell_jobs]
    lib = out_dir / "libpsprecomp.a"
    if lib.exists():
        lib.unlink()
    r = subprocess.run(kit.cmd("ar") + ["qc", str(lib)] + [str(o) for o in rt_objs],
                       capture_output=True, text=True, env=metro_env.child_env())
    if r.returncode != 0:
        raise BuildError("ar failed:\n" + r.stderr[-800:])

    suffix = Path(t["exe"]).suffix
    if mode == "game":
        if t.get("shared"):
            primary = out_dir / "game" / (t.get("lib_format", "libmetro_game_%s.so") % edition)
            primary.parent.mkdir(parents=True, exist_ok=True)
        else:
            primary = out_dir / t["exe"]
        out_name = str(primary)
        roles = m.get("link_roles", [])
    elif mode == "selftest":
        primary = out_dir / ("selftest" + suffix)
        out_name = str(primary)
        roles = m.get("link_roles", [])
    else:
        primary = out_dir / ("allegrexrecomp" + suffix)
        out_name = str(primary)
        roles = m.get("link_roles", [])

    libs = _expand_libs(kit, roles)
    wrap = [t["wrap_format"] % w for w in wraps] if mode == "game" else []
    extra = [str(kit.path(x)) for x in t.get("extra_objs", [])] if mode == "game" else []
    # A shared game library is loaded by the shell, not the main executable: its RUNPATH
    # only resolves its direct dependencies, so every library it carries must be a
    # NEEDED entry (libswresample is a dependency of libavcodec, not referenced directly).
    # Windows (target.json "shared_ldflags") has no such options: a PE DLL imports what it uses.
    shared_flags = t.get("shared_ldflags", ["-shared", "-Wl,-Bsymbolic", "-Wl,--no-as-needed"]) \
        if mode == "game" and t.get("shared") else []
    link = (cc + ["-O3"] + shared_flags + wrap + [str(o) for o in other] + extra
            + ["-o", out_name, str(lib)] + libs + t.get("ldflags", []))
    progress(0.95, "link")
    r = subprocess.run(link, capture_output=True, text=True, errors="replace", env=metro_env.child_env())
    if r.returncode != 0:
        raise BuildError("link failed:\n" + (r.stderr or r.stdout)[-1500:])

    shell = None
    if mode == "game" and t.get("shared"):
        shell = out_dir / "shell" / t.get("shell_exe", "emotionalsense-metro-shell")
        shell.parent.mkdir(parents=True, exist_ok=True)
        slink = (cc + ["-O3", "-o", str(shell)] + [str(o) for o in shell_objs]
                 + _expand_libs(kit, m.get("shell_link_roles", ["sdl2"])) + t.get("ldflags", []))
        r = subprocess.run(slink, capture_output=True, text=True, errors="replace", env=metro_env.child_env())
        if r.returncode != 0:
            raise BuildError("shell link failed:\n" + (r.stderr or r.stdout)[-1500:])

    # Libraries the executable or library needs beside it (SDL2, FFmpeg, ...).
    _copy_run_files(kit, primary.parent)
    if shell:
        _copy_run_files(kit, shell.parent)
    progress(1.0, "ok")
    log(f"{'library' if t.get('shared') else 'executable'}: {primary} ({primary.stat().st_size >> 20} MiB)")
    return BuildResult(primary=primary, shell=shell, run_files=kit.run_files())


def selftest(kit_dir: Path, jobs: int = 4, log: Callable[[str], None] = print) -> None:
    """Build the runtime plus test_raster with the kit's compiler and run it."""
    import tempfile
    kit = Kit(kit_dir)
    with tempfile.TemporaryDirectory(prefix="metro-selftest-") as td:
        tdp = Path(td)
        res = build_game(kit, tdp / "gen", tdp, jobs, log=log, mode="selftest")
        r = subprocess.run([str(res.primary)], capture_output=True, text=True,
                           errors="replace", env=metro_env.child_env())
        if r.returncode != 0:
            raise BuildError((r.stderr or r.stdout)[-1500:] or f"selftest exited {r.returncode}")
