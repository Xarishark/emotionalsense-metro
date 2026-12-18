"""The official EmotionalSense-Metro application icon.

Source master artwork lives at ``launcher/assets/icon.png`` (1024x1024 RGBA).

    python3 launcher/metro_icon.py --out DIR

writes icon-<n>.png for 16..512 px and icon.ico (16..256) into DIR.
`render(size)` is what the packaging scripts call.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
SIZES = (16, 24, 32, 48, 64, 128, 256, 512)


def _source_path() -> Path:
    p = HERE / "assets" / "icon.png"
    if p.exists():
        return p
    meipass = getattr(sys, "_MEIPASS", None)
    if meipass:
        frozen = Path(meipass) / "icon-256.png"
        if frozen.exists():
            return frozen
    return p


def render(size: int = 256) -> Image.Image:
    with Image.open(_source_path()) as im:
        img = im.convert("RGBA")
        if img.size != (size, size):
            img = img.resize((size, size), Image.Resampling.LANCZOS)
        return img


def write_all(out: Path, docs: Path | None = None) -> None:
    out.mkdir(parents=True, exist_ok=True)
    for n in SIZES:
        render(n).save(out / f"icon-{n}.png")
    render(256).save(out / "icon.ico", sizes=[(n, n) for n in (16, 24, 32, 48, 64, 128, 256)])
    if docs is not None:
        docs.parent.mkdir(parents=True, exist_ok=True)
        render(256).save(docs)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    write_all(a.out)
    print(f"icons in {a.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
