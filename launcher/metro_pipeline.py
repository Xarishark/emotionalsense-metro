"""EmotionalSense-Metro build pipeline: ISO/CHD/CSO/ZSO -> native game executable.

    disc image --(iso9660/chd/cso/zso)--> <data>/disc/PSP_GAME/... + <data>/disc_lba.txt
        --(pspdecrypt, separate GPL process)--> <data>/module/eboot.raw.elf
        --(metro_prxreloc)--> <data>/module/eboot.elf
        --(allegrexrecomp emit)--> <data>/gen/metro_*.c
        --(kit compiler: zig on Linux, llvm-mingw on Windows)--> <data>/game/...

Nothing produced here belongs in the repository or in any release package: it is
derived from the player's own disc and stays in `<data>`.
"""

from __future__ import annotations

import hashlib
import json
import os
import queue
import re
import shutil
import struct
import subprocess
import sys
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Optional

import metro_chd
import metro_config
import metro_edition
import metro_env
import metro_i18n
import metro_kit
import metro_prxreloc

REPO = Path(__file__).resolve().parent.parent
APP_NAME = "EmotionalSense-Metro"
SECTOR = 2048

# pspdecrypt (GPL-3.0) is executed strictly as a separate process, never linked.
PSPDECRYPT_URL = "https://github.com/John-K/pspdecrypt.git"
PSPDECRYPT_REV = "c156627db7634d395c380c0a9589130f603307fc"


def project_version() -> str:
    try:
        text = (REPO / "CMakeLists.txt").read_text(encoding="utf-8")
    except OSError:
        text = ""
    m = re.search(r"project\(emotionalsense_metro\s+VERSION\s+([0-9.]+)", text)
    if m:
        return m.group(1)
    try:                                  # a frozen launcher has no source tree
        import metro_kit
        mf = json.loads((metro_kit.default_kit_dir() / "manifest.json").read_text(encoding="utf-8"))
        return str(mf.get("version", "0.0.0"))
    except (OSError, ValueError, ImportError):
        return "0.0.0"


VERSION = project_version()


class PipelineError(RuntimeError):
    pass


def refuse_forbidden_data(path: Path) -> None:
    """Refuse to write extracted/generated data inside `psp-files/`."""
    p = Path(os.path.abspath(os.path.expanduser(str(path)))).resolve()
    parts = [c.lower() for c in p.parts]
    if "psp-files" in parts:
        raise PipelineError(f"Refusing to write data inside read-only psp-files directory: {p}")


def hash_image(path: Path, edition: metro_edition.Edition, progress: Callable[[float], None] = lambda f: None,
               cancelled: Callable[[], bool] = lambda: False) -> str:
    """SHA-256 of the image's 2048-byte sector stream (ISO, CSO/ZSO and CHD alike). Writes nothing; refuses an
    image that differs from the edition's retail reference, when it has one."""
    refused = PipelineError(metro_i18n.t("disc.mismatch"))
    with metro_chd.open_image(path) as f:
        size = metro_chd.image_size(f)
        if edition.iso_size and size != edition.iso_size:
            raise refused
        md = hashlib.sha256()
        f.seek(0)
        done = 0
        while done < size:
            if cancelled():
                raise PipelineError("cancelled")
            chunk = f.read(min(1 << 20, size - done))
            if not chunk:
                raise refused
            md.update(chunk)
            done += len(chunk)
            progress(done / size)
    if edition.iso_sha256 and md.hexdigest() != edition.iso_sha256:
        raise refused
    return md.hexdigest()


def remove_tree(path: Path) -> None:
    """Delete `path` without ever following a link out of it."""
    if path.is_symlink():
        path.unlink()
    elif getattr(os.path, "isjunction", lambda _p: False)(path):
        os.rmdir(path)
    elif path.is_dir():
        shutil.rmtree(path)
    else:
        path.unlink(missing_ok=True)


def _copy_library(src: Path, dst_dir: Path) -> None:
    """Copy a kit library (and a symlink as a symlink) beside a built game."""
    dst = dst_dir / src.name
    dst.parent.mkdir(parents=True, exist_ok=True)
    if src.is_symlink():
        link = os.readlink(src)
        if dst.is_symlink() and os.readlink(dst) == link:
            return
        if dst.is_symlink() or dst.exists():
            dst.unlink()
        os.symlink(link, dst)
    elif src.exists():
        tmp = dst.with_name(dst.name + ".new")
        shutil.copy2(src, tmp)
        os.replace(tmp, dst)


@dataclass
class IsoEntry:
    path: str
    lba: int
    size: int
    is_dir: bool


class Iso9660:
    def __init__(self, path: Path):
        self.path = Path(path)
        self.f = metro_chd.open_image(self.path)
        pvd = self._read(16 * SECTOR, SECTOR)
        if len(pvd) < SECTOR or pvd[1:6] != b"CD001" or pvd[0] != 1:
            self.f.close()
            raise PipelineError(f"{self.path} is not a valid ISO9660 disc image")
        root = pvd[156:156 + 34]
        self.root_lba = struct.unpack_from("<I", root, 2)[0]
        self.root_size = struct.unpack_from("<I", root, 10)[0]

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self) -> None:
        self.f.close()

    def _read(self, off: int, n: int) -> bytes:
        self.f.seek(off)
        return self.f.read(n)

    def walk(self) -> list[IsoEntry]:
        out: list[IsoEntry] = []
        seen: set[int] = set()

        def rec(lba: int, size: int, prefix: str) -> None:
            if lba in seen:
                return
            seen.add(lba)
            data = self._read(lba * SECTOR, size)
            pos = 0
            while pos < len(data):
                ln = data[pos]
                if ln == 0:
                    pos = (pos // SECTOR + 1) * SECTOR
                    continue
                r = data[pos:pos + ln]
                pos += ln
                e_lba = struct.unpack_from("<I", r, 2)[0]
                e_size = struct.unpack_from("<I", r, 10)[0]
                flags = r[25]
                nlen = r[32]
                name = r[33:33 + nlen]
                if name in (b"\x00", b"\x01"):
                    continue
                name_s = name.decode("ascii", "replace").split(";")[0]
                # a name that would leave disc/ (or break disc_lba.txt): the whole image is refused
                if not name_s.rstrip(". ") or any(c < " " or c in "/\\:" for c in name_s):
                    raise PipelineError(f"unsafe file name in the disc image: {name_s!r}")
                path = f"{prefix}{name_s}"
                is_dir = bool(flags & 2)
                out.append(IsoEntry(path, e_lba, e_size, is_dir))
                if is_dir:
                    rec(e_lba, e_size, path + "/")

        rec(self.root_lba, self.root_size, "")
        return out

    def read_file(self, e: IsoEntry) -> bytes:
        return self._read(e.lba * SECTOR, e.size)

    def extract(self, e: IsoEntry, dest: Path, progress: Callable[[int], None]) -> None:
        dest.parent.mkdir(parents=True, exist_ok=True)
        tmp = dest.with_name(dest.name + ".part")
        self.f.seek(e.lba * SECTOR)
        left = e.size
        with open(tmp, "wb") as o:
            while left:
                chunk = self.f.read(min(left, 8 << 20))
                if not chunk:
                    raise PipelineError(f"short read extracting {e.path}")
                o.write(chunk)
                left -= len(chunk)
                progress(len(chunk))
        tmp.replace(dest)


def parse_sfo(b: bytes) -> dict:
    if len(b) < 20 or b[:4] != b"\x00PSF":
        return {}
    key_tab, data_tab, n = struct.unpack_from("<III", b, 8)
    out = {}
    for i in range(n):
        ko, fmt, ln, _mx, do = struct.unpack_from("<HHIII", b, 20 + i * 16)
        end = b.index(b"\0", key_tab + ko)
        k = b[key_tab + ko:end].decode("utf-8", "replace")
        v = b[data_tab + do:data_tab + do + ln]
        if fmt == 0x0404 and len(v) >= 4:
            out[k] = struct.unpack("<I", v[:4])[0]
        else:
            out[k] = v.rstrip(b"\0").decode("utf-8", "replace")
    return out


def inspect_image(path: Path) -> tuple[dict, Optional[metro_edition.Edition]]:
    """Read PARAM.SFO from an ISO/CHD/CSO/ZSO and return `(sfo_dict, edition_or_none)`."""
    with Iso9660(path) as iso:
        entries = {e.path: e for e in iso.walk()}
        sfo_e = entries.get("PSP_GAME/PARAM.SFO")
        if not sfo_e or "PSP_GAME/SYSDIR/EBOOT.BIN" not in entries:
            raise PipelineError("This image does not look like a PSP UMD game (missing PARAM.SFO or EBOOT.BIN)")
        sfo = parse_sfo(iso.read_file(sfo_e))
    return sfo, metro_edition.identify(sfo)


LogFn = Callable[[str], None]
ProgressFn = Callable[[float, str], None]


@dataclass
class PipelineOptions:
    iso: Path
    data_dir: Path = field(default_factory=metro_config.default_data_dir)
    edition: str = metro_edition.DEFAULT
    work_dir: Path = REPO / "work"
    toolkit_build_dir: Path = REPO / "build"
    jobs: int = os.cpu_count() or 4
    force: bool = False
    pspdecrypt: Optional[Path] = None
    allegrexrecomp: Optional[Path] = None
    kit_dir: Optional[Path] = None


class Pipeline:
    STEPS = [
        ("check", "Checking build tools"),
        ("verify", "Checking disc image"),
        ("extract", "Extracting disc data and LBAs"),
        ("decrypt", "Decrypting and relocating EBOOT.BIN"),
        ("toolkit", "Preparing allegrexrecomp"),
        ("recomp", "Recompiling game code to C"),
        ("compile", "Compiling emotionalsense-metro"),
    ]

    def __init__(
        self,
        opts: PipelineOptions,
        log: LogFn = print,
        progress: ProgressFn = lambda f, s: None,
        cancelled: Callable[[], bool] = lambda: False,
    ):
        self.o = opts
        self.log = log
        self.progress = progress
        self.cancelled = cancelled
        self.edata = metro_edition.edition_dir(Path(opts.data_dir), opts.edition)
        self.elf = self.edata / "module" / "eboot.elf"
        self.raw_elf = self.edata / "module" / "eboot.raw.elf"
        self.gen = self.edata / "gen"
        self.game_build = self.edata / "build"
        self.game_exe = metro_config.game_binary(Path(opts.data_dir), opts.edition)
        self.prepared_file = self.edata / "prepared.json"
        self.kit: Optional[metro_kit.Kit] = None
        self.kit_dir = opts.kit_dir
        self._step_i = 0
        self.iso_sha256 = ""        # set by step_verify, which every write of disc data depends on

    def _kit(self) -> Optional[metro_kit.Kit]:
        """The build kit when it is present; a source checkout without it keeps
        using the system CMake toolchain."""
        if self.kit is None:
            d = self.kit_dir or metro_kit.default_kit_dir()
            if (d / "manifest.json").is_file() and (d / "target.json").is_file():
                self.kit = metro_kit.Kit(d)
                self.kit_dir = d
                try:
                    metro_chd.set_libchdr_dir(d)
                except AttributeError:
                    pass
        return self.kit

    def _frac(self, f: float, what: str) -> None:
        n = len(self.STEPS)
        self.progress((self._step_i + max(0.0, min(1.0, f))) / n, what)

    def run_cmd(
        self,
        cmd: list,
        cwd: Optional[Path] = None,
        env: Optional[dict] = None,
        quiet: bool = False,
    ) -> str:
        self.log("$ " + " ".join(str(c) for c in cmd))
        full_env = metro_env.child_env()
        if env:
            full_env.update(env)
        p = subprocess.Popen(
            [str(c) for c in cmd],
            cwd=str(cwd) if cwd else None,
            env=full_env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
        )
        lines: list[str] = []
        assert p.stdout is not None
        # Pipes cannot be polled with select() on Windows. Keep cancellation independent of output.
        output = queue.SimpleQueue()

        def read_output() -> None:
            try:
                with p.stdout as stream:
                    for line in stream:
                        output.put(line.rstrip("\n"))
            except OSError as exc:
                output.put(exc)
            finally:
                output.put(None)

        threading.Thread(target=read_output, daemon=True).start()
        start = last_log = time.monotonic()
        eof = False
        try:
            while not eof or p.poll() is None:
                if self.cancelled():
                    raise PipelineError("cancelled")
                try:
                    if eof:
                        p.wait(timeout=0.25)
                        break
                    line = output.get(timeout=0.25)
                    if line is None:
                        eof = True
                        continue
                    if isinstance(line, OSError):
                        raise PipelineError(f"reading {cmd[0]}: {line}") from line
                    lines.append(line)
                except (queue.Empty, subprocess.TimeoutExpired):
                    line = None
                now = time.monotonic()
                if (line is not None and not quiet) or now - last_log >= 1.5:
                    self.log(line or f"{Path(cmd[0]).name} ... {now - start:.0f}s")
                    last_log = now
        finally:
            if p.poll() is None:
                p.kill()
            rc = p.wait()
        if rc != 0:
            if quiet:
                for ln in lines[-40:]:
                    self.log(ln)
            raise PipelineError(f"command failed ({rc}): {cmd[0]}")
        return "\n".join(lines)

    # -- steps ---------------------------------------------------------------

    def step_check(self) -> None:
        refuse_forbidden_data(self.o.data_dir)
        metro_edition.check_key(self.o.edition)
        kit = self._kit()
        if kit is not None:
            want = "windows-x86_64" if sys.platform.startswith("win") else "linux-x86_64"
            if kit.target.get("name") != want:
                raise PipelineError(f"kit is for {kit.target.get('name')}, this is {want}")
            for name in ("pspdecrypt", "allegrexrecomp"):
                try:
                    kit.tool(name)
                except metro_kit.BuildError as e:
                    raise PipelineError(str(e)) from e
            self.log(f"tools OK (kit {kit.root})")
            return
        if getattr(sys, "frozen", False):
            raise PipelineError("the build kit was not found next to the launcher")
        need = {"cmake": "cmake", "cc": "gcc or clang"}
        missing = [f"{b} ({pkg})" for b, pkg in need.items() if not shutil.which(b)]
        if not (shutil.which("ninja") or shutil.which("make")):
            missing.append("ninja or make")
        if missing:
            raise PipelineError("Missing required build tools: " + ", ".join(missing))
        if not (REPO / "psprecomp" / "CMakeLists.txt").exists():
            raise PipelineError("psprecomp submodule missing; run: git submodule update --init --recursive")
        if shutil.which("pkg-config"):
            if subprocess.run(["pkg-config", "--exists", "sdl2"]).returncode != 0:
                raise PipelineError("SDL2 development files not found via pkg-config (sdl2)")
            if subprocess.run(["pkg-config", "--exists", "libavcodec", "libavutil"]).returncode != 0:
                raise PipelineError("FFmpeg development files not found via pkg-config (libavcodec, libavutil)")
        self.log("tools OK")

    def step_verify(self) -> None:
        if not Path(self.o.iso).is_file():
            raise PipelineError(f"Disc image not found: {self.o.iso}")
        sfo, _ = inspect_image(self.o.iso)
        disc_id = sfo.get("DISC_ID", "?")
        title = sfo.get("TITLE", "?")
        ver = sfo.get("DISC_VERSION", "?")
        self.log(f"Disc: {title} [{disc_id}] version {ver}")
        try:
            metro_edition.require_supported(sfo, self.o.edition)
        except metro_edition.EditionError as e:
            if not self.o.force:
                raise PipelineError(str(e)) from e
            self.log(f"WARNING: {e}")
        # never skipped, not even by --force
        ref = metro_edition.EDITIONS[self.o.edition]
        self.iso_sha256 = hash_image(Path(self.o.iso), ref, lambda f: self._frac(f, "Checking disc image"),
                                     self.cancelled)
        self.log(f"disc image SHA-256: {self.iso_sha256}")

    def step_extract(self) -> None:
        if not self.iso_sha256:
            self.step_verify()
        disc = self.edata / "disc"
        marker = self.edata / ".extracted.json"
        lba_file = self.edata / "disc_lba.txt"
        stamp = {"iso_sha256": self.iso_sha256}
        if marker.exists() and lba_file.exists() and (disc / "PSP_GAME/SYSDIR/EBOOT.BIN").is_file() and not self.o.force:
            try:
                if json.loads(marker.read_text(encoding="utf-8")) == stamp:
                    self.log(f"disc already extracted in {disc}")
                    return
            except (OSError, ValueError):
                pass
        with Iso9660(self.o.iso) as iso:
            entries = [e for e in iso.walk() if not e.is_dir]      # refuses unsafe names before anything is deleted
            if disc.resolve() in Path(self.o.iso).resolve().parents:
                raise PipelineError(f"the disc image is inside {disc}; move it elsewhere first")
            # no marker while the tree is incomplete, and nothing from another image stays in it
            marker.unlink(missing_ok=True)
            remove_tree(disc)
            disc.mkdir(parents=True)
            metro_edition.write_disc_lba(self.edata, entries)
            total = sum(e.size for e in entries) or 1
            done = 0

            def prog(n: int) -> None:
                nonlocal done
                done += n
                self._frac(done / total, f"Extracting... {done >> 20} / {total >> 20} MiB")
                if self.cancelled():
                    raise PipelineError("cancelled")

            root = disc.resolve()
            for e in entries:
                dest = disc / e.path
                if root not in dest.resolve().parents:
                    raise PipelineError(f"unsafe path in the disc image: {e.path!r}")
                self.log(f"  {e.path} ({e.size:,} bytes)")
                iso.extract(e, dest, prog)
        metro_edition.shared_ms(self.o.data_dir).mkdir(parents=True, exist_ok=True)
        metro_edition.migrate_ms(self.o.data_dir, self.o.edition, log=self.log)
        metro_config.write_atomic(marker, json.dumps(stamp))
        self.log(f"extracted to {disc} and wrote {lba_file}")

    def _find_pspdecrypt(self) -> Path:
        if self.o.pspdecrypt:
            p = Path(self.o.pspdecrypt)
            if p.is_file():
                return p
            raise PipelineError(f"pspdecrypt not found at {p}")
        kit = self._kit()
        if kit is not None:
            try:
                return kit.tool("pspdecrypt")
            except metro_kit.BuildError as e:
                raise PipelineError(str(e)) from e
        candidates = [
            self.o.work_dir / "tools" / "pspdecrypt" / "pspdecrypt",
            REPO / "work" / "tools" / "pspdecrypt" / "pspdecrypt",
        ]
        for c in candidates:
            if c.is_file() and os.access(c, os.X_OK):
                return c
        found = shutil.which("pspdecrypt")
        if found:
            return Path(found)
        raise PipelineError(
            "pspdecrypt not found. Build it separately (GPL-3.0) at work/tools/pspdecrypt/pspdecrypt "
            "or pass --pspdecrypt PATH."
        )

    def step_decrypt(self) -> None:
        eboot = self.edata / "disc" / "PSP_GAME" / "SYSDIR" / "EBOOT.BIN"
        if not eboot.is_file():
            raise PipelineError(f"Missing extracted EBOOT.BIN at {eboot}")
        self.elf.parent.mkdir(parents=True, exist_ok=True)
        data = self.raw_elf.read_bytes() if self.raw_elf.is_file() and not self.o.force else b""
        want = metro_edition.check_key(self.o.edition).sha256
        if hashlib.sha256(data).hexdigest() != want:       # absent, truncated or another build: decrypt again
            self.raw_elf.unlink(missing_ok=True)
            self.run_cmd([self._find_pspdecrypt(), eboot, "-o", self.raw_elf])
            data = self.raw_elf.read_bytes() if self.raw_elf.exists() else b""
        if data[:4] != b"\x7fELF":
            raise PipelineError("pspdecrypt did not produce a valid ELF")
        try:
            metro_edition.check_executable(self.o.edition, data)
        except metro_edition.EditionError as e:
            raise PipelineError(str(e)) from e
        try:
            out, st = metro_prxreloc.relocate(data)
        except metro_prxreloc.RelocError as e:
            raise PipelineError(f"PRX relocation failed: {e}") from e
        # relocated on every run (cheap), so a truncated eboot.elf never survives
        part = self.elf.with_name(self.elf.name + ".part")
        part.write_bytes(out)
        os.replace(part, self.elf)
        self.log(f"relocations: {st['total']} ({st['applied']} applied, {st['noop']} no-op)")
        self.log(f"ELF: {self.elf} ({self.elf.stat().st_size:,} bytes)")

    def _find_allegrexrecomp(self) -> Optional[Path]:
        if self.o.allegrexrecomp:
            p = Path(self.o.allegrexrecomp)
            return p if p.is_file() and os.access(p, os.X_OK) else None
        kit = self._kit()
        if kit is not None:
            try:
                return kit.tool("allegrexrecomp")
            except metro_kit.BuildError:
                return None
        for root in (self.o.toolkit_build_dir, self.game_build):
            base = root / "psprecomp" / "tools" / "allegrexrecomp"
            if base.is_dir():
                for p in base.rglob("allegrexrecomp"):
                    if p.is_file() and os.access(p, os.X_OK):
                        return p
        return None

    def step_toolkit(self) -> None:
        if self._kit() is not None:
            self.log(f"allegrexrecomp ready: {self._find_allegrexrecomp()}")
            return
        if self._find_allegrexrecomp() is not None:
            self.log(f"allegrexrecomp ready: {self._find_allegrexrecomp()}")
            return
        gen = ["-G", "Ninja"] if shutil.which("ninja") else []
        self.run_cmd(
            ["cmake", "-S", REPO, "-B", self.o.toolkit_build_dir, *gen, "-DCMAKE_BUILD_TYPE=Release"],
            quiet=True,
        )
        self.run_cmd(
            ["cmake", "--build", self.o.toolkit_build_dir, "--target", "allegrexrecomp", "-j", str(self.o.jobs)],
            quiet=True,
        )
        if self._find_allegrexrecomp() is None:
            raise PipelineError("allegrexrecomp was not built")

    def step_recomp(self) -> None:
        tool = self._find_allegrexrecomp()
        if tool is None:
            raise PipelineError("allegrexrecomp not found")
        self.gen.mkdir(parents=True, exist_ok=True)
        self.run_cmd([tool, "funcs", self.elf], quiet=True)
        self._frac(0.25, "Generating C files")
        fresh = self.edata / "gen.new"
        if fresh.exists():
            shutil.rmtree(fresh)
        fresh.mkdir(parents=True)
        out = self.run_cmd([tool, "emit", self.elf, fresh, "metro"], quiet=True)
        self._frac(0.5, "Updating generated files")
        new_names = {p.name for p in fresh.iterdir()}
        for old in list(self.gen.iterdir()):
            if old.name not in new_names:
                old.unlink()
        changed = 0
        for p in fresh.iterdir():
            if self.cancelled():
                raise PipelineError("cancelled")
            dst = self.gen / p.name
            if not dst.exists() or dst.read_bytes() != p.read_bytes():
                shutil.copy2(p, dst)
                changed += 1
        shutil.rmtree(fresh)
        kit = self._kit()
        delay_script = (kit.path("bin/check_delay_slots.py") if kit is not None
                        else REPO / "scripts" / "check_delay_slots.py")
        if delay_script.is_file():
            self._frac(0.75, "Checking delay slots")
            import runpy
            saved_argv, sys.argv = sys.argv, [str(delay_script), str(self.gen)]
            try:
                runpy.run_path(str(delay_script), run_name="__main__")
            except SystemExit as e:
                if e.code not in (0, None):
                    raise PipelineError("generated C lost a delay slot") from e
            finally:
                sys.argv = saved_argv
        for ln in out.splitlines()[-3:]:
            self.log(ln)
        self.log(f"{len(new_names)} files generated in {self.gen}, {changed} changed")

    def step_compile(self) -> None:
        """One build per edition. Linux: the game as a library (the shell loads it) plus the shell, the one way to play there; elsewhere
        the executable."""
        kit = self._kit()
        if kit is not None:
            t0 = time.monotonic()
            try:
                res = metro_kit.build_game(
                    kit, self.gen, self.game_build, self.o.jobs, progress=self._frac,
                    log=self.log, cancelled=self.cancelled, mode="game", edition=self.o.edition)
            except metro_kit.BuildError as e:
                raise PipelineError(str(e)) from e
            outs = [(res.primary, self.game_exe)]
            if res.shell is not None:
                outs.append((res.shell, metro_config.shell_binary(Path(self.o.data_dir))))
            for src, dst in outs:
                if not src.is_file():
                    raise PipelineError(f"Expected build output not found at {src}")
                dst.parent.mkdir(parents=True, exist_ok=True)
                tmp = dst.with_name(dst.name + ".new")
                shutil.copy2(src, tmp)
                os.replace(tmp, dst)      # a shell that is running keeps its old file
                for lib in res.run_files or []:
                    _copy_library(lib, dst.parent)
            self._write_prepared()
            self.log(f"{'library' if metro_config.on_shell() else 'executable'}: {self.game_exe} "
                     f"({self.game_exe.stat().st_size >> 20} MiB) built in {time.monotonic() - t0:.0f} s")
            return
        gen = ["-G", "Ninja"] if shutil.which("ninja") else []
        shell = metro_config.on_shell()
        t0 = time.monotonic()
        self.run_cmd(
            [
                "cmake", "-S", REPO, "-B", self.game_build, *gen,
                "-DCMAKE_BUILD_TYPE=Release",
                f"-DMETRO_GEN_DIR={self.gen}",
                f"-DMETRO_EDITION={self.o.edition}",
                f"-DMETRO_SHELL_LIB={'ON' if shell else 'OFF'}",
            ],
            quiet=True,
        )
        self.run_cmd(
            ["cmake", "--build", self.game_build, "--target", "emotionalsense-metro", *(["emotionalsense-metro-shell"] if shell else []),
             "-j", str(self.o.jobs)],
            quiet=True,
        )
        built = self.game_build / "game" / (self.game_exe.name if shell else metro_config.GAME_BIN)
        if not built.is_file():
            raise PipelineError(f"Expected game binary not found at {built}")
        outs = [(built, self.game_exe)]
        if shell:
            outs.append((self.game_build / "shell" / metro_config.SHELL_BIN, metro_config.shell_binary(Path(self.o.data_dir))))
        for src, dst in outs:
            if not src.is_file():
                raise PipelineError(f"Expected build output not found at {src}")
            dst.parent.mkdir(parents=True, exist_ok=True)
            tmp = dst.with_name(dst.name + ".new")
            shutil.copy2(src, tmp)
            os.replace(tmp, dst)      # a shell that is running keeps its old file
        self._write_prepared()
        self.log(f"{'library' if shell else 'executable'}: {self.game_exe} ({self.game_exe.stat().st_size >> 20} MiB) built in {time.monotonic() - t0:.0f} s")

    def _write_prepared(self) -> None:
        if self.game_exe.name != metro_config.GAME_BIN:      # the library replaced an older build's executable (Windows before the shell)
            (self.game_exe.parent / metro_config.GAME_BIN).unlink(missing_ok=True)
        st = self.o.iso.stat() if self.o.iso.is_file() else None
        old = {}
        if not st:          # rebuilt without the image (after an update): keep what is known about it
            try:
                old = json.loads(self.prepared_file.read_text(encoding="utf-8"))
            except (OSError, ValueError):
                pass
        raw_sha = hashlib.sha256(self.raw_elf.read_bytes()).hexdigest() if self.raw_elf.is_file() else ""
        meta = {
            "version": VERSION,
            "edition": self.o.edition,
            "iso_name": self.o.iso.name if st else old.get("iso_name", ""),
            "iso_size": st.st_size if st else old.get("iso_size", 0),
            "eboot_sha256": raw_sha,
            "binary": str(self.game_exe),
        }
        self.prepared_file.write_text(json.dumps(meta, indent=2, sort_keys=True) + "\n", encoding="utf-8")

    def is_prepared(self) -> bool:
        if not self.prepared_file.is_file() or not self.game_exe.is_file() or not self.elf.is_file():
            return False
        try:
            meta = json.loads(self.prepared_file.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return False
        return meta.get("edition") == self.o.edition and meta.get("version") == VERSION

    def run(self, only: Optional[list[str]] = None) -> Path:
        for i, (name, title) in enumerate(self.STEPS):
            if only and name not in only:
                continue
            if self.cancelled():
                raise PipelineError("cancelled")
            self._step_i = i
            self._frac(0.0, title)
            self.log(f"\n=== [{i + 1}/{len(self.STEPS)}] {title} ===")
            getattr(self, f"step_{name}")()
            if name == "verify" and not only:       # only now: a refused disc leaves the previous preparation as it was
                self.prepared_file.unlink(missing_ok=True)
                metro_config.mark_prepared(self.o.data_dir, self.o.edition, done=False)
        if not only:
            metro_config.mark_prepared(self.o.data_dir, self.o.edition, done=True)
        self.progress(1.0, "Done")
        return self.game_exe
