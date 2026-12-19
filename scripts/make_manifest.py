#!/usr/bin/env python3
"""Write kit/manifest.json: what the launcher compiles on the player's machine.

The source lists and the link wraps come from the CMake files themselves, so a
file added there is picked up here without a second list to keep in step. The
compile definitions are the ones the top-level CMakeLists.txt forces on (real
threads, SDL2, Vulkan). With --check <build-dir> the result is compared with the
build that CMake itself produced (compile_commands.json, or `ninja -t compdb`),
and the script fails if the two disagree; CI runs that.

    make_manifest.py [-o manifest.json] [--check build]

Nothing here depends on the game: the generated metro_*.c files are added by
the launcher at the player's machine.
"""

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PSP = ROOT / "psprecomp"


def cmake_sources(text: str, start_pat: str) -> list:
    m = re.search(start_pat + r"(.*?)\)", text, re.S)
    if not m:
        sys.exit(f"manifest: {start_pat} not found")
    return re.findall(r"[\w/]+\.c\b", m.group(1))


def version() -> str:
    if os.environ.get("METRO_VERSION"):   # the release tag, -rcN kept (release.yml)
        return os.environ["METRO_VERSION"].lstrip("v")
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    m = re.search(r"project\(emotionalsense_metro\s+VERSION\s+([0-9.]+)", text)
    s = re.search(r'set\(METRO_VERSION_SUFFIX\s+"([^"]*)"\)', text)
    return (m.group(1) if m else "0.0.0") + (s.group(1) if s else "")


def git(*args, cwd=ROOT) -> str:
    try:
        return subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True,
                              check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def describe_full() -> str:
    """Same rule as cmake/version.cmake: git describe, unless the tree's version
    is ahead of the nearest tag, then <version>-<commits>-g<hash>[-dirty]."""
    base = version().split("-")[0]
    d = git("describe", "--tags", "--dirty").lstrip("v")
    if d and d.startswith(base):
        return d
    head, count = git("rev-parse", "--short", "HEAD"), git("rev-list", "--count", "HEAD")
    if not head:
        return version()
    dirty = "-dirty" if git("status", "--porcelain", "--untracked-files=no") else ""
    return f"{version()}-{count}-g{head}{dirty}"


def build_manifest() -> dict:
    ptxt = (PSP / "CMakeLists.txt").read_text(encoding="utf-8")
    gtxt = (ROOT / "game" / "CMakeLists.txt").read_text(encoding="utf-8")
    top = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    shell_txt = (ROOT / "shell" / "CMakeLists.txt").read_text(encoding="utf-8")
    runtime = ["psprecomp/" + s for s in
               cmake_sources(ptxt, r"add_library\(psprecomp STATIC")]
    game = ["game/" + s for s in
            (cmake_sources(gtxt, r"set\(_game_srcs")
             or cmake_sources(gtxt, r"add_executable\(emotionalsense-metro"))]
    shell = ["shell/" + s for s in
             cmake_sources(shell_txt, r"add_executable\(emotionalsense-metro-shell")]
    rtxt = (PSP / "tools" / "allegrexrecomp" / "CMakeLists.txt").read_text(encoding="utf-8")
    recompiler = ["psprecomp/tools/allegrexrecomp/" + x for x in
                  cmake_sources(rtxt, r"add_library\(allegrex_core STATIC")
                  + cmake_sources(rtxt, r"add_executable\(allegrexrecomp")]
    # Per edition, the wrapped functions are the METRO_FN_ lines of its table
    # (game/editions/<key>.h); a table with none yet is left out.
    editions = {}
    for tab in sorted((ROOT / "game" / "editions").glob("*.h")):
        w = ["psp_func_" + a for a in re.findall(
            r"^#define METRO_FN_\w+\s+([0-9A-Fa-f]{8})", tab.read_text(encoding="utf-8"), re.M)]
        if w:
            editions[tab.stem] = {"wrap": w}
    defs = []
    if re.search(r"set\(PSPRECOMP_REAL_THREADS ON", top):
        defs.append("PSPRECOMP_REAL_THREADS=1")
    if re.search(r"set\(PSPRECOMP_SDL2 ON", top):
        defs.append("PSPRECOMP_SDL2=1")
    if re.search(r"set\(PSPRECOMP_VULKAN ON", top):
        defs.append("PSPRECOMP_VULKAN=1")
    # The game embeds the OFL fonts with generated C arrays (game/CMakeLists.txt).
    # The kit carries the generated arrays beside the sources that include them.
    embedded = [
        ["game/lato_light.inc", "third_party/lato/Lato-Light.ttf"],
        ["game/lato_bold.inc", "third_party/lato/Lato-Bold.ttf"],
        ["game/noto_regular.inc", "third_party/noto/NotoSans-Regular-sub.ttf"],
        ["game/noto_bold.inc", "third_party/noto/NotoSans-Bold-sub.ttf"],
        ["game/noto_kr.inc", "third_party/noto/NotoSansCJKkr-Regular-sub.otf"],
        ["game/noto_jp.inc", "third_party/noto/NotoSansCJKjp-Regular-sub.otf"],
    ]
    if not (runtime and game and shell and "ce_kr" in editions and "bs_kr" in editions and len(defs) == 3):
        sys.exit("manifest: could not read the CMake files")
    return {
        "format": 1,
        "version": version(),
        # What --version and the window title show; the same strings
        # cmake/version.cmake would put in version.h.
        "version_full": describe_full(),
        "psprecomp_rev": git("rev-parse", "--short", "HEAD", cwd=PSP) or "unknown",
        "runtime_sources": runtime,
        "game_sources": game,
        "shell_sources": shell,
        # Built instead of game/ by `launcher --selftest`: the runtime plus a
        # program that exercises it without needing the game.
        "selftest_sources": ["psprecomp/tests/test_raster.c"],
        "recompiler_sources": recompiler,
        "defines": defs,
        "include_dirs": ["psprecomp/include", "game", "third_party/stb"],
        "cflags": ["-O3", "-DNDEBUG", "-std=gnu11"],
        "runtime_warnings": ["-Wall", "-Wextra", "-Wno-unused-parameter"],
        "generated_cflags": ["-w"],
        "generated_glob": "metro_*.c",
        "embedded": embedded,
        "editions": editions,
        # Link libraries by role; the launcher maps each role to the file the
        # kit carries for the target (kit/target.json).
        # swresample is a direct dependency of the game library: the shell loads that
        # library, and a RUNPATH does not resolve a transitive dependency of libavcodec.
        "link_roles": ["m", "sdl2", "vulkan", "avcodec", "avutil", "swresample", "threads", "dl"],
        "shell_link_roles": ["m", "sdl2", "threads", "dl"],
    }


def compdb(build: Path) -> list:
    f = build / "compile_commands.json"
    if f.exists():
        return json.loads(f.read_text())
    out = subprocess.run(["ninja", "-C", str(build), "-t", "compdb"],
                         capture_output=True, text=True, check=True).stdout
    return json.loads(out)


def check(m: dict, build: Path) -> int:
    db = compdb(build)
    seen = {}
    for e in db:
        f = e["file"]
        if not f.endswith(".c") or "/metro_" in f:
            continue
        # A unit test may compile a game source for itself: that object
        # belongs to the test target, not to the game, and is not part of the kit.
        out = e.get("output") or next((t for t in reversed(e["command"].split()) if t.endswith(".o")), "")
        if "CMakeFiles/test_" in out:
            continue
        try:
            rel = str(Path(f).resolve().relative_to(ROOT))
        except ValueError:
            continue
        seen[rel] = [t[2:] for t in e["command"].split() if t.startswith("-D")]
    want = set(m["runtime_sources"]) | set(m["game_sources"])
    got = {p for p in seen if p.startswith(("psprecomp/src/", "game/"))
           and not p.startswith(("psprecomp/src/tools", "game/gen", "game/tests/"))}
    if not any(p.startswith("game/") for p in got):
        # game/CMakeLists.txt adds the game target only once generated C exists,
        # which a fresh checkout (CI, the release workflow) never has: check the
        # runtime alone.
        print("manifest check: no game target configured (no generated C); "
              "checking the runtime sources only", file=sys.stderr)
        want = set(m["runtime_sources"])
    problems = []
    for p in sorted(want - got):
        problems.append(f"in the manifest, not built by CMake: {p}")
    for p in sorted(got - want):
        problems.append(f"built by CMake, not in the manifest: {p}")
    for p in sorted(want & got):
        for d in m["defines"]:
            if d not in seen[p]:
                problems.append(f"{p}: CMake does not define {d}")
    for p in problems:
        print("manifest check:", p, file=sys.stderr)
    return 1 if problems else 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", "--out", default="-")
    ap.add_argument("--check", metavar="BUILD_DIR")
    a = ap.parse_args()
    m = build_manifest()
    if a.check:
        rc = check(m, Path(a.check))
        if rc == 0:
            print(f"manifest check: ok ({len(m['runtime_sources'])} runtime + "
                  f"{len(m['game_sources'])} game + {len(m['shell_sources'])} shell sources)",
                  file=sys.stderr)
        return rc
    text = json.dumps(m, indent=2) + "\n"
    if a.out == "-":
        sys.stdout.write(text)
    else:
        Path(a.out).write_text(text, encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
