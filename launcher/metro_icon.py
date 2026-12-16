"""The application icon, drawn from scratch with Pillow.

Two halves: the gold of the Clazziquai Edition (light) and the ruby of the
Black Square (dark), with an original "M" in the open Lato Bold font. No game
art, logo or internet image was used as a base or traced.

    python3 launcher/metro_icon.py --out DIR

writes icon-<n>.png for 16..512 px and icon.ico (16..256) into DIR.
`render(size)` is what the packaging scripts call.
"""

from __future__ import annotations

import argparse
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
SIZES = (16, 24, 32, 48, 64, 128, 256, 512)
S = 1024


def _font(size: int) -> ImageFont.FreeTypeFont:
    for p in (HERE.parent / "third_party" / "lato" / "Lato-Bold.ttf",
              HERE / "assets" / "generated" / "Lato-Bold.ttf"):
        if p.exists():
            return ImageFont.truetype(str(p), size)
    return ImageFont.load_default()


def render(size: int = 256) -> Image.Image:
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    # rounded dark stage
    d.rounded_rectangle([24, 24, S - 24, S - 24], radius=210, fill=(10, 10, 14, 255))
    # two diagonal colour fields, clipped by the stage
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([24, 24, S - 24, S - 24], radius=210, fill=255)
    colours = Image.new("RGBA", (S, S), (10, 10, 14, 255))
    cd = ImageDraw.Draw(colours)
    cd.polygon([(0, 0), (S * 0.56, 0), (S * 0.28, S), (0, S)], fill=(236, 190, 36, 255))
    cd.polygon([(S * 0.56, 0), (S, 0), (S, S), (S * 0.28, S)], fill=(236, 24, 92, 255))
    colours.putalpha(mask)
    img.alpha_composite(colours)
    d = ImageDraw.Draw(img)
    # the letter, with a soft dark shadow so it reads on both fields
    font = _font(520)
    box = d.textbbox((0, 0), "M", font=font)
    x, y = (S - (box[2] - box[0])) / 2 - box[0], (S - (box[3] - box[1])) / 2 - box[1]
    d.text((x + 14, y + 18), "M", font=font, fill=(0, 0, 0, 140))
    d.text((x, y), "M", font=font, fill=(250, 248, 240, 255))
    return img.resize((size, size), Image.Resampling.LANCZOS)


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
