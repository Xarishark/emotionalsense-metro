"""The launcher's two looks, drawn from scratch with Pillow.

* **light**, in the language of the Clazziquai Edition: airy pastel stage, soft bokeh discs, halftone dots,
  rounded pills on a pearl-white stage, polished gold header and selection pill;
* **dark**, in the language of the Black Square: black stage, thin tilted square outlines, a ruby glow,
  silver type, hard diagonal cuts, a ruby selection bar.

Nothing here is taken from the games or the discs (no image, logo, font outline or colour table): only palettes and
shapes written as numbers below, and the open fonts already in `third_party/` (Lato, Noto Sans CJK, SIL OFL).
The heavy images are made once by `assets/build_assets.py` (PNG, git-ignored) and, when missing, rendered at start-up.
Also here: detection of the system theme (Windows registry, Linux portal, gsettings, GTK_THEME).
"""

from __future__ import annotations

import math
import os
import random
import subprocess
import sys
from pathlib import Path
from typing import Callable, Mapping, Optional, Tuple

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

import metro_env

W, H = 960, 540
THEME_VALUES = ("system", "light", "dark")
Color = Tuple[int, int, int]


class Theme:
    def __init__(self, name: str, **kw):
        self.name = name
        self.__dict__.update(kw)


LIGHT = Theme(
    "light",
    text=(22, 20, 16), dim=(118, 112, 100), on_band=(20, 16, 6), accent=(190, 144, 12), accent2=(150, 110, 8),
    ok=(16, 150, 110), err=(214, 52, 80), bar_bg=(222, 220, 214), bar_a=(250, 214, 80), bar_b=(176, 128, 10),
    chip=(255, 255, 255), chip_edge=(206, 188, 128), shadow=False, slant=0.0, title_a=(22, 20, 16), title_b=(196, 148, 10),
)
DARK = Theme(
    "dark",
    text=(226, 228, 234), dim=(124, 126, 134), on_band=(255, 255, 255), accent=(236, 24, 92), accent2=(255, 112, 156),
    ok=(120, 230, 130), err=(255, 96, 96), bar_bg=(28, 22, 24), bar_a=(226, 20, 86), bar_b=(255, 92, 146),
    chip=(18, 18, 22), chip_edge=(96, 96, 106), shadow=True, slant=0.12, title_a=(214, 216, 224), title_b=(236, 24, 92),
)
GOLD = [(0, (140, 100, 6, 255)), (0.3, (236, 190, 36, 255)), (0.48, (255, 246, 196, 255)), (0.62, (230, 184, 28, 255)), (1, (124, 88, 4, 255))]
THEMES = {"light": LIGHT, "dark": DARK}


def theme_named(name: str) -> Theme:
    return THEMES.get(name, LIGHT)


# ---------------------------------------------------------------------------
# which theme: system detection
# ---------------------------------------------------------------------------

def _run(cmd: list) -> str:
    try:
        return subprocess.run(cmd, capture_output=True, text=True, timeout=3, env=metro_env.child_env()).stdout
    except (OSError, subprocess.SubprocessError):
        return ""


def detect_system_theme(platform: str = sys.platform, env: Optional[Mapping[str, str]] = None,
                        reg: Optional[Callable[[], Optional[int]]] = None,
                        run: Callable[[list], str] = _run) -> str:
    """"light" or "dark" from the system. Windows: AppsUseLightTheme in the registry. Linux: the freedesktop portal
    (`color-scheme`: 1 dark, 2 light, 0 no preference), then `gsettings`, then GTK_THEME; light when nothing answers.
    `reg`, `run` and `env` exist so a test can simulate each case."""
    env = os.environ if env is None else env
    if platform.startswith("win"):
        v = (reg or _win_apps_light)()
        return "dark" if v == 0 else "light"
    out = run(["gdbus", "call", "--session", "--dest", "org.freedesktop.portal.Desktop",
               "--object-path", "/org/freedesktop/portal/desktop", "--method", "org.freedesktop.portal.Settings.Read",
               "org.freedesktop.appearance", "color-scheme"])
    if "uint32 1" in out:
        return "dark"
    if "uint32 2" in out:
        return "light"
    out = run(["gsettings", "get", "org.gnome.desktop.interface", "color-scheme"])
    if "prefer-dark" in out:
        return "dark"
    if "prefer-light" in out or "default" in out:
        return "light"
    gtk = env.get("GTK_THEME", "").lower()
    if gtk:
        return "dark" if "dark" in gtk else "light"
    return "light"


def _win_apps_light() -> Optional[int]:
    try:
        import winreg  # type: ignore[import-not-found]
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER,
                            r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize") as k:
            return int(winreg.QueryValueEx(k, "AppsUseLightTheme")[0])
    except (OSError, ImportError, ValueError):
        return None


def resolve_theme(choice: str, **kw) -> Theme:
    """`choice` is "system", "light" or "dark" (launcher.json `theme`)."""
    if choice not in ("light", "dark"):
        choice = detect_system_theme(**kw)
    return THEMES[choice]


def next_theme(choice: str, shown: str) -> str:
    """The button: swap what is shown (so "system" becomes the opposite of the system's theme)."""
    return "dark" if shown == "light" else "light"


# ---------------------------------------------------------------------------
# drawing
# ---------------------------------------------------------------------------

def assets_dir() -> Path:
    here = Path(__file__).resolve().parent
    if getattr(sys, "frozen", False):
        base = Path(getattr(sys, "_MEIPASS", here))
        if (base / "assets").exists():
            return base / "assets"
    return here / "assets"


def fonts_dir() -> Path:
    here = Path(__file__).resolve().parent
    for cand in (here.parent / "third_party", here / "third_party"):
        if (cand / "lato").is_dir():
            return cand
    return here.parent / "third_party"


def vgradient(w: int, h: int, stops) -> Image.Image:
    """stops: [(pos 0..1, (r,g,b[,a])), ...] top to bottom, drawn as one column and stretched."""
    col = []
    for y in range(h):
        t = y / max(1, h - 1)
        c = tuple(stops[-1][1])
        for i in range(len(stops) - 1):
            p0, c0 = stops[i]
            p1, c1 = stops[i + 1]
            if p0 <= t <= p1:
                u = 0 if p1 == p0 else (t - p0) / (p1 - p0)
                c0 = tuple(c0) + (255,) * (4 - len(c0))
                c1 = tuple(c1) + (255,) * (4 - len(c1))
                c = tuple(int(c0[k] + (c1[k] - c0[k]) * u) for k in range(4))
                break
        col.append(tuple(c) + (255,) * (4 - len(c)))
    column = Image.new("RGBA", (1, max(1, h)))
    column.putdata(col)
    return column.resize((w, h), Image.Resampling.NEAREST) if w != 1 else column


def hgradient(w: int, h: int, stops) -> Image.Image:
    return vgradient(h, w, stops).transpose(Image.Transpose.ROTATE_90).transpose(Image.Transpose.FLIP_TOP_BOTTOM)


def _disc(layer: Image.Image, cx: float, cy: float, r: float, col, blur: float = 0.0) -> None:
    tile = Image.new("RGBA", layer.size, (0, 0, 0, 0))
    ImageDraw.Draw(tile).ellipse([cx - r, cy - r, cx + r, cy + r], fill=col)
    layer.alpha_composite(tile.filter(ImageFilter.GaussianBlur(blur)) if blur else tile)


def render_background(theme: Theme, w: int = W, h: int = H) -> Image.Image:
    return _bg_light(w, h) if theme.name == "light" else _bg_dark(w, h)


def _bg_light(w: int, h: int) -> Image.Image:
    img = vgradient(w, h, [(0, (236, 236, 232, 255)), (0.5, (250, 250, 248, 255)), (1, (214, 214, 210, 255))])
    _disc(img, w * 0.5, h * 0.42, 330, (255, 255, 255, 200), 120)   # pearl glow in the middle
    rnd = random.Random(26)
    bokeh = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    tints = [(255, 255, 255), (206, 206, 202), (230, 222, 196), (244, 214, 120)]
    for _ in range(16):                       # soft discs of pearl and silver light, placed by a fixed seed
        _disc(bokeh, rnd.uniform(0, w), rnd.uniform(0, h), rnd.uniform(26, 120), rnd.choice(tints) + (rnd.randint(34, 70),), 6)
    img.alpha_composite(bokeh)
    d = ImageDraw.Draw(img)
    for gy in range(0, 190, 14):              # halftone dots fading out from the top-right corner
        for gx in range(0, 330, 14):
            r = max(0.0, 4.4 - math.hypot(gx, gy) / 60)
            if r > 0.4:
                x, y = w - 20 - gx, 20 + gy
                d.ellipse([x - r, y - r, x + r, y + r], fill=(212, 174, 52, 255))
    stripes = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    sd = ImageDraw.Draw(stripes)
    for i in range(-4, 12):                   # a few long white diagonals, like a light-struck stage
        x = i * 130
        sd.polygon([(x, 0), (x + 46, 0), (x - 170, h), (x - 216, h)], fill=(255, 255, 255, 60))
    img.alpha_composite(stripes)
    return img


def _bg_dark(w: int, h: int) -> Image.Image:
    img = vgradient(w, h, [(0, (4, 2, 3, 255)), (1, (0, 0, 0, 255))])
    glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    _disc(glow, w * 0.50, h * 0.22, 230, (230, 16, 80, 96), 90)   # ruby spotlight
    _disc(glow, w * 0.86, h * 0.84, 150, (230, 16, 80, 24), 60)
    img.alpha_composite(glow)
    sq = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(sq)
    for cx, cy, half, ang, col in ((w * 0.30, h * 0.30, 190, 45, (236, 24, 92, 120)), (w * 0.30, h * 0.30, 128, 45, (255, 255, 255, 46)),
                                   (w * 0.30, h * 0.30, 70, 45, (236, 24, 92, 150)), (w * 0.82, h * 0.78, 230, 30, (255, 255, 255, 30)),
                                   (w * 0.82, h * 0.78, 150, 30, (236, 24, 92, 56)), (w * 1.02, h * 0.10, 120, 60, (255, 255, 255, 34))):
        a = math.radians(ang)
        pts = [(cx + half * math.cos(a + k * math.pi / 2), cy + half * math.sin(a + k * math.pi / 2)) for k in range(4)]
        d.polygon(pts, outline=col, width=2)
    img.alpha_composite(sq)
    grid = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    gd = ImageDraw.Draw(grid)
    for x in range(0, w, 48):
        for y in range(0, h, 48):
            gd.rectangle([x, y, x + 1, y + 1], fill=(255, 255, 255, 36))
    img.alpha_composite(grid)
    v = Image.radial_gradient("L").resize((w, h)).point(lambda p: max(0, min(255, int((p - 150) * 1.5))))
    black = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    black.putalpha(v)
    img.alpha_composite(black)
    return img


def render_header(theme: Theme, w: int = 420, h: int = 46) -> Image.Image:
    if theme.name == "light":
        base = vgradient(w, h, GOLD)
        mask = Image.new("L", (w * 4, h * 4), 0)
        ImageDraw.Draw(mask).rounded_rectangle([-h * 4, 0, w * 4, h * 4], radius=h * 2, fill=255)
        base.putalpha(mask.resize((w, h), Image.Resampling.LANCZOS))
        ImageDraw.Draw(base).line([(10, 2), (w - h // 2, 2)], fill=(255, 255, 255, 170))
        return base
    base = vgradient(w, h, [(0, (40, 40, 46, 255)), (1, (8, 8, 10, 255))])
    mask = Image.new("L", (w * 4, h * 4), 0)
    ImageDraw.Draw(mask).polygon([(0, 0), (w * 4, 0), (w * 4 - h * 3, h * 4), (0, h * 4)], fill=255)
    base.putalpha(mask.resize((w, h), Image.Resampling.LANCZOS))
    d = ImageDraw.Draw(base)
    d.line([(0, h - 2), (w - h * 3 // 4, h - 2)], fill=(236, 24, 92, 255), width=3)
    d.line([(0, 0), (w, 0)], fill=(120, 120, 128, 180))
    return base


def render_band(theme: Theme, w: int = 600, h: int = 50) -> Image.Image:
    """The selected row, with a little room under it for the shadow (the image is h + 20 tall)."""
    s = 3
    mask = Image.new("L", (w * s, h * s), 0)
    md = ImageDraw.Draw(mask)
    if theme.name == "light":
        md.rounded_rectangle([0, 0, w * s - 1, h * s - 1], radius=h * s // 2, fill=255)
        body = vgradient(w * s, h * s, GOLD)      # polished metal: dark edges, a bright streak across the middle
    else:
        cut = h * s // 2
        md.polygon([(0, 0), (w * s, 0), (w * s - cut, h * s), (0, h * s)], fill=255)
        body = hgradient(w * s, h * s, [(0, (80, 4, 26, 235)), (0.5, theme.bar_a + (255,)), (1, theme.bar_b + (255,))])
    mask = mask.resize((w, h), Image.Resampling.LANCZOS)
    body = body.resize((w, h), Image.Resampling.LANCZOS)
    body.putalpha(ImageChops.multiply(body.getchannel("A"), mask))
    gloss = vgradient(w, h, [(0, (255, 255, 255, 90)), (0.5, (255, 255, 255, 0)), (1, (0, 0, 0, 40))])
    gloss.putalpha(ImageChops.multiply(gloss.getchannel("A"), mask))
    body.alpha_composite(gloss)
    out = Image.new("RGBA", (w, h + 20), (0, 0, 0, 0))
    sh = Image.new("RGBA", (w, h + 20), (0, 0, 0, 0))
    shape = Image.new("L", (w, h + 20), 0)
    shape.paste(mask, (0, 8))
    sh.putalpha(shape.point(lambda v: v // 3 if theme.name == "light" else v // 2))
    out.alpha_composite(sh.filter(ImageFilter.GaussianBlur(5)), (0, 4))
    out.alpha_composite(body, (0, 10))
    return out


_panel_cache: dict = {}


def render_panel(theme: Theme, w: int, h: int) -> Image.Image:
    key = (theme.name, w, h)
    im = _panel_cache.get(key)
    if im is None:
        if len(_panel_cache) > 64:
            _panel_cache.clear()
        im = _panel_cache[key] = _render_panel(theme, w, h)
    return im


def _render_panel(theme: Theme, w: int, h: int) -> Image.Image:
    s = 3
    big = Image.new("RGBA", (w * s, h * s), (0, 0, 0, 0))
    mask = Image.new("L", big.size, 0)
    if theme.name == "light":
        ImageDraw.Draw(mask).rounded_rectangle([0, 0, w * s - 1, h * s - 1], radius=20 * s, fill=255)
        fill = vgradient(w * s, h * s, [(0, (255, 255, 255, 236)), (1, (255, 251, 240, 226))])
        fill.putalpha(ImageChops.multiply(fill.getchannel("A"), mask))
        big.alpha_composite(fill)
        ImageDraw.Draw(big).rounded_rectangle([0, 0, w * s - 1, h * s - 1], radius=20 * s, outline=(222, 198, 140, 255), width=2 * s)
        ImageDraw.Draw(big).rounded_rectangle([5 * s, 5 * s, 5 * s + 64 * s, 5 * s + 4 * s], radius=2 * s, fill=theme.accent2 + (255,))
    else:
        ImageDraw.Draw(mask).rectangle([0, 0, w * s - 1, h * s - 1], fill=255)
        fill = vgradient(w * s, h * s, [(0, (24, 24, 30, 238)), (1, (8, 8, 10, 240))])
        fill.putalpha(ImageChops.multiply(fill.getchannel("A"), mask))
        big.alpha_composite(fill)
        d = ImageDraw.Draw(big)
        d.rectangle([0, 0, w * s - 1, h * s - 1], outline=(70, 70, 80, 255), width=s)
        k = 22 * s                              # red corner brackets, top-left and bottom-right
        d.line([(0, k), (0, 0), (k, 0)], fill=theme.accent + (255,), width=4 * s)
        d.line([(w * s - 1, h * s - k), (w * s - 1, h * s - 1), (w * s - k, h * s - 1)], fill=theme.accent + (255,), width=4 * s)
    return big.resize((w, h), Image.Resampling.LANCZOS)


# ---------------------------------------------------------------------------
# type
# ---------------------------------------------------------------------------

LATIN_ONLY = "○□"   # button symbols the CJK subsets lack: drawn with the Latin face in every language
_font_cache: dict = {}
FONT_FILES = {"en": "lato/Lato-Bold.ttf", "light": "lato/Lato-Light.ttf",
              "ja": "noto/NotoSansCJKjp-Regular-sub.otf", "ko": "noto/NotoSansCJKkr-Regular-sub.otf"}


class Face:
    """Lato Bold for what is below U+2000 (Latin, digits, ASCII punctuation: the CJK subsets carry none of them), the
    language's Noto Sans CJK subset for the rest. `cjk` is None for the Latin languages."""

    def __init__(self, latin: ImageFont.FreeTypeFont, cjk: Optional[ImageFont.FreeTypeFont] = None):
        self.latin, self.cjk = latin, cjk

    def runs(self, text: str):
        cur, font = "", None
        for ch in text:
            if ch < " " or ch in "\x85\u2028\u2029":     # a line break or a control character makes the text layout fail
                ch = " "
            f = self.latin if self.cjk is None or ord(ch) < 0x2000 or ch in LATIN_ONLY else self.cjk
            if f is not font and cur:
                yield cur, font
                cur = ""
            cur, font = cur + ch, f
        if cur:
            yield cur, font

    def getlength(self, text: str) -> float:
        return sum(f.getlength(r) for r, f in self.runs(text))

    def metrics(self):
        fs = [f for f in (self.latin, self.cjk) if f]
        return max(f.getmetrics()[0] for f in fs), max(f.getmetrics()[1] for f in fs)

    def draw(self, d: ImageDraw.ImageDraw, x: float, baseline: float, text: str, fill) -> None:
        for r, f in self.runs(text):
            d.text((x, baseline), r, font=f, fill=fill, anchor="ls")
            x += f.getlength(r)


def _load(name: str, size: int) -> ImageFont.FreeTypeFont:
    key = (name, size)
    if key not in _font_cache:
        p = fonts_dir() / name
        if not p.exists():
            raise FileNotFoundError(f"{p}: font missing from third_party/")
        _font_cache[key] = ImageFont.truetype(str(p), size)
    return _font_cache[key]


def font_for(lang: str, size: int, kind: str = "ui") -> Face:
    """Latin (and the big titles): Lato Bold. Japanese and Korean body text: the Noto Sans CJK subsets."""
    cjk = FONT_FILES[lang] if kind == "ui" and lang in ("ja", "ko") else None
    return Face(_load(FONT_FILES["en"], size), _load(cjk, size) if cjk else None)


def _shear(img: Image.Image, k: float) -> Image.Image:
    w, h = img.size
    pad = int(h * k) + 2
    out = Image.new("RGBA", (w + pad, h), (0, 0, 0, 0))
    out.paste(img, (0, 0))
    return out.transform(out.size, Image.Transform.AFFINE, (1, k, -k * h, 0, 1, 0), Image.Resampling.BICUBIC)


def text_image(text: str, font: Face, fill, *, shadow: bool = True, slant: float = 0.0,
               stroke: Optional[Color] = None) -> Image.Image:
    asc, desc = font.metrics()
    w, h = int(font.getlength(text)) + 14, asc + desc + 12
    mask = Image.new("L", (w, h), 0)
    font.draw(ImageDraw.Draw(mask), 6, 6 + asc, text, 255)
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    if shadow:
        sh = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        sh.putalpha(mask.point(lambda v: v // 2))
        out.alpha_composite(sh.filter(ImageFilter.GaussianBlur(2)), (2, 3))
    if stroke:
        sc = Image.new("RGBA", (w, h), tuple(stroke) + (255,))
        sc.putalpha(mask.filter(ImageFilter.MaxFilter(5)))
        out.alpha_composite(sc)
    paint = Image.new("RGBA", (w, h), tuple(fill) + (255,))
    paint.putalpha(mask)
    out.alpha_composite(paint)
    return _shear(out, slant) if slant else out


def render_assets(theme: Theme) -> dict:
    return {"bg": render_background(theme), "header": render_header(theme), "band": render_band(theme)}
