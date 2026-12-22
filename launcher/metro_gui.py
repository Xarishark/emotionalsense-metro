"""The launcher window: screens drawn on one Tk Canvas (PC, Linux and Windows).

Ported from the P3 launcher's design: every screen is composed as a Pillow image (metro_theme draws the two looks) and
shown on the Canvas; Tk only supplies the window, the keyboard, the timer and the file dialogs. A frame being just an
image, screenshots and tests need no display (`python3 -m launcher --shots DIR`).

Screens: SETUP (choose the disc), LOADING (prepare), PLAY, OPTIONS, TEXTURES (the AI pack).
Keyboard: arrows move / change, Enter = OK, Esc = back, Q/E or Ctrl+Tab = options tab, Tab = theme.
Gamepad (metro_pad): d-pad / stick move, the south and east buttons are OK and Back per the "confirm" option, LB/RB or
LT/RT switch the tab. Screen titles keep their English stylised names in every language; everything else is translated.
"""

from __future__ import annotations

import base64
import io
import os
import queue
import re
import subprocess
import sys
import threading
import time
from pathlib import Path
from typing import List, Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))
import metro_appupdate  # noqa: E402
import metro_config  # noqa: E402
import metro_edition  # noqa: E402
import metro_i18n  # noqa: E402
import metro_launcher  # noqa: E402
import metro_pipeline  # noqa: E402
import metro_keymap  # noqa: E402
import metro_texdl  # noqa: E402
import metro_texpack  # noqa: E402
import metro_migrate  # noqa: E402
import metro_theme as th  # noqa: E402
from metro_i18n import t  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

W, H = th.W, th.H
PAD_POLL_MS = 8


def unscale_if_too_big(user32=None) -> None:
    """Windows stretches a window of a program that is not DPI aware: keep that (readable on 4K) unless the stretched
    window would not fit the screen; then ask for real pixels. Must run before the window exists."""
    if user32 is None:
        if sys.platform != "win32":
            return
        import ctypes
        user32 = ctypes.windll.user32
    # 80: title bar and taskbar. While unaware, the screen's size comes already divided by the scale.
    if user32.GetSystemMetrics(0) < W or user32.GetSystemMetrics(1) < H + 80:
        user32.SetProcessDPIAware()
DISC_EXTS = (".iso", ".chd", ".cso", ".zso")
BROWSE_PAGE = 7            # rows the file browser shows, and jumps with left/right
STEP_KEYS = [k for k, _ in metro_pipeline.Pipeline.STEPS]
AUDIO_OFFSET_STEP = 5

# The option tabs: name, rows. Each row is a launcher.json key, or an action (texpack_build, texpack_queue, open_data).
OPTION_TABS = (
    ("video", ("renderer", "scale", "internal_scale", "fullscreen", "high_fps", "vrr")),
    ("textures", ("tex_pack", "tex_filter", "tex_model", "texpack_auto", "texpack_build", "texpack_queue")),
    ("controls", ("buttons", "confirm", "keymap")),
    ("rules", ("speed", "fever", "score", "judgment", "unlock_all", "key_match", "green_notes", "link_charts")),
    ("audio", ("audio_buf", "audio_offset", "video_offset", "calibrate_av")),
    ("general", ("edition", "language", "theme", "app_update_check", "verbose", "perf", "trace_audio", "open_data")),
)
ACTIONS = ("keymap", "texpack_build", "texpack_queue", "open_data", "calibrate_av")
CHOICES = {   # launcher.json key -> the values the left/right keys go through
    "renderer": metro_config.RENDERER_VALUES, "scale": tuple(range(0, 9)), "internal_scale": tuple(range(0, 9)),
    "fullscreen": metro_config.FULLSCREEN_VALUES, "high_fps": metro_config.HIGH_FPS_VALUES, "vrr": metro_config.VRR_VALUES,
    "tex_pack": metro_config.TEX_PACK_VALUES, "tex_filter": metro_config.TEX_FILTER_VALUES,
    "tex_model": metro_config.TEX_MODEL_VALUES, "texpack_auto": metro_config.UNLOCK_VALUES, "buttons": metro_config.BUTTONS_VALUES,
    "confirm": metro_config.CONFIRM_VALUES, "speed": metro_config.RESPECT_VALUES, "fever": metro_config.RESPECT_VALUES,
    "score": metro_config.RESPECT_VALUES, "judgment": metro_config.JUDGMENT_VALUES, "unlock_all": metro_config.UNLOCK_VALUES, **metro_config.BS_PLAY,
    "link_charts": metro_config.UNLOCK_VALUES, "app_update_check": metro_config.UNLOCK_VALUES,
    "audio_buf": metro_config.AUDIO_BUF_VALUES, "language": metro_config.LANGUAGE_VALUES,
    "theme": metro_config.THEME_VALUES, "verbose": (False, True), "perf": (False, True), "trace_audio": (False, True),
}


def handheld(env=os.environ) -> bool:
    """A Steam Deck (either mode) or Steam's controller interface: no mouse to drive the system's file dialog with."""
    if any(env.get(k) for k in ("SteamDeck", "SteamGamepadUI", "GAMESCOPE_WAYLAND_DISPLAY")):
        return True
    try:
        return Path("/sys/class/dmi/id/product_name").read_text().strip() in ("Jupiter", "Galileo")   # Deck LCD, OLED
    except OSError:
        return False


def _folder(d: Path) -> tuple:
    """(folders, disc images) in `d`, hidden names out, each by name. Raises OSError."""
    dirs, discs = [], []
    with os.scandir(d) as it:
        for e in it:
            if e.name.startswith("."):
                continue
            try:
                if e.is_dir():
                    dirs.append(Path(e.path))
                elif e.name.lower().endswith(DISC_EXTS):
                    discs.append(Path(e.path))
            except OSError:
                pass
    by_name = lambda p: p.name.lower()  # noqa: E731
    return sorted(dirs, key=by_name), sorted(discs, key=by_name)


def places() -> list:
    """(label, folder) where a disc image is likely to be: home, downloads, beside the program, cards and drives."""
    home = Path.home()
    out = [(t("browse.home"), home), (t("browse.downloads"), home / "Downloads"), (t("browse.program"), metro_config.app_dir())]
    if sys.platform.startswith("win"):
        out += [(f"{c}:", Path(f"{c}:\\")) for c in "CDEFGHIJKLMNOPQRSTUVWXYZ"]
    else:
        for base in (Path("/run/media"), Path("/media")):
            try:        # a card is either right here or under the user's name
                for d in _folder(base)[0]:
                    out += [(s.name, s) for s in ([d] if os.path.ismount(d) else _folder(d)[0])]
            except OSError:
                pass
        out.append(("/", Path("/")))
    return [(n, p) for n, p in out if os.path.isdir(p)]


def clip_name(s: str, size: int, width: int) -> str:
    """A file name that fits: the middle goes, so the region and the extension at the end stay."""
    f = th.font_for(metro_i18n.language(), size)
    if f.getlength(s) <= width:
        return s
    head, tail = s[:-18], s[-18:]
    while head and f.getlength(head + "..." + tail) > width:
        head = head[:-1]
    return head + "..." + tail


def short_path(p: Path, width_px: int, ui: "Optional[Ui]" = None, size: int = 19) -> str:
    """A path that fits `width_px`: the home folder becomes ~ (Linux), and when it is still too long the middle is
    replaced by an ellipsis, keeping the beginning and the last two folders."""
    s = str(p)
    home = str(Path.home())
    if not sys.platform.startswith("win") and s.startswith(home):
        s = "~" + s[len(home):]
    f = th.font_for(metro_i18n.language(), size) if ui is not None else None
    fits = (lambda x: f.getlength(x) <= width_px) if f else (lambda x: len(x) * size * 0.55 <= width_px)  # noqa: E731
    if fits(s):
        return s
    parts = s.replace("\\", "/").split("/")
    sep = "\\" if "\\" in s else "/"
    tail = sep.join(parts[-2:])
    for n in range(len(parts) - 3, 0, -1):
        cand = sep.join(parts[:n]) + sep + "..." + sep + tail
        if fits(cand):
            return cand
    return (parts[0] or sep) + sep + "..." + sep + tail


def open_folder(p: Path) -> None:
    """Show a folder in the system file manager."""
    p.mkdir(parents=True, exist_ok=True)
    if sys.platform.startswith("win"):
        os.startfile(str(p))                                   # type: ignore[attr-defined]
    elif sys.platform == "darwin":
        subprocess.Popen(["open", str(p)])
    else:
        import metro_env
        subprocess.Popen(["xdg-open", str(p)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                         env=metro_env.child_env())


class Ui:
    """State and drawing, no Tk."""

    def __init__(self, data: Path, jobs: int = 4, system_theme: Optional[str] = None):
        self.data, self.jobs = Path(data), jobs
        self.cfg = metro_config.load_ready(self.data)
        metro_i18n.set_language(self.cfg["language"])
        self.system_theme = system_theme            # a test or a shot may fix what "system" means
        self.theme = self._resolve_theme()
        self.screen = "play" if self.game_ready() else "setup"
        self.loading_note = "prepare.first_run"
        self.sel = {"setup": 0, "play": 0, "options": 0, "loading": 0, "texpack": 0, "calib_prompt": 0, "browse": 0, "keymap": 0}
        self.km_capture = False                     # keymap screen: the next key pressed is the answer
        self.tab = 0
        self.iso: Optional[Path] = None
        self.iso_edition = metro_edition.DEFAULT    # the edition of the chosen disc (set_iso)
        self.iso_status = ("", "")                  # (kind ok|err|"", text)
        self.model_was = None                       # the texture model when the options were opened
        self.pad_kind = "xbox"                      # the controller in use (the window keeps it up to date)
        self.setup_back = False                     # the setup screen was opened from PLAY: back returns there
        self.browse_dir: Optional[Path] = None      # the file browser's folder (None: the places), kept for the next disc
        self.browse_rows: list = []                 # (label, path)
        self.browse_stack: list = []                # the folders "back" returns through
        self.message = ""
        self.progress = 0.0
        self.step = ""
        self.last_log = ""
        self.running: Optional[subprocess.Popen] = None
        self.auto = None                            # the background texture upscaler beside the running game (metro_texpack.AutoUpscaler)
        self.asset_cache: dict = {}
        self.text_cache: dict = {}
        self.prev_img: Optional[Image.Image] = None
        self.trans_t0 = 0.0
        self.dirty = True
        self.cancel_flag = False
        self.tp_offer, self.tp_edition = False, None    # the offer made right after a preparation, and its edition
        self.tp_state = "confirm"                   # texpack screen: confirm, working, done, failed
        self.tp_text = ""
        self.tp_mode = "build"                      # "build": the whole pack; "queue": only what the game queued

    # -- theme and assets -----------------------------------------------------

    def _resolve_theme(self) -> th.Theme:
        if self.cfg["theme"] == "system" and self.system_theme:
            return th.THEMES[self.system_theme]
        return th.resolve_theme(self.cfg["theme"])

    def assets(self) -> dict:
        n = self.theme.name
        if n not in self.asset_cache:
            g = th.assets_dir() / "generated"
            try:
                self.asset_cache[n] = {k: Image.open(g / f"{n}-{k}.png").convert("RGBA") for k in ("bg", "header", "band")}
            except OSError:
                self.asset_cache[n] = th.render_assets(self.theme)
        return self.asset_cache[n]

    def set_theme_choice(self, choice: str) -> None:
        self.cfg["theme"] = choice
        self.theme = self._resolve_theme()
        self.save()

    def toggle_theme(self) -> None:
        """The theme button: the opposite of the one on screen, kept as an explicit choice."""
        self.set_theme_choice(th.next_theme(self.cfg["theme"], self.theme.name))

    def save(self) -> None:
        self.cfg = metro_config.validate_config(self.cfg)
        try:
            metro_config.save_config(self.data, self.cfg)
        except OSError:
            pass

    def text(self, s: str, size: int, color=None, kind: str = "ui", **kw) -> Image.Image:
        color = tuple(color or self.theme.text)
        lang = metro_i18n.language()
        key = (s, size, color, kind, lang, self.theme.name, tuple(sorted(kw.items())))
        im = self.text_cache.get(key)
        if im is None:
            kw.setdefault("shadow", self.theme.shadow)
            if "slant" not in kw:
                kw["slant"] = 0.16 if kind == "ui" and lang in ("ja", "ko") and self.theme.slant else self.theme.slant if kind == "title" else 0.0
            im = self.text_cache[key] = th.text_image(s, th.font_for(lang, size, kind), color, **kw)
        return im

    def wrap(self, s: str, size: int, width: int) -> List[str]:
        f = th.font_for(metro_i18n.language(), size)
        lines, cur = [], ""
        cjk = metro_i18n.language() in ("ja", "ko")
        # CJK text breaks anywhere, but a Latin word or a number stays whole
        tokens = re.findall(r"[A-Za-z0-9_.,:;%/+\-()\[\]]+|.", s) if cjk else s.split(" ")
        for tok in tokens:
            trial = cur + ("" if cjk else " " if cur else "") + tok
            if f.getlength(trial) <= width or not cur or (cjk and tok in "）)、。，．：；！？」』"):   # no line starts with a closing mark
                cur = trial
            else:
                lines.append(cur)
                cur = tok
        if cur:
            lines.append(cur)
        return lines

    # -- drawing --------------------------------------------------------------

    def _title(self, img, header: str, chrome: str, accent: str, accent_col=None):
        a = self.assets()
        img.alpha_composite(a["header"], (0, 26))
        img.alpha_composite(self.text(header, 24, self.theme.on_band, kind="title", slant=0.0, shadow=False), (22, 30))
        c = self.text(chrome, 58, self.theme.title_a, kind="title")
        img.alpha_composite(c, (50, 80))
        img.alpha_composite(self.text(accent, 58, accent_col or self.theme.title_b, kind="title",
                                      stroke=(0, 0, 0) if self.theme.name == "dark" else None), (50 + c.width - 14, 80))

    def _panel(self, img, x, y, w, h, lines, size=19):
        img.alpha_composite(th.render_panel(self.theme, w, h), (x, y))
        yy = y + 12
        for ln, col in lines:
            img.alpha_composite(self.text(ln, size, col), (x + 20, yy))
            yy += size + 9

    def pad_style(self) -> str:
        """The family whose button symbols to show: the option, or the controller in use."""
        v = self.cfg.get("buttons", "auto")
        if v != "auto":
            return v
        return "steamdeck" if self.pad_kind == "xbox" and os.environ.get("SteamDeck") else self.pad_kind

    def confirm_cross(self) -> bool:
        mode = self.cfg.get("confirm")
        return mode == "cross" or (mode != "circle" and self.pad_style() != "nintendo")

    def _footer(self, img, back=True, ok=True, move=True):
        d = ImageDraw.Draw(img)
        x, y = 56, H - 40
        col = tuple(self.theme.text)
        label = lambda s: self.text(s, 17, col)  # noqa: E731

        style = self.pad_style()
        nintendo = style == "nintendo"

        def letter(x, s):       # a face button with its letter
            d.ellipse([x, y, x + 20, y + 20], outline=col, width=2)
            im = self.text(s, 13, col, shadow=False)
            l, top, r, b = im.getchannel("A").getbbox()     # centre the letter's ink, not the font's line box
            im = im.crop((l, top, r, b))
            img.alpha_composite(im, (x + round((21 - im.width) / 2), y + round((21 - im.height) / 2)))

        def glyph(x, action):
            south = (action == "ok") == self.confirm_cross()
            if style not in ("playstation", "keyboard"):    # the letters on the pad
                letter(x, ("B" if nintendo else "A") if south else ("A" if nintendo else "B"))
            elif not south:
                d.ellipse([x, y, x + 20, y + 20], outline=col, width=3)
            else:
                d.line([x + 2, y + 2, x + 18, y + 18], fill=col, width=3)
                d.line([x + 18, y + 2, x + 2, y + 18], fill=col, width=3)
        for show, action, name, key in ((ok, "ok", "nav.ok", "Enter"), (back, "back", "nav.back", "Esc")):
            if show:
                glyph(x, action)
                im = label(t(name) + "  " + key)
                img.alpha_composite(im, (x + 28, y - 3))
                x += 28 + im.width + 26
        if move:
            for pts in ([(x + 10, y), (x + 1, y + 9), (x + 19, y + 9)], [(x + 10, y + 20), (x + 1, y + 11), (x + 19, y + 11)]):
                d.polygon(pts, fill=col)
            im = label(t("nav.move"))
            img.alpha_composite(im, (x + 28, y - 3))
            x += 28 + im.width + 26
        im = label(t("nav.theme"))
        img.alpha_composite(im, (x, y - 3))
        x += im.width + 8
        if style == "playstation":          # the top button: triangle
            d.polygon([(x + 10, y + 1), (x + 1, y + 18), (x + 19, y + 18)], outline=col, width=2)
        else:
            letter(x, "X" if nintendo else "Y")
        img.alpha_composite(label("Tab"), (x + 28, y - 3))

    def item_window(self, n, sel, y0, step):
        """(first row, rows drawn): the rows end above the footer; more than fit scroll with the selection."""
        vis = max(1, min(n, (H - 94 - y0) // step + 1))
        return min(max(sel - vis + 1, 0), n - vis), vis

    def _items(self, img, items, sel, y0=268, step=58, x=56, size=30):
        a = self.assets()
        first, vis = self.item_window(len(items), sel, y0, step)
        for j, (label, enabled) in enumerate(items[first:first + vis]):
            i, y = first + j, y0 + j * step
            if i == sel:
                img.alpha_composite(a["band"], (x - 24, y - 16))
                col = self.theme.on_band if enabled else (200, 210, 220)
            else:
                col = self.theme.text if enabled else self.theme.dim
            img.alpha_composite(self.text(label, size, col), (x + 8, y - 2))

    def compose(self) -> Image.Image:
        img = self.assets()["bg"].copy()
        getattr(self, "draw_" + self.screen)(img)
        im = self.text(t("main.version", version=metro_pipeline.VERSION), 14, self.theme.dim)
        img.alpha_composite(im, (W - 24 - im.width, H - 34))
        return img

    def game_exe(self) -> Path:
        return metro_config.game_binary(self.data, self.cfg["edition"])

    def game_ready(self) -> bool:
        """The default edition is built (it always is when any is: `load_ready` settles it)."""
        return self.game_exe().is_file()

    def ready_editions(self) -> list:
        return metro_config.ready_editions(self.data)

    def set_edition(self, d: int) -> None:
        """Move the default edition one step through the ready ones (two or more of them) and save it."""
        ready = self.ready_editions()
        if len(ready) > 1:
            cur = ready.index(self.cfg["edition"]) if self.cfg["edition"] in ready else 0
            self.cfg["edition"] = ready[(cur + d) % len(ready)]
            self.save()

    def unavailable(self, key: str) -> bool:
        return key in metro_edition.unavailable(self.cfg["edition"])

    def draw_setup(self, img):
        th_ = self.theme
        self._title(img, "SETUP", "GAME ", "DISC")
        kind, status = self.iso_status
        lines = [(ln, th_.text) for ln in self.wrap(t("welcome.body"), 19, 800)]
        lines.append((t("welcome.data", path=short_path(self.data, 640, self)), th_.dim))
        if self.game_ready():
            lines.append((t("welcome.have_game", names=", ".join(metro_edition.short_name(k) for k in self.ready_editions())), th_.ok))
        for ln in self.wrap(status or t("welcome.no_iso"), 19, 800)[:2]:
            lines.append((ln, th_.ok if kind == "ok" else th_.err if kind == "err" else th_.dim))
        self._panel(img, 56, 168, 848, 24 + len(lines) * 28, lines)
        items = [(t("welcome.browse"), True), (t("welcome.continue"), kind == "ok")]
        self._items(img, items, self.sel["setup"], y0=168 + 24 + len(lines) * 28 + 36, step=50)
        if self.notice():
            img.alpha_composite(self.text(self.notice(), 17, th_.err), (56, H - 78))
        self._footer(img, back=self.setup_back)

    def draw_browse(self, img):
        th_ = self.theme
        self._title(img, "SETUP", "GAME ", "DISC")
        where = short_path(self.browse_dir, 800, self) if self.browse_dir else t("browse.places")
        self._panel(img, 56, 168, 848, 52, [(where, th_.dim)])
        if not self.browse_rows:
            img.alpha_composite(self.text(t("browse.empty"), 22, th_.dim), (64, 246))
        self._items(img, [(clip_name(n, 22, 820), True) for n, _ in self.browse_rows], self.sel["browse"], y0=246, step=38, size=22)
        if self.message:
            img.alpha_composite(self.text(self.message, 17, th_.err), (56, H - 78))
        self._footer(img)

    def browse(self, d: Optional[Path], select: Optional[Path] = None) -> bool:
        """Show folder `d` (None: the places) in the built-in browser. False: it cannot be read (said on screen)."""
        if d is None:
            rows = places()
        else:
            try:
                dirs, discs = _folder(d)
            except OSError as e:
                self.message = t("welcome.unreadable", error=e.strerror or str(e))
                return False
            rows = [(p.name + os.sep, p) for p in dirs] + [(p.name, p) for p in discs]
        self.browse_dir, self.browse_rows, self.message = d, rows, ""
        self.sel["browse"] = next((i for i, (_, p) in enumerate(rows) if p == select), 0)
        return True

    def open_browser(self) -> None:
        self.goto("browse")
        if not (self.browse_dir and self.browse(self.browse_dir)):   # where the last disc was, when it is still there
            self.browse_stack = []
            self.browse(None)

    def browse_key(self, k: str) -> None:
        rows, i = self.browse_rows, self.sel["browse"]
        if k == "back":
            while self.browse_stack:        # a folder that went away (a card pulled out) is skipped
                d = self.browse_stack.pop()
                if self.browse(d, self.browse_dir):
                    return
            if self.browse_dir is None:
                self.goto("setup")
            else:
                self.browse(None)
        elif not rows:
            return
        elif k in ("up", "down"):
            self.sel["browse"] = (i + (1 if k == "down" else -1)) % len(rows)
        elif k in ("left", "right", "tab_prev", "tab_next"):
            step = BROWSE_PAGE if k in ("right", "tab_next") else -BROWSE_PAGE
            self.sel["browse"] = min(max(i + step, 0), len(rows) - 1)
        elif k == "ok":
            p, here = rows[i][1], self.browse_dir
            if p.is_dir():
                if self.browse(p):
                    self.browse_stack.append(here)
            else:
                self.goto("setup")
                self.set_iso(p)

    def draw_loading(self, img):
        th_ = self.theme
        self._title(img, "LOADING", "BUILD ", "%d%%" % int(self.progress * 100))
        d = ImageDraw.Draw(img)
        x0, x1, y = 56, 904, 330
        d.rectangle([x0, y, x1, y + 8], fill=th_.bar_bg)
        fx = x0 + int((x1 - x0) * self.progress)
        if fx > x0:
            img.alpha_composite(th.hgradient(fx - x0, 8, [(0, th_.bar_a + (255,)), (1, th_.bar_b + (255,))]), (x0, y))
        img.alpha_composite(self.text(t("prepare.step." + self.step) if self.step else "", 32, th_.text), (56, 270))
        lines = [(ln, th_.text) for ln in self.wrap(t(self.loading_note), 19, 800)]
        if self.last_log:
            lines.append((short_path(Path(self.last_log), 800, self) if "/" in self.last_log and len(self.last_log) > 90 else self.last_log[:110], th_.dim))
        if self.message:
            lines += [(ln, th_.err) for ln in self.wrap(self.message, 19, 800)]
        self._panel(img, 56, 372, 848, 24 + len(lines) * 28, lines)
        self._footer(img, ok=False, move=False)

    def play_items(self) -> list:
        """(id, label) of the PLAY rows. No "another disc" once every supported game is here."""
        two = len(self.ready_editions()) > 1   # one row: OK plays, left/right picks the game
        rows = [("play", t("main.play_pick", name=metro_edition.short_name(self.cfg["edition"])) if two else t("main.play"))] if self.game_ready() else []
        ready = self.ready_editions()
        more = any(e.supported and k not in ready for k, e in metro_edition.EDITIONS.items())
        other = [("other_disc", t("main.other_disc"))] if more else []
        return rows + [("options", t("main.options")), ("open_data", t("main.open_data"))] + other + [("quit", t("main.quit"))]

    def theme_label(self, choice: str) -> str:
        return t("val." + choice) if choice != "system" else t("val.system") + " (" + t("val." + self.theme.name) + ")"

    def notice(self) -> str:
        """The screen's message; failing one, that the data moved (apart from `message`: the rebuild after an update clears it)."""
        if self.message or not metro_migrate.moved_to:
            return self.message
        note = t("data.moved")
        if metro_migrate.backed_up:
            note += " " + t("data.backup", path=str(metro_migrate.backed_up[0]))
        return note

    def draw_play(self, img):
        self._title(img, "PLAY", "EMOTIONALSENSE-", "METRO")
        lines = [(t("main.game", name=metro_edition.short_name(self.cfg["edition"])), self.theme.accent),
                 (t("main.data_path", path=short_path(self.data, 640, self)), self.theme.text)]
        for ln in self.wrap(self.notice(), 19, 800)[:4] if self.notice() else []:
            lines.append((ln, self.theme.accent))
        self._panel(img, 56, 176, 848, 24 + len(lines) * 28, lines)
        rows = self.play_items()
        self._items(img, [(label, True) for _, label in rows], self.sel["play"], y0=262 + max(0, len(lines) - 1) * 28, step=42 if len(rows) < 6 else 38)
        self._footer(img, back=False)

    # -- options --------------------------------------------------------------

    def options_rows(self) -> list:
        """(key, label, value text) of the current tab."""
        two = len(self.ready_editions()) > 1
        return [(k, t("opt." + k), self.value_label(k)) for k in OPTION_TABS[self.tab][1] if (k != "edition" or two) and metro_edition.EDITION_ONLY.get(k, self.cfg["edition"]) == self.cfg["edition"]]

    def value_label(self, key: str) -> str:
        if key == "keymap":
            n = len(self.cfg[key].split(",")) if self.cfg[key] else 0
            return t("val.keymap.custom", count=n) if n else t("val.keymap.default")
        if key in ACTIONS:
            return ""
        v = self.cfg[key]
        if key == "edition":
            return metro_edition.short_name(v)
        if isinstance(v, bool):
            return t("val.on" if v else "val.off")
        s = str(v)
        if key in ("scale", "internal_scale"):
            return t("val.auto") if v == 0 else f"{v}x"
        if key in ("audio_offset", "video_offset"):
            return f"{v:+d} ms" if v else "0 ms"
        if key == "high_fps" and s.isdigit():
            return f"{s} Hz"
        if key == "audio_buf" and s.isdigit():
            return f"{s} ms"
        if key == "tex_pack" and s not in CHOICES["tex_pack"]:
            return t("val.tex_pack.custom", name=Path(s).name or s)
        if key == "language" and s != "auto":
            return metro_i18n.NAMES[s]
        if key == "theme":
            return self.theme_label(s)
        for k in (f"val.{key}.{s}", f"val.{s}"):
            if metro_i18n.load(metro_i18n.language()).get(k) or metro_i18n.load("en").get(k):
                return t(k)
        return s

    def _tab_bar(self, img, y=148):
        th_ = self.theme
        d = ImageDraw.Draw(img)
        x = 32
        for lab in ("LB",):
            im = self.text(lab, 15, th_.text, kind="title", slant=0.0, shadow=False)
            d.rounded_rectangle([x, y + 2, x + im.width + 14, y + 26], radius=6, fill=th_.chip, outline=th_.chip_edge)
            img.alpha_composite(im, (x + 7, y + 14 - im.height // 2))
            x += im.width + 14 + 18
        for i, (name, _) in enumerate(OPTION_TABS):
            cur = i == self.tab
            im = self.text(t("options.tab." + name), 20, th_.text if cur else th_.dim)
            img.alpha_composite(im, (x, y + 2))
            if cur:
                d.rectangle([x, y + 34, x + im.width, y + 36], fill=th_.accent)
            x += im.width + 26
        im = self.text("RB", 15, th_.text, kind="title", slant=0.0, shadow=False)
        d.rounded_rectangle([x - 8, y + 2, x + im.width + 6, y + 26], radius=6, fill=th_.chip, outline=th_.chip_edge)
        img.alpha_composite(im, (x - 1, y + 14 - im.height // 2))
        keys = self.text("Q / E   Ctrl+Tab", 14, th_.dim)
        img.alpha_composite(keys, (W - 24 - keys.width, y + 8))

    def draw_options(self, img):
        th_ = self.theme
        self._title(img, "OPTIONS", "GAME ", "OPTIONS")
        self._tab_bar(img)
        rows = self.options_rows()
        y0 = 200
        step = min(34, 240 // len(rows))
        fs = 24 if step >= 30 else max(13, step - 4)
        sel = self.sel["options"]
        band = self.assets()["band"]
        c_lang = self.cfg["language"] if self.cfg["language"] in metro_i18n.LANGS else None
        d = ImageDraw.Draw(img)
        for i, (key, label, val) in enumerate(rows):
            y = y0 + i * step
            if i == sel:
                img.alpha_composite(band.resize((848, band.height - 6)), (32, y - 14))
            off = self.unavailable(key)
            img.alpha_composite(self.text(label, fs, th_.on_band if i == sel else th_.dim if off else th_.text), (56, y - 2))
            if val:
                v = self.text(val, fs, th_.on_band if i == sel else th_.dim)
                img.alpha_composite(v, (860 - v.width - 28, y - 2))
                if i == sel and key not in ACTIONS and not off:
                    d.polygon([(860 - v.width - 52, y + 12), (860 - v.width - 40, y + 4), (860 - v.width - 40, y + 20)], fill=th_.on_band)
                    d.polygon([(870, y + 4), (870, y + 20), (882, y + 12)], fill=th_.on_band)
        key = rows[sel][0]
        hint = t("hint.unavailable", name=metro_edition.short_name(self.cfg["edition"])) if self.unavailable(key) else t("hint." + key)
        for j, ln in enumerate(self.wrap(hint, 15, 860)[:3]):
            img.alpha_composite(self.text(ln, 15, th_.dim), (56, 447 + j * 18))
        self._footer(img)

    # -- keyboard map ---------------------------------------------------------

    def km_rows(self) -> list:
        """(action, label, key shown) for each action, then the restore row."""
        m = metro_keymap.parse(self.cfg["keymap"])
        rows = [(a, t("keymap.action." + a), t("keymap.none") if m[a] == "none" else m[a]) for a in metro_keymap.ACTIONS]
        return rows + [("reset", t("keymap.reset"), "")]

    def km_got(self, name: Optional[str]) -> None:
        """The key pressed while the screen waits for one (an SDL name, None when it has none we know)."""
        self.km_capture, self.dirty = False, True
        m = metro_keymap.parse(self.cfg["keymap"])
        if name is None or metro_keymap.set_key(m, self.km_rows()[self.sel["keymap"]][0], name) != metro_keymap.OK:
            self.message = t("keymap.reserved")
            return
        self.cfg["keymap"], self.message = metro_keymap.serialize(m), ""
        self.save()

    def draw_keymap(self, img):
        th_ = self.theme
        self._title(img, "OPTIONS", "KEY ", "MAP")
        rows = self.km_rows()
        sel = self.sel["keymap"]
        first, vis = self.item_window(len(rows), sel, 176, 34)
        band = self.assets()["band"]
        for j, (_, label, key) in enumerate(rows[first:first + vis]):
            i, y = first + j, 176 + j * 34
            if i == sel:
                img.alpha_composite(band.resize((848, band.height - 6)), (32, y - 14))
            col = th_.on_band if i == sel else th_.text
            img.alpha_composite(self.text(label, 22, col), (56, y - 2))
            if key:
                v = self.text(t("keymap.press") if self.km_capture and i == sel else key, 22, th_.on_band if i == sel else th_.dim)
                img.alpha_composite(v, (860 - v.width - 28, y - 2))
        for j, ln in enumerate(self.wrap(self.message or t("keymap.hint"), 15, 860)[:2]):
            img.alpha_composite(self.text(ln, 15, th_.dim), (56, 465 + j * 18))
        self._footer(img)

    # -- textures -------------------------------------------------------------

    def tp_model(self) -> str:
        return self.cfg["tex_model"]

    def draw_texpack(self, img):
        th_ = self.theme
        self._title(img, "TEXTURES", "HI-RES ", "AI")
        if self.tp_state == "confirm":
            model = self.tp_model()
            lines = [(t("texpack.confirm", model=model), th_.accent)]
            lines += [(ln, th_.text) for ln in self.wrap(t("texpack.body", estimate=metro_texpack.dump_estimate_text(model)), 17, 800)[:5]]
            self._panel(img, 56, 176, 848, 24 + len(lines) * 28, lines)
            no = t("calib.prompt.later") if self.tp_offer else t("nav.back")
            self._items(img, [(t("texpack.go"), True), (no, True)], self.sel["texpack"], y0=190 + 24 + len(lines) * 28 + 34, step=46)
            self._footer(img)
        elif self.tp_state == "working":
            d = ImageDraw.Draw(img)
            x0, x1, y = 56, 904, 330
            d.rectangle([x0, y, x1, y + 8], fill=th_.bar_bg)
            fx = x0 + int((x1 - x0) * self.progress)
            if fx > x0:
                img.alpha_composite(th.hgradient(fx - x0, 8, [(0, th_.bar_a + (255,)), (1, th_.bar_b + (255,))]), (x0, y))
            img.alpha_composite(self.text(t("texpack.working"), 32, th_.text), (56, 270))
            lines = [(self.step[:110], th_.dim)] if self.step else []
            self._panel(img, 56, 372, 848, 24 + max(1, len(lines)) * 28, lines or [("", th_.dim)])
            self._footer(img, ok=False, move=False)
        else:
            col = th_.ok if self.tp_state == "done" else th_.err
            lines = [(ln, col) for ln in self.wrap(self.tp_text, 19, 800)[:6]]
            self._panel(img, 56, 176, 848, 24 + len(lines) * 28, lines)
            self._items(img, [(t("nav.ok"), True)], 0, y0=190 + 24 + len(lines) * 28 + 34)
            self._footer(img, back=False, move=False)

    def draw_calib_prompt(self, img):
        th_ = self.theme
        self._title(img, "CALIBRATE", "AUDIO & ", "VIDEO")
        lines = [(t("calib.prompt.title"), th_.accent)]
        lines += [(ln, th_.text) for ln in self.wrap(t("calib.prompt.body"), 17, 800)[:5]]
        self._panel(img, 56, 176, 848, 24 + len(lines) * 28, lines)
        self._items(img, [(t("calib.prompt.now"), True), (t("calib.prompt.later"), True)], self.sel["calib_prompt"], y0=190 + 24 + len(lines) * 28 + 34, step=46)
        self._footer(img)

    # -- screen changes and input ---------------------------------------------

    def offer_textures(self, edition: str) -> None:
        """Right after a preparation: offer the AI pack of that edition (when it has none to use), then the calibration."""
        edata = metro_edition.edition_dir(self.data, edition)
        if "texpack_build" in metro_edition.unavailable(edition) or metro_texpack.pack_ready(edata, self.tp_model()):
            self.after_prepare()
            return
        self.tp_offer, self.tp_edition, self.tp_mode = True, edition, "build"
        self.tp_state, self.tp_text, self.sel["texpack"] = "confirm", "", 0
        self.goto("texpack")

    def offer_chosen_model(self) -> None:
        """Back from the options (the launcher's or the game's) with another model that has no pack: offer to build it."""
        changed, self.model_was = self.model_was not in (None, self.cfg["tex_model"]), None
        edition = self.cfg["edition"]
        if changed and self.cfg["tex_pack"] != "off" and edition in self.ready_editions() \
                and "texpack_build" not in metro_edition.unavailable(edition) \
                and not metro_texpack.pack_ready(metro_edition.edition_dir(self.data, edition), self.tp_model()):
            self.offer_textures(edition)

    def after_prepare(self) -> None:
        self.tp_offer, self.tp_edition = False, None
        if not self.cfg.get("calib_prompted"):
            self.sel["calib_prompt"] = 0
            self.goto("calib_prompt")
        else:
            self.goto("play")

    def goto(self, screen: str):
        self.prev_img = self.compose()
        self.screen = screen
        if screen == "play":
            self.setup_back = False
        self.trans_t0 = time.monotonic()
        self.message = "" if screen != "loading" else self.message
        self.dirty = True

    def frame(self) -> Image.Image:
        img = self.compose()
        if self.prev_img is not None:
            tt = (time.monotonic() - self.trans_t0) / 0.22
            if tt >= 1:
                self.prev_img = None
            else:
                e = 1 - (1 - tt) ** 3
                out = self.prev_img.copy()
                moved = Image.new("RGBA", (W, H), (0, 0, 0, 0))
                moved.alpha_composite(img, (int((1 - e) * 70), 0))
                moved.putalpha(moved.getchannel("A").point(lambda v: int(v * e)))
                out.alpha_composite(moved)
                self.dirty = True
                return out
        return img

    def key(self, k: str, host) -> None:
        """k in up/down/left/right/ok/back/tab_prev/tab_next/theme; host provides ask_iso/start_prepare/launch/quit/start_texpack."""
        s = self.screen
        self.dirty = True
        if k == "theme":
            self.toggle_theme()
        elif s == "setup":
            if k in ("up", "down"):
                self.sel[s] = (self.sel[s] + (1 if k == "down" else -1)) % 2
            elif k == "back" and (self.setup_back or self.game_ready()):
                self.goto("play")
            elif k == "ok":
                self.message = ""
                if self.sel[s] == 0:
                    if host.use_browser():
                        self.open_browser()
                    else:
                        p = host.ask_iso()
                        if p:
                            self.set_iso(Path(p))
                elif self.iso_status[0] == "ok":
                    host.start_prepare(self.iso)
        elif s == "browse":
            self.browse_key(k)
        elif s == "loading":
            if k == "back":
                self.cancel_flag = True
        elif s == "texpack":
            if self.tp_state == "confirm":
                if k in ("up", "down"):
                    self.sel[s] = 1 - self.sel[s]
                elif k == "back" or (k == "ok" and self.sel[s] == 1):
                    if self.tp_offer:
                        self.after_prepare()
                    else:
                        self.goto("options")
                elif k == "ok":
                    self.tp_state, self.tp_text = "working", ""
                    self.progress, self.step, self.cancel_flag = 0.0, "", False
                    host.start_texpack()
            elif self.tp_state == "working":
                if k == "back":
                    self.cancel_flag = True
            elif k in ("ok", "back"):
                if self.tp_offer:
                    self.after_prepare()
                elif self.tp_state == "done" and not self.cfg.get("calib_prompted"):
                    self.sel["calib_prompt"] = 0
                    self.goto("calib_prompt")
                else:
                    self.goto("options")
        elif s == "calib_prompt":
            if k in ("up", "down"):
                self.sel[s] = 1 - self.sel[s]
            elif k == "back" or (k == "ok" and self.sel[s] == 1):
                self.cfg["calib_prompted"] = True
                self.save()
                self.goto("play")
            elif k == "ok":
                self.cfg["calib_prompted"] = True
                self.save()
                self.goto("play")
                host.launch(calibrate=True)
        elif s == "play":
            rows = [r for r, _ in self.play_items()]
            self.sel[s] = min(self.sel[s], len(rows) - 1)
            cur = rows[self.sel[s]]
            if k in ("up", "down"):
                self.sel[s] = (self.sel[s] + (1 if k == "down" else -1)) % len(rows)
            elif k in ("left", "right") and cur == "play":
                self.set_edition(-1 if k == "left" else 1)
            elif k == "ok":
                self.message = ""
                if cur == "play":
                    host.launch()
                elif cur == "options":
                    self.sel["options"] = 0
                    self.model_was = self.cfg["tex_model"]
                    self.goto("options")
                elif cur == "open_data":
                    self.open_data()
                elif cur == "other_disc":
                    self.iso, self.iso_status = None, ("", "")
                    self.sel["setup"], self.setup_back = 0, True
                    self.goto("setup")
                else:
                    host.quit()
        elif s == "keymap":
            rows = self.km_rows()
            if self.km_capture:                     # only a pad gets here: the keyboard's keys go to km_got
                if k == "back":
                    self.km_capture = False
            elif k == "back":
                self.goto("options")
            elif k in ("up", "down"):
                self.sel[s], self.message = (self.sel[s] + (1 if k == "down" else -1)) % len(rows), ""
            elif k == "ok":
                if rows[self.sel[s]][0] == "reset":
                    self.cfg["keymap"], self.message = "", ""
                    self.save()
                else:
                    self.km_capture, self.message = True, ""
        elif s == "options":
            if k in ("tab_prev", "tab_next"):
                self.tab = (self.tab + (1 if k == "tab_next" else -1)) % len(OPTION_TABS)
                self.sel[s] = 0
                return
            rows = self.options_rows()
            if k == "back":
                self.goto("play")
                self.offer_chosen_model()
            elif k in ("up", "down"):
                self.sel[s] = (self.sel[s] + (1 if k == "down" else -1)) % len(rows)
            elif k in ("left", "right", "ok"):
                self.change(rows[self.sel[s]][0], -1 if k == "left" else 1, host)

    def open_data(self) -> None:
        try:
            open_folder(self.data)
        except OSError as e:
            self.message = t("main.open_failed", error=str(e))

    def cycle(self, key: str, d: int) -> None:
        """Move `key` one step through its choices (the value in the file, even a custom one, is replaced)."""
        lst = list(CHOICES[key])
        cur = self.cfg[key]
        nxt = lst[(lst.index(cur) + d) % len(lst)] if cur in lst else lst[0]
        if key == "theme":
            self.set_theme_choice(nxt)
            return
        self.cfg[key] = nxt
        if key == "language":
            metro_i18n.set_language(nxt)
            self.text_cache.clear()
        self.save()

    def change(self, key: str, d: int, host) -> None:
        if self.unavailable(key):
            return                                  # the hint says why
        if key == "edition":
            self.set_edition(d)
            return
        if key == "keymap":
            if d > 0:                               # OK or right
                self.goto("keymap")
                self.sel["keymap"], self.km_capture = 0, False
            return
        if key in ACTIONS:
            if key == "open_data":
                self.open_data()
            elif key == "calibrate_av":
                host.launch(calibrate=True)
            elif not self.game_ready():
                self.message = t("texpack.no_game")
            else:
                self.tp_offer, self.tp_edition = False, None
                self.tp_mode = "build" if key == "texpack_build" else "queue"
                self.tp_state, self.tp_text, self.sel["texpack"] = "confirm", "", 0
                if self.tp_mode == "queue":
                    self.tp_state, self.progress, self.step, self.cancel_flag = "working", 0.0, "", False
                    self.goto("texpack")
                    host.start_texpack()
                else:
                    self.goto("texpack")
            return
        if key in ("audio_offset", "video_offset"):
            lo, hi = metro_config.AUDIO_OFFSET_RANGE if key == "audio_offset" else metro_config.VIDEO_OFFSET_RANGE
            v = self.cfg[key] + d * AUDIO_OFFSET_STEP
            self.cfg[key] = lo if v > hi else hi if v < lo else v
            self.save()
            return
        self.cycle(key, d)

    def set_iso(self, p: Path) -> None:
        """A disc image chosen: recognise it, say so."""
        self.iso, self.dirty = None, True
        try:
            sfo, ed = metro_pipeline.inspect_image(p)
        except Exception as e:      # noqa: BLE001  a bad file must show a message, not stop the launcher
            self.iso_status = ("err", t("welcome.unreadable", error=str(e)))
            return
        title, ident = sfo.get("TITLE", "?"), sfo.get("DISC_ID", "?")
        if ed is None or not ed.supported:
            self.iso_status = ("err", t("welcome.unsupported", title=title, id=ident))
            return
        self.iso, self.iso_edition = p, ed.key
        self.iso_status = ("ok", t("welcome.ok", title=title, id=ident) + "  -  " + p.name)
        self.sel["setup"] = 1


# ---------------------------------------------------------------------------
# Tk
# ---------------------------------------------------------------------------

def to_photo(tk, img: Image.Image):
    buf = io.BytesIO()
    img.save(buf, "PNG", compress_level=1)
    return tk.PhotoImage(data=base64.b64encode(buf.getvalue()))


def frame_photo(tk, img: Image.Image, photo=None):
    """An opaque frame as a Tk photo through raw PPM (no PNG encode); with `photo`, that image is updated in place."""
    rgb = img.convert("RGB")
    data = b"P6 %d %d 255\n" % rgb.size + rgb.tobytes()
    if photo is None:
        return tk.PhotoImage(data=data, format="PPM")
    photo.configure(data=data, format="PPM")
    return photo


class App:
    def __init__(self, ui: Ui):
        import tkinter as tk
        from tkinter import filedialog
        self.tk, self.fd = tk, filedialog
        self.ui = ui
        unscale_if_too_big()
        self.root = tk.Tk()
        self.root.title(t("app.title"))
        try:
            meipass = getattr(sys, "_MEIPASS", None)
            icon_p = (Path(meipass) / "icon-256.png") if meipass and (Path(meipass) / "icon-256.png").exists() else (Path(__file__).resolve().parent / "assets" / "icon.png")
            if icon_p.exists():
                with Image.open(icon_p) as im:
                    self._icon_photo = to_photo(tk, im.convert("RGBA").resize((128, 128), Image.Resampling.LANCZOS))
                self.root.iconphoto(True, self._icon_photo)
        except Exception:                      # noqa: BLE001
            pass
        self.root.resizable(False, False)
        self.canvas = tk.Canvas(self.root, width=W, height=H, highlightthickness=0, bg="black")
        self.canvas.pack()
        self.item = self.canvas.create_image(0, 0, anchor="nw")
        self.photo = None
        self.q: queue.Queue = queue.Queue()
        self.modal = 0                         # >0 while a dialog is open: the pad must not drive the screen behind
        self._anim = False
        names = {"Up": "up", "Down": "down", "Left": "left", "Right": "right", "Return": "ok",
                 "KP_Enter": "ok", "space": "ok", "Escape": "back", "BackSpace": "back"}
        for ks, nm in names.items():
            self.root.bind(f"<{ks}>", lambda e, nm=nm: self.press(nm, ev=e))
        for ks, nm in (("q", "tab_prev"), ("Q", "tab_prev"), ("e", "tab_next"), ("E", "tab_next"),
                       ("Control-Tab", "tab_next"), ("Control-Shift-Tab", "tab_prev"),
                       ("Control-ISO_Left_Tab", "tab_prev"), ("Tab", "theme")):
            self.root.bind(f"<{ks}>", lambda e, nm=nm: self.press(nm, ev=e))
        self.root.bind("<Key>", lambda e: self.press("", ev=e))   # any other key: only the keymap screen waiting for one
        self.root.protocol("WM_DELETE_WINDOW", self.quit)
        import metro_pad
        import metro_kit
        self.pad = metro_pad.Pad(metro_kit.default_kit_dir())     # on Windows the kit's SDL2.dll is the only one there is
        self.from_pad = False
        self.pad.confirm, self.pad.style = ui.cfg["confirm"], ui.cfg["buttons"]
        self.tick()
        if self.pad.available:
            self.pad_tick()

    def press(self, k: str, from_pad: bool = False, ev=None):
        if ev is not None and self.ui.screen == "keymap" and self.ui.km_capture:
            if ev.keysym == "Escape":
                self.ui.km_capture = False
            else:
                self.ui.km_got(metro_keymap.from_tk(ev.keysym, ev.char))
        elif not k:
            return
        else:
            self.from_pad = from_pad
            self.ui.key(k, self)
        self.ui.dirty = True
        self.root.after_idle(self.redraw)

    def redraw(self):
        ui = self.ui
        if not ui.dirty:
            return
        ui.dirty = False
        t0 = time.perf_counter()
        self.photo = frame_photo(self.tk, ui.frame(), self.photo)
        self.canvas.itemconfig(self.item, image=self.photo)
        self.root.title(t("app.title"))
        if ui.prev_img is not None and not self._anim:
            self._anim = True
            self.root.after(max(1, 16 - int((time.perf_counter() - t0) * 1000)), self._next_anim)

    def _next_anim(self):
        self._anim = False
        self.redraw()

    def pad_tick(self):
        options = (self.ui.cfg["confirm"], self.ui.cfg["buttons"])
        if (self.pad.confirm, self.pad.style) != options:
            self.pad.confirm, self.pad.style = options
            self.pad.rearm()            # what is held does not change meaning under the player's thumb
        keys = self.pad.poll()
        if self.pad.kind != self.ui.pad_kind:
            self.ui.pad_kind, self.ui.dirty = self.pad.kind, True
        if not self.ui.running and not self.modal:
            for k in keys:
                self.press(k, True)
        self.root.after(PAD_POLL_MS, self.pad_tick)

    def bring_back(self):
        try:
            self.root.deiconify()
            self.root.lift()
            self.root.attributes("-topmost", True)
            self.root.after(300, lambda: self.root.attributes("-topmost", False))
            self.root.focus_force()
        except Exception:                      # noqa: BLE001
            pass

    def _modal(self, fn):
        """A blocking system dialog: the pad is mute while it is open, and what is held when it closes must be released first."""
        self.modal += 1
        try:
            return fn()
        finally:
            self.modal -= 1
            self.pad.rearm()

    def use_browser(self) -> bool:
        """The built-in file browser instead of the system's dialog: on a handheld, or when a controller asked."""
        return self.from_pad or handheld()

    def ask_iso(self):
        return self._modal(lambda: self.fd.askopenfilename(
            title=t("welcome.browse"),
            filetypes=[("ISO / CHD / CSO / ZSO", " ".join(f"*{x} *{x.upper()}" for x in DISC_EXTS)), ("*", "*")]))

    def quit(self):
        if self.ui.running and self.ui.running.poll() is None:
            self.ui.running.terminate()
        if self.ui.auto:
            self.ui.auto.stop()
        self.root.destroy()

    def start_prepare(self, iso: Path):
        ui = self.ui
        ui.progress, ui.step, ui.message, ui.last_log, ui.cancel_flag = 0.0, "check", "", "", False
        ui.loading_note = "prepare.first_run"
        ui.goto("loading")
        opts = metro_pipeline.PipelineOptions(iso=Path(iso), data_dir=ui.data, edition=ui.iso_edition, jobs=ui.jobs)

        def progress(f, _s):
            self.q.put(("p", f))
            self.q.put(("s", STEP_KEYS[min(len(STEP_KEYS) - 1, int(f * len(STEP_KEYS)))]))

        def work():
            try:
                pipe = metro_pipeline.Pipeline(opts, log=lambda m: self.q.put(("log", m)), progress=progress,
                                               cancelled=lambda: ui.cancel_flag)
                pipe.run()
                self.q.put(("done", None))
            except Exception as e:             # noqa: BLE001  whatever went wrong is shown, not raised
                self.q.put(("fail", str(e)))
        threading.Thread(target=work, daemon=True).start()

    def start_texpack(self):
        ui = self.ui
        first = ui.tp_edition or ui.cfg["edition"]
        # one build covers every game added, the chosen (or just prepared) one first
        editions = [first] + [k for k in ui.ready_editions() if k != first and "texpack_build" not in metro_edition.unavailable(k)]
        jobs = [(metro_edition.edition_dir(ui.data, k), metro_texpack.Job(
            metro_edition.edition_dir(ui.data, k), metro_config.game_binary(ui.data, k), ui.tp_model(), edition=k,
            cancelled=lambda: ui.cancel_flag, progress=lambda f, i=i: self.q.put(("tp", (i + f) / len(editions))),
            step=lambda s: self.q.put(("ts", s)), log=lambda m: self.q.put(("ts", m)))) for i, k in enumerate(editions)]

        def work():
            try:
                made = sum(job.run() if ui.tp_mode == "build" else job.run_queue() for _, job in jobs)
                self.q.put(("tdone", (made, sum(metro_texpack.pack_textures(e, ui.tp_model()) for e, _ in jobs))))
            except metro_texdl.Cancelled:
                self.q.put(("tcancel", None))
            except Exception as e:             # noqa: BLE001
                self.q.put(("tfail", str(e)))
        threading.Thread(target=work, daemon=True).start()

    def after_start(self):
        """Delete what an update left behind, ask for a newer release, and rebuild what an older version built."""
        ui = self.ui
        if getattr(sys, "frozen", False):
            metro_appupdate.cleanup_old(Path(sys.executable).parent)
        metro_appupdate.start(ui.data, ui.cfg, metro_pipeline.VERSION, log=lambda s: print(s, file=sys.stderr))
        stale = metro_launcher.stale_editions(ui.data)
        if stale:
            self.start_rebuild(stale)

    def _loading(self, step: str, note: str):
        ui = self.ui
        ui.progress, ui.step, ui.message, ui.last_log, ui.cancel_flag = 0.0, step, "", "", False
        ui.loading_note = note
        ui.goto("loading")

    def start_rebuild(self, editions: list):
        ui = self.ui
        self._loading("check", "appupdate.rebuild")

        def work():
            try:
                for i, k in enumerate(editions):
                    def progress(f, _s, i=i):
                        self.q.put(("p", (i + f) / len(editions)))
                        self.q.put(("s", STEP_KEYS[min(len(STEP_KEYS) - 1, int(f * len(STEP_KEYS)))]))
                    metro_launcher.rebuild(ui.data, k, ui.jobs, lambda m: self.q.put(("log", m)), progress, lambda: ui.cancel_flag)
                self.q.put(("rebuilt", None))
            except Exception as e:             # noqa: BLE001
                self.q.put(("fail", str(e)))
        threading.Thread(target=work, daemon=True).start()

    def start_app_update(self):
        """The player chose "Update" on the game's title: download (Back cancels), check, swap, start the new program."""
        ui = self.ui
        self._loading("update", "appupdate.running")

        def work():
            try:
                self.q.put(("au_done", metro_appupdate.apply(ui.data, metro_pipeline.VERSION, lambda f: self.q.put(("p", f)),
                                                            lambda: ui.cancel_flag)))
            except metro_texdl.Cancelled:
                self.q.put(("au_fail", t("appupdate.cancelled")))
            except Exception as e:             # noqa: BLE001
                self.q.put(("au_fail", t("appupdate.failed", error=str(e))))
        threading.Thread(target=work, daemon=True).start()

    def launch(self, calibrate: bool = False, restarted: bool = False):
        ui = self.ui
        if not ui.game_ready():
            ui.message = t("main.game_missing")
            return
        ui.cfg = metro_config.load_ready(ui.data)
        if not restarted:
            ui.model_was = ui.cfg["tex_model"]     # the game's options can change it: offered when the game ends
        cmd = metro_config.build_launch_cmd(ui.data, ui.cfg)
        if calibrate and "--calibrate" not in cmd:
            cmd.append("--calibrate")
        self.edata = metro_edition.edition_dir(ui.data, ui.cfg["edition"])
        # through the shell a crash lands in the folder of whichever edition was running: watch every ready one
        self.edatas = [metro_edition.edition_dir(ui.data, k) for k in (metro_config.shell_editions(ui.data, ui.cfg) or [ui.cfg["edition"]])]
        self.crashes_before = {e: set(metro_launcher.crash_reports(e)) for e in self.edatas}
        self.game_started = time.time()
        ui.auto = metro_texpack.start_auto(self.edata, ui.game_exe(), ui.cfg,
                                           others=metro_launcher.other_games(ui.data, ui.cfg["edition"]))
        metro_appupdate.start(ui.data, ui.cfg, metro_pipeline.VERSION)
        ui.running = subprocess.Popen(cmd, env=metro_config.build_run_env(ui.cfg, calibrate=calibrate, restarted=restarted))
        ui.message = ""
        try:
            self.root.withdraw()               # out of the way while the game runs; tick() brings it back
        except Exception:                      # noqa: BLE001
            pass

    def tick(self):
        ui = self.ui
        try:
            while True:
                kind, v = self.q.get_nowait()
                if kind in ("p", "tp"):
                    ui.progress = v
                elif kind == "s":
                    ui.step = v
                elif kind == "log":
                    ui.last_log = v
                elif kind == "ts":
                    ui.step = v
                    ui.last_log = v
                elif kind == "tdone":
                    ui.tp_state, ui.tp_text = "done", t("texpack.done", made=v[0], total=v[1])
                    if ui.cfg["tex_pack"] == "off":
                        ui.cfg["tex_pack"] = "auto"
                        ui.save()
                elif kind == "tcancel":
                    ui.tp_state, ui.tp_text = "failed", t("texpack.cancelled")
                elif kind == "tfail":
                    ui.tp_state, ui.tp_text = "failed", t("texpack.failed", error=v)
                elif kind == "done":
                    ui.cfg = metro_config.load_ready(ui.data)      # the only game ready becomes the default; with two, the choice stays
                    ui.message = ""
                    ui.offer_textures(ui.iso_edition)
                elif kind == "rebuilt":
                    ui.goto("play")
                elif kind == "au_done":
                    metro_appupdate.restart(v)
                    self.root.destroy()
                    return
                elif kind == "au_fail":
                    ui.goto("play")
                    ui.message = v
                elif kind == "fail":
                    cancelled = ui.cancel_flag
                    ui.message = t("prepare.cancelled") if cancelled else t("prepare.failed", error=v)
                    ui.goto("setup")
                    ui.iso_status = ("err" if not cancelled else "", ui.message)
                ui.dirty = True
        except queue.Empty:
            pass
        if ui.running and ui.running.poll() is not None:
            code = ui.running.returncode
            ui.running = None
            if ui.auto:                                    # the upscaler ends with the game (before a restart starts a new one)
                ui.auto.stop()
                ui.auto = None
            # the game's options dialog writes launcher.json: take it before any save of ours
            ui.cfg = metro_config.load_config(ui.data)
            ui.theme = ui._resolve_theme()
            if code == metro_config.GAME_EXIT_RESTART:     # "Restart the game": again, with the options just saved
                self.launch(restarted=True)
                if ui.running:
                    self.root.after(60, self.tick)
                    return
            ui.message = t("main.game_ended", code=code) if code not in (0, metro_config.GAME_EXIT_OPEN_LAUNCHER, metro_config.GAME_EXIT_UPDATE) else ""
            ui.dirty = True
            self.pad.rearm()
            self.bring_back()
            self.root.update()
            for e in self.edatas:
                metro_launcher.report_dialogs(e, code, self.crashes_before[e], self.game_started)
            if code == metro_config.GAME_EXIT_UPDATE:
                self.start_app_update()
            elif code in (0, metro_config.GAME_EXIT_OPEN_LAUNCHER):
                ui.offer_chosen_model()
        working = ui.screen == "loading" or (ui.screen == "texpack" and ui.tp_state == "working")
        # scheduled before drawing: a frame that fails must not stop the queue (progress, "done", the game ending)
        self.root.after(8 if working else 16 if ui.prev_img is not None else 60, self.tick)
        if not self._anim:
            self.redraw()

    def run(self):
        self.root.mainloop()


def smoke(data: Path, steps: Optional[list] = None, show: bool = False) -> int:
    """Open the real window for a moment and press keys: proves the Tk path (PhotoImage, bindings, timer) works."""
    app = App(Ui(data))
    seq = steps or ["Down", "Tab", "Up", "e", "q", "Tab", "Down", "Up"]   # nothing that opens a dialog or starts a build

    def press(i=0):
        if i < len(seq):
            app.root.event_generate(f"<{seq[i]}>")
            app.root.after(150, press, i + 1)
        else:
            app.root.after(200, app.root.destroy)
    app.root.after(300, press)
    app.run()
    print("gui smoke ok: screen =", app.ui.screen)
    return 0


def run_gui(data: Path, jobs: int, iso: Optional[Path] = None, update_error: str = "") -> int:
    ui = Ui(data, jobs)
    app = App(ui)
    if iso is not None:
        ui.screen, ui.setup_back = "setup", False
        ui.set_iso(Path(iso))
    else:
        app.after_start()
        if update_error:
            ui.message, ui.dirty = t("appupdate.failed", error=update_error), True   # the first frame is already drawn
    app.run()
    return 0


def shots(out: Path, data: Path, langs=None, themes=("light", "dark")) -> list:
    """Write PNG screenshots of every screen in every theme (no display needed). Returns the files."""
    out.mkdir(parents=True, exist_ok=True)
    files = []
    for lang in langs or ["en"]:
        for tn in themes:
            ui = Ui(data, system_theme=tn)
            ui.cfg.update(language=lang, theme=tn)
            metro_i18n.set_language(lang)
            ui.theme = ui._resolve_theme()
            ui.text_cache.clear()
            ui.iso_status = ("ok", t("welcome.ok", title="DJMAX Portable Clazziquai Edition", id="ULKS46190") + "  -  game.iso")
            ui.sel["setup"] = 1
            ui.progress, ui.step, ui.last_log = 0.42, "recomp", "=== [6/7] Recompiling game code to C ==="
            ui.tp_text = t("texpack.done", made=1234, total=2345)
            ui.browse_rows = [(n, Path(n)) for n in ("PSP/", "ROMs/", "DJ Max Portable - Black Square (Korea) (En,Ja,Ko).iso",
                                                     "DJ Max Portable - Clazziquai Edition (Korea) (En,Ja,Ko).chd")]
            ui.browse_dir, ui.sel["browse"] = Path("/home/deck/Downloads"), 2
            screens = [("setup", None), ("browse", None), ("loading", None), ("play", None), ("texpack", "confirm"), ("texpack", "working"), ("texpack", "done")]
            screens += [("options", i) for i in range(len(OPTION_TABS))] + [("keymap", None)]
            for name, sub in screens:
                ui.screen, ui.prev_img = name, None
                ui.game_ready = lambda n=name: n == "play"      # the PLAY shot shows the Play row
                if name == "texpack":
                    ui.tp_state, ui.progress = sub, 0.42
                if name == "options":
                    ui.tab, ui.sel["options"] = sub, 0
                    tag = "-" + OPTION_TABS[sub][0]
                else:
                    tag = "-" + sub if sub else ""
                f = out / f"{lang}-{tn}-{name}{tag}.png"
                ui.compose().convert("RGB").save(f)
                files.append(f)
    return files
