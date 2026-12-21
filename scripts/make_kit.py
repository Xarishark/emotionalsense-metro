#!/usr/bin/env python3
"""Assemble the build kit the launcher ships (one per target system).

    make_kit.py --target linux-x86_64 --out kit-linux \
        --compiler <zig dir> --sdl2 <prefix> --ffmpeg <prefix> \
        --pspdecrypt <exe> --libchdr <libchdr.so>

    make_kit.py --target windows-x86_64 --out kit-win \
        --compiler <llvm-mingw dir> --sdl2 <SDL2 mingw prefix> \
        --ffmpeg <FFmpeg win64 lgpl-shared dir> --vulkan-lib <libvulkan-1.a> \
        --pspdecrypt <exe> --libchdr <chdr.dll>

Targets: linux-x86_64, windows-x86_64. The kit is assembled on a machine of
the target architecture (the release workflow uses native runners), so the
compiler in it runs where the kit is used.

Compilers: Linux = zig 0.17.1 (`zig cc`, ELF), Windows = llvm-mingw UCRT (clang
+ lld, PE). Both build the game as a library and the shell that loads it. The kit holds no game data. FFmpeg must be an LGPL build (no
--enable-gpl); the script refuses a build whose configuration says otherwise.
"""

import argparse
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GAME_EXE = "EmotionalSense-Metro-game"  # must match launcher/metro_config.py
SHELL_EXE = "emotionalsense-metro-shell"  # must match launcher/metro_env.py (+ ".exe" on Windows)
LIB_FORMAT = {"linux": "libmetro_game_%s.so", "windows": "metro_game_%s.dll"}   # must match launcher/metro_env.py game_lib_name
GLIBC = "2.35"       # the shell uses mallinfo2 (glibc 2.33+); matches the AppImage runner's glibc

# xinput9_1_0 keeps Windows 7 working on x86-64.
WIN_SYSLIBS = ["-fuse-ld=lld", "-lxinput9_1_0", "-lwinmm", "-lkernel32", "-luser32", "-lgdi32",
               "-lwinspool", "-lshell32", "-lole32", "-loleaut32", "-luuid",
               "-lcomdlg32", "-ladvapi32", "-lpthread"]


TARGETS = {
    "linux-x86_64": ("linux", "x86_64", "x86_64-linux-gnu", None),
    "windows-x86_64": ("windows", "x86_64", None, "x86_64-w64-mingw32"),
}


def sh(*a, **k):
    return subprocess.run(a, check=True, **k)


def copy_tree(src: Path, dst: Path, ignore=None):
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst, symlinks=True, ignore=ignore)


def add_multiarch_sdl_headers(sdl: Path, dst: Path, extra=()):
    """Debian/Ubuntu split SDL2's headers: /usr/include/SDL2/SDL_config.h is a
    wrapper that includes <SDL2/_real_SDL_config.h>, which lives in
    /usr/include/<multiarch>/SDL2/. Copy those arch-specific files next to the
    others so the kit's include path finds them."""
    cands = [Path(e) for e in extra]
    cands += sorted(p for p in (sdl / "include").glob("*/SDL2") if p.is_dir())
    try:
        ma = subprocess.run(["cc", "-print-multiarch"], capture_output=True, text=True).stdout.strip()
    except OSError:
        ma = ""
    if ma:
        cands.append(Path("/usr/include") / ma / "SDL2")
    for c in cands:
        if c.is_dir():
            for f in sorted(c.iterdir()):
                if f.is_file() and not (dst / f.name).exists():
                    shutil.copy2(f, dst / f.name)
    cfg = dst / "SDL_config.h"
    if cfg.exists() and "_real_SDL_config.h" in cfg.read_text(errors="replace") \
            and not (dst / "_real_SDL_config.h").exists():
        sys.exit("make_kit: SDL_config.h is a multiarch wrapper but _real_SDL_config.h was not found "
                 "(pass --sdl2-arch-include /usr/include/<triplet>/SDL2)")


def check_lgpl(ffmpeg: Path):
    for exe in list(ffmpeg.rglob("ffmpeg")) + list(ffmpeg.rglob("ffmpeg.exe")):
        if exe.suffix == ".exe":
            return          # cannot run a Windows exe here; the BtbN lgpl asset name is the check
        out = subprocess.run([str(exe), "-version"], capture_output=True, text=True,
                             env={"LD_LIBRARY_PATH": str(ffmpeg / "lib")}).stdout
        if "--enable-gpl" in out or "--enable-nonfree" in out:
            sys.exit("make_kit: this FFmpeg is GPL/nonfree; the kit needs an LGPL build")
        return


def write_embedded(src: bytes) -> str:
    return "".join(f"0x{src[i]:02x}," for i in range(len(src)))


def check_ffmpeg_deps(deps: Path, compiler: Path, win: bool):
    """The FFmpeg libraries have to find each other inside the kit. A transitive
    NEEDED entry that is not copied only shows up when the player's game library
    is loaded; fail at kit build time instead (libswresample was such a case)."""
    lib = deps / "lib"
    if not win:
        readelf = shutil.which("readelf")
        if not readelf:
            sys.exit("make_kit: readelf not found; install binutils")
        for p in sorted(lib.iterdir()):
            if p.is_symlink() or not p.is_file() or not re.match(r"lib(avcodec|avutil|swresample)\.so\.", p.name):
                continue
            out = subprocess.run([readelf, "-d", str(p)], capture_output=True, text=True).stdout
            for need in re.findall(r"\(NEEDED\).*?\[(.+?)\]", out):
                if need.startswith(("libav", "libsw")) and not (lib / need).exists():
                    sys.exit(f"make_kit: {p.name} needs {need}, which is not in the kit")
    else:
        objdump = next((compiler / "bin" / n for n in ("llvm-objdump.exe", "llvm-objdump")
                        if (compiler / "bin" / n).is_file()), None)
        if objdump is None:
            sys.exit("make_kit: llvm-objdump not found in the compiler")
        for p in sorted(lib.glob("*.dll")):
            if not p.name.startswith(("avcodec-", "avutil-", "swresample-")):
                continue
            out = subprocess.run([str(objdump), "-p", str(p)], capture_output=True, text=True).stdout
            for need in re.findall(r"DLL Name:\s*(\S+)", out):
                if need.startswith(("avcodec-", "avutil-", "swresample-", "libwinpthread")) \
                        and not (lib / need).is_file():
                    sys.exit(f"make_kit: {p.name} imports {need}, which is not in the kit")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", required=True, choices=sorted(TARGETS))
    ap.add_argument("--out", required=True)
    ap.add_argument("--compiler", required=True)
    ap.add_argument("--sdl2", required=True, help="prefix with include/SDL2 and the library")
    ap.add_argument("--ffmpeg", required=True, help="LGPL shared build: include/, lib/ (and bin/ on Windows)")
    ap.add_argument("--allegrexrecomp", help="prebuilt recompiler; omitted = build it with the kit's own compiler")
    ap.add_argument("--pspdecrypt", required=True)
    ap.add_argument("--libchdr", required=True, help="libchdr shared library (libchdr.so / chdr.dll) for CHD images")
    ap.add_argument("--vulkan-lib", help="windows: libvulkan-1.a import library")
    ap.add_argument("--sdl2-arch-include", action="append", default=[],
                    help="linux: extra arch-specific SDL2 header dir (Debian multiarch), repeatable")
    a = ap.parse_args()

    tsys, tarch, zig_triple, mingw = TARGETS[a.target]
    win = tsys == "windows"
    out = Path(a.out)
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    # 1. the manifest, from the CMake files
    sh(sys.executable, str(ROOT / "scripts" / "make_manifest.py"), "-o", str(out / "manifest.json"))
    manifest = json.loads((out / "manifest.json").read_text())
    # 2. the runtime sources (and the shell, tests and recompiler sources)
    rt = out / "runtime"
    for rel in (manifest["runtime_sources"] + manifest["game_sources"] + manifest["shell_sources"]
                + manifest["selftest_sources"] + manifest["recompiler_sources"]):
        (rt / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / rel, rt / rel)
    for h in (sorted((ROOT / "psprecomp" / "src").rglob("*.h")) + sorted((ROOT / "game").rglob("*.h"))
              + sorted((ROOT / "game").rglob("*.inc"))
              + sorted((ROOT / "psprecomp" / "tools" / "allegrexrecomp").rglob("*.h"))):
        dst = rt / h.relative_to(ROOT)          # private headers sit beside the sources
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(h, dst)
    for d in manifest["include_dirs"]:
        copy_tree(ROOT / d, rt / d)
    for dest, src in manifest.get("embedded", []):
        p = rt / dest
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(write_embedded((ROOT / src).read_bytes()), encoding="ascii")
    # 3. dependencies (headers + libraries)
    deps = out / "deps"
    (deps / "lib").mkdir(parents=True)
    sdl = Path(a.sdl2)
    ff = Path(a.ffmpeg)
    check_lgpl(ff)
    copy_tree(sdl / "include" / "SDL2" if (sdl / "include" / "SDL2").exists() else sdl / "include",
              deps / "include" / "SDL2")
    add_multiarch_sdl_headers(sdl, deps / "include" / "SDL2", a.sdl2_arch_include)
    for sub in ("libavcodec", "libavutil", "libswresample"):
        copy_tree(ff / "include" / sub, deps / "include" / sub)
    # 4. compiler
    comp = out / "compiler"
    ign = None
    if win:
        keep_bins = ("clang", "clang-", "lld", "ld.lld", "llvm-ar", "llvm-ranlib", mingw + "-")
        def ign(d, names, base=Path(a.compiler)):
            rel = Path(d).relative_to(base)
            if str(rel) == ".":
                return [n for n in names if n not in ("bin", "lib", mingw, "generic-w64-mingw32", "include", "LICENSE.TXT")]
            if str(rel) == "bin":
                return [n for n in names if not n.startswith(keep_bins) and not n.endswith((".dll", ".cfg"))]
            if str(rel) == "include":
                return [n for n in names if n == "c++"]
            if str(rel) == "lib":
                return [n for n in names if n not in ("clang",)]
            return []
    copy_tree(Path(a.compiler), comp, ignore=ign)
    # 5. tools
    (out / "bin").mkdir()
    rec_name = Path(a.allegrexrecomp).name if a.allegrexrecomp else ("allegrexrecomp" + (".exe" if win else ""))
    if a.allegrexrecomp:
        shutil.copy2(a.allegrexrecomp, out / "bin" / rec_name)
    shutil.copy2(a.pspdecrypt, out / "bin" / Path(a.pspdecrypt).name)
    shutil.copy2(ROOT / "scripts" / "check_delay_slots.py", out / "bin" / "check_delay_slots.py")
    shutil.copy2(a.libchdr, out / "bin" / ("chdr.dll" if win else "libchdr.so"), follow_symlinks=True)

    # 6. target.json
    if not win:
        for f in sorted((ff / "lib").glob("libav*.so*")) + sorted((ff / "lib").glob("libswresample*.so*")):
            if f.name.startswith(("libavcodec", "libavutil", "libswresample")):
                shutil.copy2(f, deps / "lib" / f.name, follow_symlinks=False)
        for f in sorted((sdl / "lib").glob("libSDL2-2.0.so*")):
            shutil.copy2(f, deps / "lib" / f.name, follow_symlinks=False)
        def one_so(name):
            hits = [p for p in (deps / "lib").glob(name + ".so.*") if p.name.count(".") == 2]
            if not hits:
                sys.exit(f"make_kit: {name}.so.* not found in {deps/'lib'}")
            return "deps/lib/" + hits[0].name
        target = {
            "name": a.target,
            "shared": True,
            "lib_format": LIB_FORMAT["linux"],
            "cc": ["compiler/zig", "cc", "-target", f"{zig_triple}.{GLIBC}"],
            "ar": ["compiler/zig", "ar"],
            "exe": GAME_EXE,
            "shell_exe": SHELL_EXE,
            "include": ["deps/include", "deps/include/SDL2"],
            "wrap_format": "-Wl,--wrap=%s",
            "libs": {
                "m": ["-lm"],
                "threads": [],
                "dl": ["-ldl"],
                "sdl2": ["deps/lib/libSDL2-2.0.so.0"],
                "vulkan": ["@find:libvulkan.so.1"],
                "avcodec": [one_so("libavcodec")],
                "avutil": [one_so("libavutil")],
                "swresample": [one_so("libswresample")],
            },
            "cflags": ["-fPIC"],
            # the system Vulkan loader is newer than the glibc we target; its own
            # undefined references are resolved at run time on the player machine
            "ldflags": ["-Wl,-rpath,$ORIGIN", "-Wl,--allow-shlib-undefined", "-Wl,--build-id=sha1"],
            "run_files": [f"deps/lib/{p.name}" for p in sorted((deps / "lib").iterdir())
                          if not p.name.endswith(".so")],
            "tools": {"allegrexrecomp": "bin/" + rec_name,
                      "pspdecrypt": "bin/" + Path(a.pspdecrypt).name},
        }
    else:
        for f in sorted((ff / "bin").glob("*.dll")):
            if f.name.startswith(("avcodec", "avutil", "swresample")):
                shutil.copy2(f, deps / "lib" / f.name)
        for f in sorted((ff / "lib").glob("libav*.dll.a")) + sorted((ff / "lib").glob("libswresample*.dll.a")):
            if f.name.startswith(("libavcodec", "libavutil", "libswresample")):
                shutil.copy2(f, deps / "lib" / f.name)
        shutil.copy2(sdl / "bin" / "SDL2.dll", deps / "lib" / "SDL2.dll")
        shutil.copy2(sdl / "lib" / "libSDL2.dll.a", deps / "lib" / "libSDL2.dll.a")
        shutil.copy2(a.vulkan_lib, deps / "lib" / "libvulkan-1.a")
        shutil.copy2(Path(a.compiler) / mingw / "bin" / "libwinpthread-1.dll",
                     deps / "lib" / "libwinpthread-1.dll")
        target = {
            "name": a.target,
            "shared": True,
            "lib_format": LIB_FORMAT["windows"],
            "shared_ldflags": ["-shared"],     # no -Bsymbolic / --no-as-needed: a PE DLL imports what it uses
            "cc": [f"compiler/bin/{mingw}-clang"],
            "ar": ["compiler/bin/llvm-ar"],
            "exe": GAME_EXE + ".exe",
            "shell_exe": SHELL_EXE + ".exe",
            "include": ["deps/include", "deps/include/SDL2"],
            "wrap_format": "-Wl,--wrap=%s",
            "libs": {
                "m": [], "threads": [], "dl": [],
                "sdl2": ["deps/lib/libSDL2.dll.a"],
                "vulkan": ["deps/lib/libvulkan-1.a"],
                "avcodec": ["deps/lib/libavcodec.dll.a"],
                "avutil": ["deps/lib/libavutil.dll.a"],
                "swresample": ["deps/lib/libswresample.dll.a"],
            },
            "ldflags": WIN_SYSLIBS,
            "run_files": [f"deps/lib/{n}" for n in
                          sorted(p.name for p in (deps / "lib").glob("*.dll"))],
            "tools": {"allegrexrecomp": "bin/" + rec_name,
                      "pspdecrypt": "bin/" + Path(a.pspdecrypt).name},
        }
    (out / "target.json").write_text(json.dumps(target, indent=2) + "\n", encoding="utf-8")
    check_ffmpeg_deps(deps, Path(a.compiler), win)
    if not a.allegrexrecomp:
        sys.path.insert(0, str(ROOT / "launcher"))
        import metro_kit
        import tempfile
        with tempfile.TemporaryDirectory(prefix="kit-recompiler-") as td:
            res = metro_kit.build_game(metro_kit.Kit(out), Path(td) / "gen", Path(td), 4, mode="recompiler")
            shutil.copy2(res.primary, out / "bin" / rec_name)
    size = sum(f.stat().st_size for f in out.rglob("*") if f.is_file()) >> 20
    print(f"kit {a.target}: {out} ({size} MiB on disk)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
