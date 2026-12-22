"""Verified downloads of the AI upscaling tools and models, for the texture pack (round 21).

Nothing here ships in a package except this code: the tools and models come from their official releases
(URL and sha256 pinned below) into `<data>/tools`, on the player's machine, on demand. Same pins as the
EmotionalSense-P3 launcher.

  avideo4  realesrgan-ncnn-vulkan + realesr-animevideov3 (any Vulkan GPU)
  dat2     ONNX Runtime (a pinned wheel unpacked into <data>/tools/ort) + 4xTextureDAT2_otf (CUDA, DirectML or CPU)
"""

from __future__ import annotations

import hashlib
import os
import platform
import shutil
import ssl
import sys
import urllib.request
import zipfile
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Dict, List, Optional, Tuple

ATTRIBUTION = ("Real-ESRGAN, realesr-animevideov3 and realesrgan-ncnn-vulkan (BSD-3-Clause, Xintao Wang); ncnn (BSD-3-Clause, Tencent); "
               "ONNX Runtime (MIT, Microsoft); "
               "4xTextureDAT2_otf by Philip Hofmann (CC BY 4.0), "
               "https://creativecommons.org/licenses/by/4.0/ ; https://github.com/Phhofm/models")

MODELS = ("avideo4", "dat2")              # the default first
# Measured on the development machine (RTX 3060); the screen says "about" (updated by the round 21 report).
ESTIMATE_MINUTES = 20          # the whole job on a GPU: downloads, dump, upscaling
ESTIMATE_MINUTES_AVIDEO4 = 15  # avideo4: the dump is nearly all of it
ESTIMATE_MINUTES_CPU = 75      # dat2 on the CPU


@dataclass(frozen=True)
class Tool:
    name: str
    url: str
    sha256: str
    size_mb: int
    exe: str                 # path of the program inside the unpacked folder
    models: str              # a folder that must exist after unpacking
    dest: str = ""           # unpack into <tools>/<dest> (for an archive that has no top folder)


_RE = "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/"   # the official release; has realesr-animevideov3
TOOLS: Dict[str, List[Tool]] = {
    "linux-x86_64": [
        Tool("realesrgan", _RE + "realesrgan-ncnn-vulkan-20220424-ubuntu.zip",
             "e5aa6eb131234b87c0c51f82b89390f5e3e642b7b70f2b9bbe95b6a285a40c96", 45,
             "realesrgan/realesrgan-ncnn-vulkan", "realesrgan/models", "realesrgan"),
    ],
    "windows-x86_64": [
        Tool("realesrgan", _RE + "realesrgan-ncnn-vulkan-20220424-windows.zip",
             "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d", 43,
             "realesrgan/realesrgan-ncnn-vulkan.exe", "realesrgan/models", "realesrgan"),
    ],
}

# TextureDAT2 as ONNX: the author's own release asset (CC BY 4.0), the same file the project's
# reference pack was made with.
MODEL_URL = ("https://github.com/Phhofm/models/releases/download/4xTextureDAT2_otf/"
             "4xTextureDAT2_otf_fp32_opset17.onnx")
MODEL_SHA256 = "1983ca762d159b33e029e36adfca3b90b7d934321f0d64ffb0a2ca692f682559"
MODEL_MB = 48

# ONNX Runtime wheels (PyPI, pinned). The launcher is frozen with Python 3.13; a run from source on
# 3.14 needs the cp314 wheels. {variant: {(system, python tag): (url, sha256, MB)}}
_PH = "https://files.pythonhosted.org/packages/"
ORT: Dict[str, Dict[Tuple[str, str], Tuple[str, str, int]]] = {
    "cpu": {   # onnxruntime 1.32.0
        ("linux", "cp313"): (_PH + "92/74/1f7c51522822e93aa91f633ebcd75688e2deebeca5901b2e6da8a8c5ad7c/onnxruntime-1.32.0-cp313-cp313-manylinux_2_28_x86_64.whl", "02ea12a28c069ea8510093d95a7f6ff8126bfd9fc5c0d3381c03b80fb2b424ba", 26),
        ("linux", "cp314"): (_PH + "94/b5/cd55e7f1dfcf2e5fbf3a6915a8c6b4cf81df091e81de2db40e58357ffba4/onnxruntime-1.32.0-cp314-cp314-manylinux_2_28_x86_64.whl", "48b878f9551d465aa79ee94ecaf49a1f6b5d27f2975efa775ded374db14d0af1", 26),
        ("windows", "cp313"): (_PH + "6f/ee/a776ccc71ba54de3739c20c7c815d9695c55db1d08e2b3c621452676c23f/onnxruntime-1.32.0-cp313-cp313-win_amd64.whl", "c7f9aa98036ba2a47aa041a4a8c6d0a1f7bfe1bde44c131dcd15ce334f2f148d", 16),
        ("windows", "cp314"): (_PH + "da/50/bcc038601b4c044f07925ac11dc04e8ad4bbea87db9b4b3a2ac0823c6ddb/onnxruntime-1.32.0-cp314-cp314-win_amd64.whl", "2b08ee990d00ab2ee129c5e039f7339963335a4d76f5bd22bfb4f896ae1cec0a", 17),
    },
    "dml": {   # onnxruntime-directml 1.24.4 (Windows, any GPU). NOT measured yet: needs a Windows machine with a GPU
        ("windows", "cp313"): (_PH + "60/53/2bd2696fac19cf8ca55496a0bcfe431f3aff9579eabbb0e231dc238acf6f/onnxruntime_directml-1.24.4-cp313-cp313-win_amd64.whl", "2f1031cb2281e5b27cca9efe0b9399317c7286e4d226f7a79d4ab79bbd94d19e", 24),
        ("windows", "cp314"): (_PH + "b7/04/816932a3ade867a687e406716ca76e0774c6b921545b45818e3ebfcc54ce/onnxruntime_directml-1.24.4-cp314-cp314-win_amd64.whl", "51d86bb949488e572b00422f344990a4a81d982416d73b6c0e4ced2bcd423d19", 25),
    },
    "cuda": {  # onnxruntime-gpu 1.32.0 (the PyPI build is CUDA 13.0); needs CUDA 13 and cuDNN 9 on the system (not downloaded: ~2 GB)
        ("linux", "cp313"): (_PH + "a9/b6/759cc7838e5640d30e365e3b8466987172526faabf1779f0bf776f566b1e/onnxruntime_gpu-1.32.0-cp313-cp313-manylinux_2_28_x86_64.whl", "d3cec70e7a7dcfb085e0e6458210211541a33ffbf89c6a6e4e3d6adf7262cd6d", 240),
        ("linux", "cp314"): (_PH + "3f/dd/96aa2326c63667e65282733ce6fa1206389f9f62a62d19187ffb4523b311/onnxruntime_gpu-1.32.0-cp314-cp314-manylinux_2_28_x86_64.whl", "98a4ec16dd3c39cff09f1fcbc11fe7cd8074d9953ee6ca3827d5c2847c2a92db", 240),
    },
}


class TexPackError(RuntimeError):
    pass


class Cancelled(TexPackError):
    pass


# -- what this machine can do -------------------------------------------------------------------

def platform_key() -> Optional[str]:
    """linux-x86_64 / windows-x86_64, or None: the upscaling tools have no arm64 build."""
    m = platform.machine().lower()
    arch = "x86_64" if m in ("x86_64", "amd64") else ("arm64" if m in ("arm64", "aarch64") else m)
    system = "windows" if sys.platform.startswith("win") else "linux" if sys.platform.startswith("linux") else sys.platform
    key = f"{system}-{arch}"
    return key if key in TOOLS else None


def arch_name() -> str:
    return platform.machine().lower() or "this CPU"


def vulkan_present() -> bool:
    """Is there a Vulkan loader? (The tools then fail on their own if there is no device.)"""
    import ctypes
    names = ("vulkan-1.dll",) if sys.platform.startswith("win") else ("libvulkan.so.1", "libvulkan.so")
    for n in names:
        try:
            ctypes.CDLL(n)
            return True
        except OSError:
            continue
    return False


def system_name() -> str:
    return "windows" if sys.platform.startswith("win") else "linux"


def py_tag() -> str:
    return f"cp{sys.version_info.major}{sys.version_info.minor}"


def cuda_present() -> bool:
    """Linux: are CUDA 13 and cuDNN 9 installed on the system (onnxruntime-gpu does not carry them)?
    The PyPI wheel pinned above (1.27 and later) is built with CUDA 13.0; CUDA 12 does not work with it."""
    import ctypes
    if system_name() != "linux":
        return False
    try:
        for n in ("libcudart.so.13", "libcublasLt.so.13", "libcublas.so.13", "libcurand.so.10", "libcudnn.so.9"):
            ctypes.CDLL(n)
        return True
    except OSError:
        return False


def cuda_hint() -> bool:
    """An NVIDIA driver is loaded but CUDA 13 + cuDNN 9 are not found: the job falls to the CPU, and says why."""
    return (system_name() == "linux" and not os.environ.get("METRO_ORT_PATH")
            and os.path.exists("/proc/driver/nvidia/version") and not cuda_present())


CUDA_HINT = ("an NVIDIA graphics card was found, but CUDA 13 and cuDNN 9 are not installed (CUDA 12 does not work "
             "with the ONNX Runtime used here): TextureDAT2 runs on the processor")


def ort_variant() -> str:
    """cuda (Linux with CUDA), dml (Windows: DirectML, any GPU), else cpu."""
    if system_name() == "windows":
        return "dml" if (system_name(), py_tag()) in ORT["dml"] else "cpu"
    return "cuda" if cuda_present() and (system_name(), py_tag()) in ORT["cuda"] else "cpu"


def ort_wheel(variant: Optional[str] = None) -> Tuple[str, str, int]:
    v = variant or ort_variant()
    w = ORT[v].get((system_name(), py_tag()))
    if not w:
        raise TexPackError(f"no ONNX Runtime build pinned for {system_name()} Python {py_tag()}")
    return w


def tools_for(key: str, model: str) -> List[Tool]:
    return TOOLS[key] if model == "avideo4" else []


def uses_gpu(model: str = "dat2") -> bool:
    """avideo4 always runs on the Vulkan GPU; dat2 on CUDA/DirectML when there is one, else the CPU."""
    return model == "avideo4" or bool(os.environ.get("METRO_ORT_PATH")) or ort_variant() != "cpu"


def estimate_minutes(model: str = "dat2") -> int:
    if model == "avideo4":
        return ESTIMATE_MINUTES_AVIDEO4
    return ESTIMATE_MINUTES if uses_gpu(model) else ESTIMATE_MINUTES_CPU


def download_size_mb(model: str = "dat2") -> int:
    k = platform_key()
    if not k:
        return 0
    if model == "avideo4":
        return sum(t.size_mb for t in tools_for(k, model))
    try:
        ort = 0 if os.environ.get("METRO_ORT_PATH") else ort_wheel()[2]
    except TexPackError:
        ort = 0
    return ort + MODEL_MB


# -- download -----------------------------------------------------------------------------------

def sha256_file(p: Path) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for blk in iter(lambda: f.read(1 << 20), b""):
            h.update(blk)
    return h.hexdigest()


# The frozen launcher carries an OpenSSL built on Ubuntu, which looks for certificates in /usr/lib/ssl only;
# SteamOS, Arch, Fedora and others keep them elsewhere ("unable to get local issuer certificate").
_CA_FILES = ("/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
             "/etc/ssl/ca-bundle.pem", "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", "/etc/ssl/cert.pem")


def ssl_context(ca_files=_CA_FILES) -> ssl.SSLContext:
    """The default verifying context, plus on Linux the system's certificate bundle (certifi's when it has none) and on
    Windows certifi's: Windows installs a root only when its own TLS asks for it, so a fresh one lacks GitHub's."""
    ctx = ssl.create_default_context()
    if sys.platform.startswith("linux"):
        for f in ca_files:
            if os.path.isfile(f):
                ctx.load_verify_locations(cafile=f)
                return ctx
    elif sys.platform != "win32":
        return ctx
    try:   # the bundle packed with the launcher (fixed at build time), added to the system's
        import certifi
        ctx.load_verify_locations(cafile=certifi.where())
    except (ImportError, OSError):
        pass
    return ctx


def download(url: str, sha256: str, dest: Path, progress: Callable[[float], None] = lambda f: None,
             cancelled: Callable[[], bool] = lambda: False) -> None:
    """Fetch `url` into `dest` (atomic), refusing a file whose sha256 differs from the pinned one."""
    if dest.exists() and sha256_file(dest) == sha256:
        progress(1.0)
        return
    dest.parent.mkdir(parents=True, exist_ok=True)
    part = dest.with_suffix(dest.suffix + ".part")
    req = urllib.request.Request(url, headers={"User-Agent": "EmotionalSense-Metro-launcher"})
    try:
        with urllib.request.urlopen(req, timeout=60, context=ssl_context()) as r, open(part, "wb") as out:
            total = int(r.headers.get("Content-Length") or 0)
            got = 0
            while True:
                blk = r.read(1 << 18)
                if not blk:
                    break
                out.write(blk)
                got += len(blk)
                if total:
                    progress(got / total)
                if cancelled():
                    raise Cancelled("cancelled")
    except (OSError, ValueError) as e:
        part.unlink(missing_ok=True)
        raise TexPackError(f"{url}: {e}")
    except Cancelled:
        part.unlink(missing_ok=True)
        raise
    if sha256_file(part) != sha256:
        part.unlink(missing_ok=True)
        raise TexPackError(f"{url}: the file does not match the pinned sha256")
    os.replace(part, dest)


def unpack(zip_path: Path, dest: Path) -> None:
    """Extract, refusing any member that would land outside `dest`."""
    root = dest.resolve()
    with zipfile.ZipFile(zip_path) as z:
        for m in z.infolist():
            target = (dest / m.filename).resolve()
            if root != target and root not in target.parents:
                raise TexPackError(f"{zip_path.name}: unsafe path {m.filename}")
        z.extractall(dest)


def ensure_tools(data: Path, progress: Callable[[float], None] = lambda f: None,
                 cancelled: Callable[[], bool] = lambda: False,
                 log: Callable[[str], None] = lambda s: None, model: str = "dat2") -> Dict[str, Path]:
    """-> {'realesrgan': exe path}, downloading what is missing (nothing for dat2)."""
    key = platform_key()
    if not key:
        raise TexPackError("unsupported platform")
    tools = tools_for(key, model)
    base = data / "tools"
    out: Dict[str, Path] = {}
    for i, t in enumerate(tools):
        exe, models = base / t.exe, base / t.models
        if not (exe.exists() and models.exists()):
            log(f"downloading {t.name}")
            z = base / "dl" / Path(t.url).name
            download(t.url, t.sha256, z, lambda f, i=i: progress((i + f * 0.9) / len(tools)), cancelled)
            unpack(z, base / t.dest if t.dest else base)
            z.unlink(missing_ok=True)
        if not sys.platform.startswith("win"):
            exe.chmod(0o755)
        if not (exe.exists() and models.exists()):
            raise TexPackError(f"{t.name}: unexpected archive layout")
        out[t.name] = exe
        progress((i + 1) / len(tools))
    return out


def ort_dir(data: Path) -> Path:
    variant = ort_variant()
    return Path(data) / "tools" / "ort" / (variant + "-" + ort_wheel(variant)[1][:8])


def dat2_weights(data: Path) -> Path:
    return Path(data) / "tools" / "models" / "4xTextureDAT2_otf_fp32_opset17.onnx"


def ensure_ort(data: Path, progress: Callable[[float], None] = lambda f: None,
               cancelled: Callable[[], bool] = lambda: False,
               log: Callable[[str], None] = lambda s: None):
    """Import onnxruntime: from METRO_ORT_PATH (the player's own, e.g. a venv's site-packages), else from the
    pinned wheel unpacked into <data>/tools/ort/<variant>. -> the module."""
    own = os.environ.get("METRO_ORT_PATH")
    if own:
        sys.path.insert(0, own)
    else:
        variant = ort_variant()
        url, sha, _mb = ort_wheel(variant)
        dest = ort_dir(data)
        if not (dest / "onnxruntime").is_dir():
            log(f"downloading ONNX Runtime ({variant})")
            z = data / "tools" / "dl" / Path(url).name
            download(url, sha, z, progress, cancelled)
            shutil.rmtree(dest, ignore_errors=True)
            unpack(z, dest)
            z.unlink(missing_ok=True)
        sys.path.insert(0, str(dest))
    import onnxruntime
    return onnxruntime


def ensure_model(data: Path, progress: Callable[[float], None] = lambda f: None,
                 cancelled: Callable[[], bool] = lambda: False) -> Path:
    dest = dat2_weights(data)
    download(MODEL_URL, MODEL_SHA256, dest, progress, cancelled)
    return dest


# -- dump ---------------------------------------------------------------------------------------

