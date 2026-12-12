#!/usr/bin/env python3
"""Render the launcher's background, header and selection-band images for both themes.

    build_assets.py [--out DIR]

Needs only Pillow. Output (default launcher/assets/generated/, git-ignored): <theme>-bg.png, <theme>-header.png,
<theme>-band.png for light (Clazziquai look) and dark (Black Square look). Everything is drawn by metro_theme from
numbers; the fonts are the open ones already in third_party/. The launcher falls back to rendering these at start-up
when the files are missing, so this step only saves a fraction of a second (and the Android port reuses the PNGs).
"""

import argparse
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

import metro_theme  # noqa: E402


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", type=Path, default=HERE / "generated")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    for name, theme in metro_theme.THEMES.items():
        for key, img in metro_theme.render_assets(theme).items():
            img.save(a.out / f"{name}-{key}.png")
    print(f"assets in {a.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
