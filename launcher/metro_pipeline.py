"""EmotionalSense-Metro build pipeline: ISO/CHD/CSO/ZSO -> native game executable.

    disc image --(iso9660/chd/cso/zso)--> <data>/disc/PSP_GAME/... + <data>/disc_lba.txt
        --(pspdecrypt, separate GPL process)--> <data>/module/eboot.raw.elf
        --(metro_prxreloc)--> <data>/module/eboot.elf
        --(allegrexrecomp emit)--> <data>/gen/metro_*.c
        --(cmake + ninja/make)--> <data>/game/emotionalsense-metro

Nothing produced here belongs in the repository or in any release package: it is
derived from the player's own disc and stays in `<data>`.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Optional

import metro_chd
import metro_config
import metro_edition
import metro_env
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
        return "0.0.0"
    m = re.search(r"project\(emotionalsense_metro\s+VERSION\s+([0-9.]+)", text)
    return m.group(1) if m else "0.0.0"


VERSION = project_version()


class PipelineError(RuntimeError):
    pass


def refuse_forbidden_data(path: Path) -> None:
    """Refuse to write extracted/generated data inside `psp-files/`."""
    p = Path(os.path.abspath(os.path.expanduser(str(path)))).resolve()
    parts = [c.lower() for c in p.parts]
    if "psp-files" in parts:
        raise PipelineError(f"Refusing to write data inside read-only psp-files directory: {p}")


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
        self._step_i = 0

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
        for line in p.stdout:
            line = line.rstrip("\n")
            lines.append(line)
            if not quiet:
                self.log(line)
            if self.cancelled():
                p.terminate()
                raise PipelineError("cancelled")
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

    def step_extract(self) -> None:
        disc = self.edata / "disc"
        marker = self.edata / ".extracted.json"
        lba_file = self.edata / "disc_lba.txt"
        st = self.o.iso.stat()
        stamp = {"iso_size": st.st_size, "iso_name": self.o.iso.name}
        if marker.exists() and lba_file.exists() and not self.o.force:
            try:
                if json.loads(marker.read_text(encoding="utf-8")) == stamp:
                    self.log(f"disc already extracted in {disc}")
                    return
            except Exception:
                pass
        with Iso9660(self.o.iso) as iso:
            entries = [e for e in iso.walk() if not e.is_dir]
            metro_edition.write_disc_lba(self.edata, entries)
            total = sum(e.size for e in entries) or 1
            done = 0

            def prog(n: int) -> None:
                nonlocal done
                done += n
                self._frac(done / total, f"Extracting... {done >> 20} / {total >> 20} MiB")
                if self.cancelled():
                    raise PipelineError("cancelled")

            for e in entries:
                dest = disc / e.path
                if dest.exists() and dest.stat().st_size == e.size:
                    prog(e.size)
                    continue
                self.log(f"  {e.path} ({e.size:,} bytes)")
                iso.extract(e, dest, prog)
        metro_edition.shared_ms(self.o.data_dir).mkdir(parents=True, exist_ok=True)
        metro_edition.migrate_ms(self.o.data_dir, self.o.edition, log=self.log)
        marker.write_text(json.dumps(stamp), encoding="utf-8")
        self.log(f"extracted to {disc} and wrote {lba_file}")

    def _find_pspdecrypt(self) -> Path:
        if self.o.pspdecrypt:
            p = Path(self.o.pspdecrypt)
            if p.is_file():
                return p
            raise PipelineError(f"pspdecrypt not found at {p}")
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
        if self.elf.exists() and self.raw_elf.exists() and not self.o.force:
            metro_edition.check_executable(self.o.edition, self.raw_elf.read_bytes())
            self.log(f"module already decrypted and relocated: {self.elf}")
            return
        tool = self._find_pspdecrypt()
        self.elf.parent.mkdir(parents=True, exist_ok=True)
        self.run_cmd([tool, eboot, "-o", self.raw_elf])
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
        self.elf.write_bytes(out)
        self.log(f"relocations: {st['total']} ({st['applied']} applied, {st['noop']} no-op)")
        self.log(f"ELF: {self.elf} ({self.elf.stat().st_size:,} bytes)")

    def _find_allegrexrecomp(self) -> Optional[Path]:
        if self.o.allegrexrecomp:
            p = Path(self.o.allegrexrecomp)
            return p if p.is_file() and os.access(p, os.X_OK) else None
        for root in (self.o.toolkit_build_dir, self.game_build):
            base = root / "psprecomp" / "tools" / "allegrexrecomp"
            if base.is_dir():
                for p in base.rglob("allegrexrecomp"):
                    if p.is_file() and os.access(p, os.X_OK):
                        return p
        return None

    def step_toolkit(self) -> None:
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
        fresh = self.edata / "gen.new"
        if fresh.exists():
            shutil.rmtree(fresh)
        fresh.mkdir(parents=True)
        out = self.run_cmd([tool, "emit", self.elf, fresh, "metro"], quiet=True)
        new_names = {p.name for p in fresh.iterdir()}
        for old in list(self.gen.iterdir()):
            if old.name not in new_names:
                old.unlink()
        changed = 0
        for p in fresh.iterdir():
            dst = self.gen / p.name
            if not dst.exists() or dst.read_bytes() != p.read_bytes():
                shutil.copy2(p, dst)
                changed += 1
        shutil.rmtree(fresh)
        delay_script = REPO / "scripts" / "check_delay_slots.py"
        if delay_script.is_file():
            self.run_cmd([sys.executable, str(delay_script), str(self.gen)], quiet=True)
        for ln in out.splitlines()[-3:]:
            self.log(ln)
        self.log(f"{len(new_names)} files generated in {self.gen}, {changed} changed")

    def step_compile(self) -> None:
        gen = ["-G", "Ninja"] if shutil.which("ninja") else []
        self.run_cmd(
            [
                "cmake", "-S", REPO, "-B", self.game_build, *gen,
                "-DCMAKE_BUILD_TYPE=Release",
                f"-DMETRO_GEN_DIR={self.gen}",
                f"-DMETRO_EDITION={self.o.edition}",
            ],
            quiet=True,
        )
        self.run_cmd(
            ["cmake", "--build", self.game_build, "--target", "emotionalsense-metro", "-j", str(self.o.jobs)],
            quiet=True,
        )
        built = self.game_build / "game" / metro_config.GAME_BIN
        if not built.is_file():
            raise PipelineError(f"Expected game binary not found at {built}")
        self.game_exe.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(built, self.game_exe)
        self._write_prepared()
        self.log(f"executable: {self.game_exe} ({self.game_exe.stat().st_size >> 20} MiB)")
        self._build_shell()

    def _build_shell(self) -> None:
        """Linux: the same game as a library plus the shell that opens CE and BS in one window (L/R on the title). A second build
        directory (the library is position-independent); a failure here costs only the shell, the executable above is done."""
        if not sys.platform.startswith("linux"):
            return
        d = Path(self.o.data_dir)
        build = self.edata / "build_shell"
        t0 = time.monotonic()
        try:
            self.run_cmd(["cmake", "-S", REPO, "-B", build, *(["-G", "Ninja"] if shutil.which("ninja") else []),
                          "-DCMAKE_BUILD_TYPE=Release", f"-DMETRO_GEN_DIR={self.gen}", f"-DMETRO_EDITION={self.o.edition}",
                          "-DMETRO_SHELL_LIB=ON"], quiet=True)
            self.run_cmd(["cmake", "--build", build, "--target", "emotionalsense-metro", "emotionalsense-metro-shell", "-j", str(self.o.jobs)],
                         quiet=True)
            for src, dst in ((build / "game" / f"libmetro_game_{self.o.edition}.so", metro_config.game_lib(d, self.o.edition)),
                             (build / "shell" / metro_config.SHELL_BIN, metro_config.shell_binary(d))):
                dst.parent.mkdir(parents=True, exist_ok=True)
                tmp = dst.with_name(dst.name + ".new")
                shutil.copy2(src, tmp)
                os.replace(tmp, dst)      # a shell that is running keeps its old file
        except (PipelineError, OSError) as e:
            self.log(f"shell: not built ({e}); the game still runs by itself, only the CE/BS switch is missing")
            return
        self.log(f"shell: library and shell built in {time.monotonic() - t0:.0f} s")

    def _write_prepared(self) -> None:
        st = self.o.iso.stat() if self.o.iso.exists() else None
        raw_sha = hashlib.sha256(self.raw_elf.read_bytes()).hexdigest() if self.raw_elf.is_file() else ""
        meta = {
            "version": VERSION,
            "edition": self.o.edition,
            "iso_name": self.o.iso.name if st else "",
            "iso_size": st.st_size if st else 0,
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
        if not only and self.prepared_file.exists():
            self.prepared_file.unlink()
        for i, (name, title) in enumerate(self.STEPS):
            if only and name not in only:
                continue
            if self.cancelled():
                raise PipelineError("cancelled")
            self._step_i = i
            self._frac(0.0, title)
            self.log(f"\n=== [{i + 1}/{len(self.STEPS)}] {title} ===")
            getattr(self, f"step_{name}")()
        self.progress(1.0, "Done")
        return self.game_exe
