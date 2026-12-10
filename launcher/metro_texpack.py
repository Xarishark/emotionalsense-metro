"""Texture pack upscaling pipeline (`texqueue/` -> `texpack/`) for EmotionalSense-Metro.

Follows the EmotionalSense-P3 recipe:
  - Supported open models (no NC restriction): `avideo4` (realesr-animevideov3, BSD-3)
    and optional `dat2` (TextureDAT2, CC BY 4.0, via custom runner).
  - Side <= 8 px: reflect-pad 8 px on all sides before upscaling, crop (8*scale) after.
  - Alpha channel: bleed RGB from visible texels into transparent ones, upscale alpha
    separately as grayscale, and recombine RGBA cleanly.
  - Resumable and cancellable: skips keys already present in `texpack/` and writes atomically.
"""

from __future__ import annotations

import json
import shutil
import subprocess
import tempfile
import threading
from pathlib import Path
from typing import Callable, Optional

TEX_MODELS = ("avideo4", "dat2")
DEFAULT_MODEL = "avideo4"
PAD_PX = 8


class TexpackError(RuntimeError):
    """Raised when upscaling fails or required tools are missing."""


def find_realesrgan(explicit: Optional[Path] = None) -> Optional[Path]:
    """Locate `realesrgan-ncnn-vulkan` executable if installed."""
    if explicit is not None:
        p = Path(explicit)
        return p if p.is_file() else None
    found = shutil.which("realesrgan-ncnn-vulkan")
    return Path(found) if found else None


def bleed_rgb(img) -> object:
    """Propagate RGB from visible pixels (a > 0) into fully transparent pixels (a == 0)."""
    from PIL import Image

    rgba = img.convert("RGBA")
    w, h = rgba.size
    px = rgba.load()
    # Fast check: if no transparent pixels or no opaque pixels, return as-is.
    has_zero = False
    has_vis = False
    for y in range(h):
        for x in range(w):
            if px[x, y][3] == 0:
                has_zero = True
            else:
                has_vis = True
            if has_zero and has_vis:
                break
        if has_zero and has_vis:
            break
    if not (has_zero and has_vis):
        return rgba

    cur = [[px[x, y] for x in range(w)] for y in range(h)]
    # Bounded multi-pass 3x3 dilation over transparent texels (sufficient for sprites/atlases).
    for _ in range(max(w, h)):
        changed = False
        nxt = [row[:] for row in cur]
        for y in range(h):
            for x in range(w):
                if cur[y][x][3] != 0:
                    continue
                sr = sg = sb = cnt = 0
                for dy in (-1, 0, 1):
                    ny = y + dy
                    if not (0 <= ny < h):
                        continue
                    for dx in (-1, 0, 1):
                        nx = x + dx
                        if not (0 <= nx < w) or (dx == 0 and dy == 0):
                            continue
                        r, g, b, a = cur[ny][nx]
                        if a > 0:
                            sr += r
                            sg += g
                            sb += b
                            cnt += 1
                if cnt > 0:
                    nxt[y][x] = (sr // cnt, sg // cnt, sb // cnt, 0)
                    changed = True
        cur = nxt
        if not changed:
            break

    out = Image.new("RGBA", (w, h))
    opx = out.load()
    for y in range(h):
        for x in range(w):
            r, g, b, a = cur[y][x]
            opx[x, y] = (r, g, b, px[x, y][3])
    return out


def reflect_pad(img, pad: int = PAD_PX):
    """Reflect-pad an image by `pad` pixels on all 4 sides (handles <= 8 px textures)."""
    from PIL import Image

    w, h = img.size
    out = Image.new(img.mode, (w + 2 * pad, h + 2 * pad))
    px = img.load()
    opx = out.load()

    def reflect_idx(i: int, n: int) -> int:
        if n <= 1:
            return 0
        while i < 0 or i >= n:
            if i < 0:
                i = -i
            if i >= n:
                i = 2 * n - 2 - i
        return i

    for y in range(h + 2 * pad):
        sy = reflect_idx(y - pad, h)
        for x in range(w + 2 * pad):
            sx = reflect_idx(x - pad, w)
            opx[x, y] = px[sx, sy]
    return out


def prepare_for_upscale(img, pad_threshold: int = PAD_PX) -> tuple[object, Optional[object], int]:
    """Return (rgb_img, alpha_img_or_None, pad_used) ready for the upscaler."""
    rgba = bleed_rgb(img)
    w, h = rgba.size
    pad = PAD_PX if (w <= pad_threshold or h <= pad_threshold) else 0
    if pad:
        rgba = reflect_pad(rgba, pad)
    r, g, b, a = rgba.split()
    from PIL import Image

    rgb = Image.merge("RGB", (r, g, b))
    alpha_min, alpha_max = a.getextrema()
    alpha_rgb = Image.merge("RGB", (a, a, a)) if alpha_min < 255 else None
    return rgb, alpha_rgb, pad


def finish_upscale(rgb_up, alpha_up, orig_w: int, orig_h: int, scale: int, pad: int):
    """Crop padding if applied and recombine RGB + Alpha into RGBA."""
    from PIL import Image

    if pad:
        box = (pad * scale, pad * scale, (pad + orig_w) * scale, (pad + orig_h) * scale)
        rgb_up = rgb_up.crop(box)
        if alpha_up is not None:
            alpha_up = alpha_up.crop(box)
    rgb_up = rgb_up.convert("RGB")
    if alpha_up is None:
        return rgb_up.convert("RGBA")
    a_band = alpha_up.convert("L")
    r, g, b = rgb_up.split()
    return Image.merge("RGBA", (r, g, b, a_band))


def _run_upscaler(
    exe: Path,
    src_png: Path,
    dst_png: Path,
    model: str,
    scale: int,
) -> None:
    if model == "avideo4":
        cmd = [str(exe), "-i", str(src_png), "-o", str(dst_png), "-n", "realesr-animevideov3", "-s", str(scale)]
    elif model == "dat2":
        cmd = [str(exe), "-i", str(src_png), "-o", str(dst_png), "-n", "TextureDAT2", "-s", str(scale)]
    else:
        raise TexpackError(f"unsupported model: {model}")
    proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if proc.returncode != 0 or not dst_png.is_file():
        raise TexpackError(f"{exe.name} failed (rc={proc.returncode}): {proc.stderr.strip()}")


def upscale_lanczos_pil(src_png: Path, dst_png: Path, scale: int = 4) -> tuple[int, int]:
    """Pure-Pillow Lanczos fallback for test packs when realesrgan-ncnn-vulkan is absent."""
    from PIL import Image

    im = Image.open(src_png).convert("RGBA")
    orig_w, orig_h = im.size
    rgb, alpha_rgb, pad = prepare_for_upscale(im)
    rw, rh = rgb.size
    rgb_up = rgb.resize((rw * scale, rh * scale), Image.Resampling.LANCZOS)
    alpha_up = alpha_rgb.resize((rw * scale, rh * scale), Image.Resampling.LANCZOS) if alpha_rgb is not None else None
    out = finish_upscale(rgb_up, alpha_up, orig_w, orig_h, scale, pad)
    dst_png.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst_png.with_suffix(".tmp.png")
    out.save(tmp)
    tmp.replace(dst_png)
    return out.size


def process_queue(
    queue_dir: Path,
    pack_dir: Path,
    model: str = DEFAULT_MODEL,
    scale: int = 4,
    realesrgan_bin: Optional[Path] = None,
    cancel: Optional[threading.Event] = None,
    progress_cb: Optional[Callable[[int, int, str], None]] = None,
) -> dict:
    """Process pending PNGs in `queue_dir` into `pack_dir` (resumable & cancellable)."""
    if model not in TEX_MODELS:
        raise TexpackError(f"unknown model '{model}' (expected one of {TEX_MODELS})")
    exe = find_realesrgan(realesrgan_bin)
    if exe is None:
        raise TexpackError("realesrgan-ncnn-vulkan not found in PATH")

    from PIL import Image

    queue_dir = Path(queue_dir)
    pack_dir = Path(pack_dir)
    pack_dir.mkdir(parents=True, exist_ok=True)

    manifest_path = pack_dir / "manifest.json"
    prev_model = None
    if manifest_path.is_file():
        try:
            prev_model = json.loads(manifest_path.read_text(encoding="utf-8")).get("model")
        except (OSError, ValueError):
            pass
    if prev_model and prev_model != model:
        for old in pack_dir.glob("*.png"):
            old.unlink()
    manifest_path.write_text(json.dumps({"model": model, "scale": scale}, indent=2) + "\n", encoding="utf-8")

    pending = sorted(p for p in queue_dir.glob("*.png") if not (pack_dir / p.name).is_file())
    total = len(pending)
    done = 0

    with tempfile.TemporaryDirectory() as td:
        tdir = Path(td)
        for src in pending:
            if cancel is not None and cancel.is_set():
                return {"done": done, "total": total, "cancelled": True}

            im = Image.open(src).convert("RGBA")
            orig_w, orig_h = im.size
            rgb, alpha_rgb, pad = prepare_for_upscale(im)

            in_rgb = tdir / "in_rgb.png"
            out_rgb = tdir / "out_rgb.png"
            rgb.save(in_rgb)
            if out_rgb.exists():
                out_rgb.unlink()
            _run_upscaler(exe, in_rgb, out_rgb, model, scale)
            rgb_up = Image.open(out_rgb).convert("RGB")

            alpha_up = None
            if alpha_rgb is not None:
                in_a = tdir / "in_a.png"
                out_a = tdir / "out_a.png"
                alpha_rgb.save(in_a)
                if out_a.exists():
                    out_a.unlink()
                _run_upscaler(exe, in_a, out_a, model, scale)
                alpha_up = Image.open(out_a).convert("RGB")

            final = finish_upscale(rgb_up, alpha_up, orig_w, orig_h, scale, pad)
            dst = pack_dir / src.name
            tmp = dst.with_suffix(".tmp.png")
            final.save(tmp)
            tmp.replace(dst)

            done += 1
            if progress_cb is not None:
                progress_cb(done, total, src.name)

    return {"done": done, "total": total, "cancelled": False}
