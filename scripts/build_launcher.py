#!/usr/bin/env python3
"""Build the distributable launcher: PyInstaller onedir + the kit beside it.

    build_launcher.py --kit <kit dir> --out <dist dir> --target linux-x86_64 [--appimage] [--archive]

1. launcher/assets/build_assets.py   (theme PNGs)
2. PyInstaller --onedir              (EmotionalSense-Metro / EmotionalSense-Metro.exe)
3. the kit goes next to the executable as `kit/`, the licences as `licenses/`
4. --appimage (Linux): wraps the onedir in an AppImage with appimagetool. The
   AppImage carries its update information (gh-releases-zsync, the latest GitHub
   release of this project) and appimagetool writes the .zsync file next to it;
   publish both, so AppImageUpdate and similar tools can update it.
   --update-info "" leaves it out (a local or forked build).
5. --archive: EmotionalSense-Metro-<version>-<target>.tar.gz (Linux) or .zip (Windows) of the onedir.

Targets: linux-x86_64, windows-x86_64. PyInstaller does not cross-build: run
this on a machine of the target architecture.

Run it with a Python that has pyinstaller and pillow.
The result contains no game data; scripts/release_guard.py checks that.
"""

import argparse
import os
import shutil
import subprocess
import sys
import zipfile
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
L = ROOT / "launcher"
NAME = "EmotionalSense-Metro"           # onedir folder and launcher executable (.exe on Windows)
DISPLAY = "EmotionalSense-Metro"
REPO = ("burnermanx", "emotionalsense-metro")


def update_info(target: str) -> str:
    """AppImage update information: the .zsync of this target in the latest GitHub release. A release candidate follows
    newer candidates too (latest-all); a final release never moves to a candidate."""
    channel = "latest-all" if "-" in project_version() else "latest"
    return f"gh-releases-zsync|{REPO[0]}|{REPO[1]}|{channel}|{DISPLAY}-*-{target}.AppImage.zsync"


def project_version() -> str:
    """The release's SemVer: the tag release.yml passes in METRO_VERSION (-rcN kept), else CMakeLists.txt."""
    if os.environ.get("METRO_VERSION"):
        return os.environ["METRO_VERSION"].lstrip("v")
    import re
    m = re.search(r"project\(emotionalsense_metro\s+VERSION\s+([0-9.]+)",
                  (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))
    return m.group(1) if m else "0"


def sh(*a, **k):
    print("$", " ".join(str(x) for x in a), flush=True)
    subprocess.run([str(x) for x in a], check=True, **k)


def make_icon(dst: Path):
    sys.path.insert(0, str(L))
    import metro_icon
    metro_icon.render(256).save(dst)


def shareable(root: Path):
    """Make everything in the package readable (and executables/dirs traversable) by
    other users; the build runs with a restrictive umask, AppImage runs as its user."""
    for p in [root, *root.rglob("*")]:
        if p.is_symlink():
            continue
        mode = p.stat().st_mode
        if p.is_dir():
            want = 0o055
        elif mode & 0o100:
            want = 0o055
        else:
            want = 0o044
        if mode & want != want:
            p.chmod(mode | want)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--kit", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--target", default="linux-x86_64" if os.name != "nt" else "windows-x86_64",
                    choices=["linux-x86_64", "windows-x86_64"])
    ap.add_argument("--appimage", action="store_true")
    ap.add_argument("--archive", action="store_true", help="also write the .tar.gz (Linux) / .zip (Windows)")
    ap.add_argument("--appimagetool", type=Path)
    ap.add_argument("--appimage-runtime", type=Path, help="pinned type2 runtime (else appimagetool downloads one)")
    ap.add_argument("--update-info", help="AppImage update information (default: this project's latest "
                    "GitHub release, gh-releases-zsync); an empty string leaves it out")
    a = ap.parse_args()
    try:
        import tkinter, tkinter.filedialog  # noqa: F401,E401
    except ImportError as e:
        sys.exit(f"build_launcher: this Python has no working tkinter ({e}); the launcher window needs it")
    out = a.out.resolve()
    work = out.parent / (out.name + "-work")
    shutil.rmtree(out, ignore_errors=True)
    shutil.rmtree(work, ignore_errors=True)
    out.mkdir(parents=True)

    sh(sys.executable, L / "assets" / "build_assets.py")
    icons = work / "icons"
    sys.path.insert(0, str(L))
    import metro_icon
    metro_icon.write_all(icons)
    gen = L / "assets" / "generated"
    sep = ";" if os.name == "nt" else ":"
    tp = work / "routes"
    shutil.copytree(ROOT / "scripts" / "dump", tp, ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))
    cmd = [sys.executable, "-m", "PyInstaller", "--noconfirm", "--clean", "--onedir", "--name", NAME,
           "--distpath", work / "dist", "--workpath", work / "build", "--specpath", work,
           "--paths", L,
           "--add-data", f"{L / 'locales'}{sep}locales",
           "--add-data", f"{L / 'assets' / 'generated'}{sep}assets/generated",
           "--add-data", f"{tp}{sep}dump-routes",
           "--add-data", f"{ROOT / 'third_party' / 'lato'}{sep}third_party/lato",
           "--add-data", f"{ROOT / 'third_party' / 'noto'}{sep}third_party/noto",
           "--add-data", f"{icons / 'icon-256.png'}{sep}.",
           "--hidden-import", "metro_gui", "--hidden-import", "metro_theme", "--hidden-import", "metro_kit",
           "--hidden-import", "metro_pipeline", "--hidden-import", "metro_config", "--hidden-import", "metro_edition",
           "--hidden-import", "metro_chd", "--hidden-import", "metro_cso", "--hidden-import", "metro_prxreloc",
           "--hidden-import", "metro_texpack", "--hidden-import", "metro_texdl", "--hidden-import", "metro_keymap", "--hidden-import", "metro_migrate", "--hidden-import", "metro_pad",
           "--hidden-import", "metro_i18n", "--hidden-import", "metro_env",
           "--hidden-import", "tkinter.filedialog", "--hidden-import", "PIL.ImageTk", "--hidden-import", "numpy",
           ]
    if os.name == "nt":
        cmd += ["--icon", str(icons / "icon.ico")]
    cmd += [str(L / "metro_launcher.py")]
    sh(*cmd)
    app = work / "dist" / NAME
    shutil.copytree(app, out / NAME)
    root = out / NAME
    shutil.copytree(a.kit, root / "kit", symlinks=True)
    lic = root / "licenses"
    lic.mkdir()
    if (ROOT / "LICENSE").is_file():
        shutil.copy2(ROOT / "LICENSE", lic / f"{NAME}-LICENSE.txt")
    nt = ROOT / "THIRD_PARTY_NOTICES.md"
    if nt.exists():
        shutil.copy2(nt, root / "THIRD_PARTY_NOTICES.md")
    if (ROOT / "licenses").is_dir():
        for p in (ROOT / "licenses").glob("*"):
            if p.is_file():
                shutil.copy2(p, lic / p.name)
    for p in (list((ROOT / "third_party" / "lato").glob("OFL*"))
              + list((ROOT / "third_party" / "noto").glob("OFL*"))):
        if p.is_file():
            shutil.copy2(p, lic / p.name)
    rl = ROOT / "recomplauncher.json"
    if rl.is_file():
        shutil.copy2(rl, root / rl.name)
    shareable(root)
    print(f"onedir: {root}")

    if a.appimage:
        appdir = work / "AppDir"
        (appdir / "usr").mkdir(parents=True)
        shutil.copytree(root, appdir / "usr" / "lib" / NAME, symlinks=True)
        if rl.is_file():
            shutil.copy2(rl, appdir / rl.name)
        (appdir / "AppRun").write_text(
            '#!/bin/sh\nHERE="$(dirname "$(readlink -f "$0")")"\n'
            f'exec "$HERE/usr/lib/{NAME}/{NAME}" "$@"\n', encoding="utf-8")
        (appdir / "AppRun").chmod(0o755)
        (appdir / f"{NAME}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={NAME}\nComment=Launcher for DJMAX Portable Clazziquai Edition and Black Square, recompiled\n"
            f"Exec={NAME}\nIcon={NAME}\nCategories=Game;\nTerminal=false\n"
            f"X-AppImage-Version={project_version()}\n", encoding="utf-8")
        make_icon(appdir / f"{NAME}.png")
        hicolor = appdir / "usr" / "share" / "icons" / "hicolor" / "256x256" / "apps"
        hicolor.mkdir(parents=True, exist_ok=True)
        shutil.copy2(appdir / f"{NAME}.png", hicolor / f"{NAME}.png")
        shareable(appdir)
        tool = a.appimagetool or Path(shutil.which("appimagetool") or "")
        if not tool or not tool.exists():
            sys.exit("appimagetool not found (--appimagetool)")
        tool = tool.resolve()
        arch = a.target.split("-", 1)[1]
        img = out / f"{DISPLAY}-{project_version()}-{a.target}.AppImage"
        env = dict(os.environ, ARCH=arch, APPIMAGE_EXTRACT_AND_RUN="1")
        info = update_info(a.target) if a.update_info is None else a.update_info
        runtime = ["--runtime-file", a.appimage_runtime.resolve()] if a.appimage_runtime else []
        sh(tool, "--no-appstream", *runtime, *(["-u", info] if info else []), appdir, img, env=env, cwd=out)
        print(f"AppImage: {img} ({img.stat().st_size >> 20} MiB)")
        if info:
            zs = img.with_name(img.name + ".zsync")
            if not zs.exists():
                sys.exit(f"appimagetool wrote no {zs.name}")
            print(f"zsync: {zs}")
    if a.archive:
        base = f"{DISPLAY}-{project_version()}-{a.target}"
        if a.target.startswith("windows"):
            with zipfile.ZipFile(out / (base + ".zip"), "w", zipfile.ZIP_DEFLATED) as z:
                for f in sorted(root.rglob("*")):
                    z.write(f, f.relative_to(out).as_posix())
            print(f"archive: {out / (base + '.zip')}")
        else:
            with tarfile.open(out / (base + ".tar.gz"), "w:gz") as tf:
                tf.add(root, arcname=NAME)
            print(f"archive: {out / (base + '.tar.gz')}")
    shutil.rmtree(work, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
