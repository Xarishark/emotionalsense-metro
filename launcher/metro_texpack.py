"""AI texture pack (round 21): tools -> dump -> upscale -> BC7, built on the player's machine from their own disc.

Nothing here ships except this code. The game is run headless along the dump routes (`scripts/dump/`,
`--tex-dump`) on a scratch copy of the data, the textures it uses are upscaled 4x with the chosen model
(`tex_model`: avideo4 = realesr-animevideov3 on Vulkan, dat2 = 4xTextureDAT2 through ONNX Runtime), compressed to
BC7 `.estx` by the game itself (`--compress-textures`) and the pack is marked complete with the model that made it.
Changing the model replaces the pack, never mixes. Every step is resumable and cancellable; tools and models come
from `metro_texdl` (pinned URLs and sha256). The growing cache (`texqueue/`, textures the game used that the pack
lacks) goes through the same builder (`Job.run_queue`).

Alpha: the colour of transparent texels is bled in from the visible ones, the alpha goes through the model as a grey
picture and is joined without division; textures of 8 px or less get a reflected border (cropped after).
"""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Tuple

import metro_edition
import metro_env
import metro_texdl as dl
from metro_texdl import Cancelled, TexPackError

TEX_MODELS = dl.MODELS
DEFAULT_MODEL = dl.MODELS[0]
PAD_PX = 8
CONTEXT, MULTIPLE = 8, 32     # dat2: reflected border (source px) and the window multiple the model wants
ALPHA_FLOOR = 4               # upscaled alpha below this (of 255) is zero
SCALE = 4
FILLER_MIN = 0.10             # share of opaque #FF00FF that makes it padding, not art
RULES_VERSION = 3             # the classes below: a pack made with other rules is rebuilt
COMPLETE_MARKER = ".metro-complete"   # inside texpack/: the pack finished
DISABLED_DIR = "texpack-disabled"     # a folder that does not exist: the game then loads no pack
BUILDING_MARKER = ".metro-building"   # inside texpack/: the builder is (or was interrupted) half way
PACK_DIR, QUEUE_DIR = "texpack", "texqueue"
PROFILE_ROUTE = "boot"                # the route run on an empty save; its save is the one the others start from

# the old name of the error, kept for callers
TexpackError = TexPackError


# -- image helpers (numpy + Pillow, imported late: the launcher itself needs neither) ------------------

def bleed_rgb(img):
    """RGBA image whose fully transparent texels carry the colour of their nearest visible neighbours (alpha kept)."""
    import numpy as np
    from PIL import Image

    rgba = np.asarray(img.convert("RGBA"))
    col, a = _bleed(rgba)
    if a is None:
        return Image.fromarray(rgba, "RGBA")
    return Image.fromarray(np.dstack([col, a]), "RGBA")


def _bleed(rgba, iters: int = 24):
    """-> (RGB uint8 HxWx3 with transparent texels filled in, alpha uint8 HxW or None when opaque)."""
    import numpy as np

    a = rgba[..., 3]
    # An atlas padded with opaque #FF00FF (unused area, 50 % of one rail atlas): the model smears it into the art beside
    # it (a magenta fringe), so a big enough area is bled over like a transparent one (its alpha stays 255).
    filler = (rgba[..., 0] == 255) & (rgba[..., 1] == 0) & (rgba[..., 2] == 255) & (a == 255)
    if filler.mean() < FILLER_MIN or filler.all():
        filler = np.zeros_like(filler)
    if a.min() == 255 and not filler.any():
        return rgba[..., :3].copy(), None
    col = rgba[..., :3].astype(np.float32)
    known = (a > 0) & ~filler
    h, w = known.shape
    for _ in range(iters):
        if known.all():
            break
        k = np.pad(known, 1).astype(np.float32)
        c = np.pad(col * known[..., None], ((1, 1), (1, 1), (0, 0)))
        acc = np.zeros_like(col)
        cnt = np.zeros(known.shape, np.float32)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                if dy or dx:
                    acc += c[1 + dy:1 + dy + h, 1 + dx:1 + dx + w]
                    cnt += k[1 + dy:1 + dy + h, 1 + dx:1 + dx + w]
        new = (~known) & (cnt > 0)
        col[new] = acc[new] / cnt[new][:, None]
        known |= new
    col[~known] = 0   # a fully transparent texture: any colour will do
    return (col + 0.5).astype(np.uint8), (None if a.min() == 255 else a.copy())


def reflect_pad(img, pad: int = PAD_PX):
    """Reflect-pad an image by `pad` pixels on all 4 sides (handles <= 8 px textures)."""
    import numpy as np
    from PIL import Image

    arr = np.asarray(img)
    mode = "symmetric" if min(arr.shape[:2]) <= 1 else "reflect"   # reflect needs two texels; a 1 px line repeats
    return Image.fromarray(np.pad(arr, ((pad, pad), (pad, pad)) + ((0, 0),) * (arr.ndim - 2), mode=mode), img.mode)


def prepare_for_upscale(img, pad_threshold: int = PAD_PX) -> tuple[object, Optional[object], int]:
    """-> (rgb image, alpha as grey RGB image or None when opaque, pad used) ready for the upscaler."""
    import numpy as np
    from PIL import Image

    col, a = _bleed(np.asarray(img.convert("RGBA")))
    rgb = Image.fromarray(col, "RGB")
    alpha = Image.fromarray(np.repeat(a[..., None], 3, axis=2), "RGB") if a is not None else None
    pad = PAD_PX if min(rgb.size) <= pad_threshold else 0
    if pad:
        rgb = reflect_pad(rgb, pad)
        alpha = reflect_pad(alpha, pad) if alpha is not None else None
    return rgb, alpha, pad


def finish_upscale(rgb_up, alpha_up, orig_w: int, orig_h: int, scale: int, pad: int):
    """Crop the padding if applied and join RGB + alpha into RGBA (no division)."""
    import numpy as np
    from PIL import Image

    if pad:
        box = (pad * scale, pad * scale, (pad + orig_w) * scale, (pad + orig_h) * scale)
        rgb_up = rgb_up.crop(box)
        alpha_up = alpha_up.crop(box) if alpha_up is not None else None
    rgb = np.asarray(rgb_up.convert("RGB"))
    if alpha_up is None:
        a = np.full(rgb.shape[:2], 255, np.uint8)
    else:
        a = np.asarray(alpha_up.convert("L")).copy()
        a[a < ALPHA_FLOOR] = 0
    return Image.fromarray(np.dstack([rgb, a]), "RGBA")


def classify(img) -> Optional[str]:
    """"gear" (the lane frame atlas): padded with #FF00FF, always by avideo4, whatever the pack's model. Else: which textures the models spoil and Lanczos 4x keeps (measured, rounds 21b/21c); decided from the pixels, on the player's machine.
    "sprite": short side <= 32 px, binary alpha (an effect strip or atlas: the models sink soft gradients, e.g. the hold body).
    "text": <= 256 px, <= 16 colours (4 bits a channel), mostly near-white/black, not opaque, sharp alpha edge.
    "interface": everything else that is not an illustration. Only illustrations go through the model: many colours (>= 300 at
    4 bits a channel) and colourful (mean chroma >= 40: covers, photos, art) or a 128x128 disc (a cover with a few colours: 70-85 % visible). The grey labels on the
    record panel (118 colours) and the result screen's labels (328 colours, grey) were distorted by the model, which is why the rule is "not an illustration" and not a list of text."""
    import numpy as np

    a = np.asarray(img.convert("RGBA")).astype(int)
    alpha, w, h = a[..., 3], img.width, img.height
    vis = alpha > 0
    if not vis.any():
        return None
    if min(w, h) <= 32 and np.isin(alpha, (0, 255)).all():
        return "sprite"
    # of 388 textures from both games only the two gear atlases are padded like this (41 and 51 %)
    if ((a[..., 0] == 255) & (a[..., 1] == 0) & (a[..., 2] == 255) & (alpha == 255)).mean() >= FILLER_MIN:
        return "gear"
    px = a[..., :3][vis]
    ncol = len({tuple(p) for p in (px >> 4)})
    if max(w, h) <= 256 and vis.mean() < 0.9:
        lum = px.mean(1)
        dx = abs(np.diff(alpha, axis=1))
        edge = dx[(alpha[:, 1:] > 0) | (alpha[:, :-1] > 0)]
        if ncol <= 16 and ((lum >= 225) | (lum <= 30)).mean() >= 0.8 and edge.size and edge.mean() >= 30:
            return "text"
    chroma = (px.max(1) - px.min(1)).mean()                   # grey UI panels have little; covers and art have a lot
    if (ncol >= 300 and chroma >= 40) or (w == h == 128 and 0.7 <= vis.mean() <= 0.85):
        return None
    return "interface"


def lanczos(batch: Dict[str, object]) -> Dict[str, object]:
    """The backend for the classes above (same prepared images as the models get)."""
    from PIL import Image
    return {n: im.resize((im.width * SCALE, im.height * SCALE), Image.LANCZOS) for n, im in batch.items()}


# -- upscaling backends: {name: RGB image} -> {name: RGB image, 4x} ------------------------------------

def _low_priority() -> dict:
    """subprocess arguments that start the child at low priority (nice 19, BELOW_NORMAL on Windows)."""
    if sys.platform.startswith("win"):
        return {"creationflags": 0x00004000}
    return {"preexec_fn": lambda: os.nice(19)}


class Ncnn:
    """realesrgan-ncnn-vulkan with realesr-animevideov3, one process per size group (mixed sizes in a batch corrupt
    some outputs; `-j 1:1:1` keeps same-size batches deterministic: measured in the P3 project)."""
    def __init__(self, exe: Path, cancelled: Callable[[], bool] = lambda: False, on_spawn: Optional[Callable] = None):
        self.exe, self.cancelled, self.on_spawn = Path(exe), cancelled, on_spawn   # on_spawn(proc): the auto upscaler can kill it

    def __call__(self, imgs: Dict[str, object]) -> Dict[str, object]:
        from PIL import Image

        groups: Dict[tuple, List[str]] = {}
        for n, im in imgs.items():
            groups.setdefault(im.size, []).append(n)
        out: Dict[str, object] = {}
        with tempfile.TemporaryDirectory(prefix="metro-ncnn-") as td:
            for i, (size, names) in enumerate(groups.items()):
                if self.cancelled():
                    raise Cancelled("cancelled")
                src, dst = Path(td) / f"in{i}", Path(td) / f"out{i}"
                src.mkdir()
                dst.mkdir()
                for n in names:
                    imgs[n].save(src / f"{n}.png")
                cmd = [str(self.exe), "-i", str(src), "-o", str(dst), "-s", str(SCALE), "-n", "realesr-animevideov3",
                       "-j", "1:1:1", "-f", "png"]
                # without the AppImage's library path: with it the system's Vulkan driver does not load (Steam Deck)
                p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True,
                                     env=metro_env.child_env(), **_low_priority())
                if self.on_spawn:
                    self.on_spawn(p)
                try:
                    err = p.communicate(timeout=900)[1]
                except subprocess.TimeoutExpired:
                    p.kill()
                    p.communicate()
                    raise TexPackError(f"{self.exe.name} timed out on {size}")
                for n in names:
                    f = dst / f"{n}.png"
                    if p.returncode != 0 or not f.is_file():
                        raise TexPackError(f"{self.exe.name} failed on {size} (rc={p.returncode}): {(err or '').strip()[-200:]}")
                    with Image.open(f) as im:
                        out[n] = im.convert("RGB")
        return out


class Dat2:
    """4xTextureDAT2_otf through ONNX Runtime: reflected context, padded to a multiple of 32, overlapping tiles."""
    def __init__(self, ort, model: Path, tile: int = 512, cancelled: Callable[[], bool] = lambda: False, threads: int = 0):
        if sys.platform.startswith("linux"):
            try:   # the worker thread and the pool threads it creates run at low priority
                os.setpriority(os.PRIO_PROCESS, 0, 19)
            except OSError:
                pass
        if hasattr(ort, "preload_dlls"):
            try:
                ort.preload_dlls()
            except Exception:
                pass
        ort.set_default_logger_severity(3)   # the ScatterND warnings of the model fire thousands of times
        avail = ort.get_available_providers()
        want = [p for p in ("CUDAExecutionProvider", "ROCMExecutionProvider", "DmlExecutionProvider") if p in avail]
        options = ort.SessionOptions()
        if threads:                  # beside a game: leave it cores, and no thread spinning while idle
            options.intra_op_num_threads = threads
            options.add_session_config_entry("session.intra_op.allow_spinning", "0")
        self.sess = ort.InferenceSession(str(model), sess_options=options, providers=want + ["CPUExecutionProvider"])
        self.ort, self.running = ort, None
        self.provider = self.sess.get_providers()[0]
        self.input = self.sess.get_inputs()[0].name
        self.tile, self.cancelled = tile, cancelled

    def _forward(self, arr):
        import numpy as np
        t = arr.astype(np.float32).transpose(2, 0, 1)[None] / 255.0
        self.running = run = self.ort.RunOptions()
        if self.cancelled():        # after `running` is set: an interrupt from here on reaches this run
            raise Cancelled("cancelled")
        o = np.clip(self.sess.run(None, {self.input: t}, run_options=run)[0][0].transpose(1, 2, 0), 0, 1)
        return (o * 255 + 0.5).astype(np.uint8)

    def _padded(self, arr):
        import numpy as np
        h, w = arr.shape[:2]
        ph, pw = (-(h + 2 * CONTEXT)) % MULTIPLE, (-(w + 2 * CONTEXT)) % MULTIPLE
        p = np.pad(arr, ((CONTEXT, CONTEXT + ph), (CONTEXT, CONTEXT + pw), (0, 0)), mode="symmetric")
        return self._forward(p)[CONTEXT * SCALE:(CONTEXT + h) * SCALE, CONTEXT * SCALE:(CONTEXT + w) * SCALE]

    def run(self, arr):
        import numpy as np
        h, w = arr.shape[:2]
        if h * w <= self.tile * self.tile:
            return self._padded(arr)
        m, s = 16, SCALE   # overlapping tiles: the 16 px margins are thrown away
        out = np.zeros((h * s, w * s, 3), np.uint8)
        for y0 in range(0, h, self.tile):
            for x0 in range(0, w, self.tile):
                y1, x1 = min(y0 + self.tile, h), min(x0 + self.tile, w)
                ya, yb, xa, xb = max(y0 - m, 0), min(y1 + m, h), max(x0 - m, 0), min(x1 + m, w)
                sub = self._padded(arr[ya:yb, xa:xb])
                out[y0 * s:y1 * s, x0 * s:x1 * s] = sub[(y0 - ya) * s:(y1 - ya) * s, (x0 - xa) * s:(x1 - xa) * s]
        return out

    def interrupt(self) -> None:
        """From another thread: the inference in hand stops (it raises)."""
        if self.running is not None:
            self.running.terminate = True

    def __call__(self, imgs: Dict[str, object]) -> Dict[str, object]:
        import numpy as np
        from PIL import Image
        out = {}
        for n, im in imgs.items():
            if self.cancelled():
                raise Cancelled("cancelled")
            out[n] = Image.fromarray(self.run(np.asarray(im.convert("RGB"))), "RGB")
        return out


# -- the pack ----------------------------------------------------------------------------------------

def pack_dir(edata: Path, model: str) -> Path:
    """One pack per model: texpack-<model>/ if there is one, else texpack/ (the first pack, or the player's own files)
    unless another model made it. game/host.c metro_pack_dir is the same rule."""
    first, mine = Path(edata) / PACK_DIR, Path(edata) / f"{PACK_DIR}-{model}"
    if mine.is_dir():
        return mine
    other = None
    try:
        meta = json.loads((first / COMPLETE_MARKER).read_text())
        other = None if meta.get("own") else meta.get("model", DEFAULT_MODEL)
    except (OSError, ValueError, AttributeError):
        try:
            other = (first / BUILDING_MARKER).read_text().strip() or None
        except OSError:
            pass
    return mine if other not in (None, model) else first


def queue_dir(edata: Path) -> Path:
    return Path(edata) / QUEUE_DIR


def queue_count(edata: Path) -> int:
    q = queue_dir(edata)
    return sum(1 for _ in q.glob("*.png")) if q.is_dir() else 0


def pack_textures(edata: Path, model: str) -> int:
    """Distinct textures in the pack (a key with a .png and an .estx counts once)."""
    d = pack_dir(edata, model)
    return len({f.stem for f in d.iterdir() if f.suffix in (".png", ".estx")}) if d.is_dir() else 0


def pack_built(edata: Path, model: str) -> bool:
    return (pack_dir(edata, model) / COMPLETE_MARKER).exists()


def pack_model(edata: Path, model: str) -> str:
    try:
        return json.loads((pack_dir(edata, model) / COMPLETE_MARKER).read_text()).get("model", DEFAULT_MODEL)
    except (OSError, ValueError, AttributeError):
        return DEFAULT_MODEL


def pack_rules(edata: Path, model: str) -> int:
    try:
        return int(json.loads((pack_dir(edata, model) / COMPLETE_MARKER).read_text()).get("rules", 0))
    except (OSError, ValueError, AttributeError, TypeError):
        return 0


def needs_rebuild(edata: Path, model: str) -> bool:
    """This model's pack was made with older sprite/text rules than now: it is replaced, never mixed."""
    return pack_built(edata, model) and not _pack_own(edata, model) and pack_rules(edata, model) != RULES_VERSION


def _pack_own(edata: Path, model: str) -> bool:
    """The pack holds files the player put there before any build: it is never deleted to be rebuilt."""
    try:
        return bool(json.loads((pack_dir(edata, model) / COMPLETE_MARKER).read_text()).get("own"))
    except (OSError, ValueError, AttributeError):
        return False


def pack_building(edata: Path, model: str) -> bool:
    return (pack_dir(edata, model) / BUILDING_MARKER).exists()


def pack_ready(edata: Path, model: str) -> bool:
    """A pack the game can use now: it has textures (built here or put there by the player) and no build is half way."""
    return pack_textures(edata, model) > 0 and not pack_building(edata, model) and not needs_rebuild(edata, model)


def pack_arg(edata: Path, tex_pack: str, model: str) -> str:
    """The `--tex-pack` value. `auto` is on when there is a pack to use. A pack the builder left half way, or made with
    older rules, is not loaded (a folder that does not exist instead: the game then loads nothing; the texqueue is
    still collected)."""
    if tex_pack == "auto":
        if not pack_textures(edata, model):
            return "off"
        tex_pack = "on"
    if tex_pack == "on" and (pack_building(edata, model) or needs_rebuild(edata, model)):
        return str(Path(edata) / DISABLED_DIR)
    return tex_pack


def _in_pack(out: Path, name: str) -> bool:
    return (out / name).exists() or (out / (name[:-4] + ".estx")).exists()


def build_pack(src: Path, out: Path, backend: Callable, cancelled: Callable[[], bool] = lambda: False,
               progress: Callable[[int, int], None] = lambda i, n: None, chunk: int = 48,
               log: Callable[[str], None] = lambda s: None, gear: Optional[Callable] = None) -> int:
    """Upscale every PNG of `src` that `out` lacks (a .png or its .estx) into `out`, `chunk` at a time (each file is
    written atomically, so a cancelled run resumes where it stopped); -> how many were made. Raises Cancelled.
    `gear` upscales the gear atlases; without it they go to Lanczos."""
    from PIL import Image

    out.mkdir(parents=True, exist_ok=True)
    todo = sorted(n for n in os.listdir(src) if n.endswith(".png") and not _in_pack(out, n))
    done, classes = 0, {"sprite": 0, "text": 0, "interface": 0, "gear": 0}
    progress(0, len(todo))
    for i in range(0, len(todo), chunk):
        if cancelled():
            raise Cancelled("cancelled")
        meta, batch, lbatch, gbatch = {}, {}, {}, {}
        for n in todo[i:i + chunk]:
            with Image.open(src / n) as im:
                rgb, alpha, pad = prepare_for_upscale(im)
                meta[n] = (im.width, im.height, pad)
                cls = classify(im)
            dest = (gbatch if cls == "gear" and gear else lbatch) if cls else batch
            if cls:
                classes[cls] += 1
            dest[n] = rgb
            if alpha is not None:
                dest["a_" + n] = alpha
        up = {**(backend(batch) if batch else {}), **(gear(gbatch) if gbatch else {}), **lanczos(lbatch)}
        for n, (w, h, pad) in meta.items():
            final = finish_upscale(up[n], up.get("a_" + n), w, h, SCALE, pad)
            tmp = out / (n + ".part")
            final.save(tmp, format="PNG")
            os.replace(tmp, out / n)
            done += 1
        progress(done, len(todo))
    if done:
        by_gear = classes.pop("gear") if gear else 0
        log(f"{classes['sprite']} sprite, {classes['text']} text and {classes['interface']} interface textures by Lanczos 4x, "
            f"{by_gear} gear by avideo4, {done - sum(classes.values()) - by_gear} (illustrations) by the model")
    return done


def compress_pack(edata: Path, game_exe: Path, log: Callable[[str], None] = lambda s: None, folder: Optional[Path] = None) -> int:
    """Turn the PNG files of the pack into BC7 .estx with the game's own converter (`--compress-textures`, which leaves
    the button-rule textures as PNG); -> how many were converted. x86-64 only (the GPUs there have BC7)."""
    import platform
    d = folder or pack_dir(edata, DEFAULT_MODEL)
    if platform.machine().lower() not in ("x86_64", "amd64") or not d.is_dir():
        return 0
    env = metro_env.child_env()
    env["LD_LIBRARY_PATH"] = os.pathsep.join(x for x in (str(game_exe.parent), env.get("LD_LIBRARY_PATH", "")) if x)
    t0 = time.monotonic()
    stop = threading.Event()
    # BC7 compression prints nothing for minutes: the heartbeat must be time-driven, not keyed off output lines.
    def beat_loop():
        while not stop.wait(2):
            log(f"compressing textures... ({int(time.monotonic() - t0)}s)")

    beat = threading.Thread(target=beat_loop, daemon=True)
    beat.start()
    try:
        r = subprocess.run(metro_env.game_cmd(game_exe, ["--compress-textures", str(d)]), env=env,
                            capture_output=True, text=True, errors="replace", timeout=900)
    except subprocess.TimeoutExpired:
        raise TexPackError("compress: --compress-textures timed out")
    finally:
        stop.set()
        beat.join()
    out = (r.stdout or "") + (r.stderr or "")
    m = re.search(r"compressed (\d+), failed (\d+)", out)
    if r.returncode != 0 or not m:
        raise TexPackError("compress: " + (out.strip()[-200:] or f"exit {r.returncode}"))
    log(f"{m.group(1)} textures compressed (BC7)")
    return int(m.group(1))


# -- dump: the game, headless, along the routes --------------------------------------------------------

def routes_dir(edition: str = metro_edition.DEFAULT) -> Path:
    """The dump routes of an edition: the CE's are in `scripts/dump/`, the others' in `scripts/dump/<key>/`."""
    here = Path(__file__).resolve().parent
    if getattr(sys, "frozen", False):
        base = Path(getattr(sys, "_MEIPASS", here))
        if (base / "dump-routes").exists():
            d = base / "dump-routes"
            return d if edition == metro_edition.DEFAULT else d / edition
    d = here.parent / "scripts" / "dump"
    return d if edition == metro_edition.DEFAULT else d / edition


def read_routes(edition: str = metro_edition.DEFAULT) -> List[Tuple[str, int, str]]:
    """routes.txt: `<name> <frames> [flags]` (a script file <name>.script in the same folder; flags, comma separated: s2 = with the
    Season 2 data, ap = the game's own autoplay on, so a song ends in the Result screen)."""
    out = []
    for ln in (routes_dir(edition) / "routes.txt").read_text().splitlines():
        p = ln.split("#")[0].split()
        if len(p) >= 2:
            out.append((p[0], int(p[1]), p[2] if len(p) > 2 else ""))
    return out


def _link_dir(src: Path, dst: Path) -> None:
    """A link to a folder: a symlink, or a junction on Windows (no privilege needed)."""
    if sys.platform.startswith("win"):
        try:
            os.symlink(src, dst, target_is_directory=True)
            return
        except OSError:
            pass   # fall back to a junction (no privilege needed)
        import _winapi      # the system call itself: no cmd.exe to expand %, & or ^ in the player's paths
        try:
            _winapi.CreateJunction(str(src), str(dst))
        except OSError as e:
            raise TexPackError(f"junction {dst}: {e}") from e
    else:
        os.symlink(src, dst)


def has_save(ms: Path) -> bool:
    return any(ms.glob("PSP/SAVEDATA/*/SD.BIN"))


def scratch_data(edata: Path, scratch: Path, ms: Optional[Path] = None, season2: bool = False) -> Path:
    """A throwaway data root laid out like the player's (`--data <scratch>`): disc and module linked, `ms` COPIED from
    `ms` (default: empty). The routes finish songs, which makes the game write the save: it must be a copy. The player's
    own Season 2 data (ULKS46190DAT) is copied along when `season2`."""
    if scratch.exists():
        shutil.rmtree(scratch, ignore_errors=True)
    scratch.mkdir(parents=True)
    _link_dir(edata / "disc", scratch / "disc")
    _link_dir(edata / "module", scratch / "module")
    if (edata / "disc_lba.txt").exists():
        shutil.copy2(edata / "disc_lba.txt", scratch / "disc_lba.txt")
    if ms is not None and ms.exists():
        shutil.copytree(ms, scratch / "ms")
    else:
        (scratch / "ms").mkdir()
    s2 = edata / "ms" / "PSP" / "SAVEDATA" / "ULKS46190DAT"
    if season2 and s2.is_dir():
        shutil.copytree(s2, scratch / "ms" / "PSP" / "SAVEDATA" / "ULKS46190DAT", dirs_exist_ok=True)
    return scratch


def _run_game(game_exe: Path, scratch: Path, env_extra: dict, frames: int, timeout: int,
              cancelled: Callable[[], bool], log_to: Optional[Path] = None) -> Optional[int]:
    """`log_to`: the game's log goes there (how a route is proved to reach its scenes: [TIME CHECK:...] lines)."""
    env = metro_env.game_env()
    env.update({"SDL_AUDIODRIVER": "dummy", "SDL_VIDEODRIVER": "dummy", "EMOTIONALSENSE_METRO_CRASH": "0",
                # the routes confirm with CIRCLE and the dump must see the disc's own symbols, whatever the player's defaults are
                "EMOTIONALSENSE_METRO_CONFIRM": "circle", "EMOTIONALSENSE_METRO_BUTTONS": "playstation"})
    env.update(env_extra)
    env["LD_LIBRARY_PATH"] = os.pathsep.join(d for d in (str(game_exe.parent), env.get("LD_LIBRARY_PATH", "")) if d)
    cmd = metro_env.game_cmd(game_exe, ["--data", str(scratch), "--renderer", "vulkan", "--internal-scale", "1", "--frames", str(frames),
                                        "--tex-pack", "off", "--tex-filter", "off"])
    if log_to is not None:
        env["EMOTIONALSENSE_METRO_LOG"] = "1"
    err = open(log_to, "wb") if log_to is not None else subprocess.DEVNULL
    t0 = time.time()
    p = subprocess.Popen(cmd, env=env, stdout=subprocess.DEVNULL, stderr=err)
    timed_out = False
    try:
        while p.poll() is None:
            if cancelled():
                p.terminate()
                try:
                    p.wait(10)
                except subprocess.TimeoutExpired:
                    p.kill(); p.wait()
                raise Cancelled("cancelled")
            if time.time() - t0 > timeout:
                p.kill()
                p.wait()
                timed_out = True
                break
            time.sleep(0.5)
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        if log_to is not None:
            err.close()
    return None if timed_out else p.returncode


def dump_workers() -> int:
    """Routes run side by side (about one core each; the game runs in real time, so they do not slow each other).
    METRO_DUMP_JOBS overrides (1 = one after the other)."""
    try:
        n = int(os.environ.get("METRO_DUMP_JOBS", ""))
    except ValueError:
        n = (os.cpu_count() or 4) // 4
    return max(1, min(n, 4))


def dump_textures(edata: Path, game_exe: Path, out: Path,
                  progress: Callable[[float, int, int], None] = lambda f, i, n: None,
                  cancelled: Callable[[], bool] = lambda: False, log: Callable[[str], None] = lambda s: None,
                  timeout: int = 900, workers: Optional[int] = None, edition: str = metro_edition.DEFAULT) -> int:
    """Run every route; -> number of distinct textures in out/all. Finished routes are kept (`<route>/.done`), so a
    cancelled run continues where it stopped. The `boot` route runs on an empty save and leaves the profile the other
    routes start from (the player's own save is never used or touched)."""
    from concurrent.futures import ThreadPoolExecutor, as_completed

    routes = read_routes(edition)
    out.mkdir(parents=True, exist_ok=True)
    base_ms = out / ".profile-ms"

    def one(name: str, frames: int, flag: str) -> None:
        if cancelled():
            raise Cancelled("cancelled")
        scratch = scratch_data(edata, out / (".scratch-" + name), ms=None if name == PROFILE_ROUTE else base_ms,
                               season2="s2" in flag)
        try:
            rdir = out / name
            shutil.rmtree(rdir, ignore_errors=True)
            rdir.mkdir(parents=True)
            log(f"route {name} ({frames} frames)")
            scene_log = out / (name + ".log") if os.environ.get("METRO_DUMP_LOG") else None
            rc = _run_game(game_exe, scratch, {"EMOTIONALSENSE_METRO_TEX_DUMP": str(rdir),
                                               "EMOTIONALSENSE_METRO_AUTOPLAY": "1" if "ap" in flag else "0",
                                               "EMOTIONALSENSE_METRO_SCRIPT": "@" + str(routes_dir(edition) / (name + ".script"))},
                           frames, timeout, cancelled, scene_log)
            if rc is None:
                raise TexPackError(f"route {name}: timeout ({timeout} s)")
            if name == PROFILE_ROUTE:
                if not has_save(scratch / "ms"):
                    raise TexPackError("the game did not register a profile (is there a Vulkan device?)")
                shutil.rmtree(base_ms, ignore_errors=True)
                shutil.copytree(scratch / "ms", base_ms)
            if not any(rdir.glob("*.png")):
                log(f"route {name}: no textures (exit {rc})")
            (rdir / ".done").write_text("ok\n")
        finally:
            shutil.rmtree(scratch, ignore_errors=True)

    todo = [r for r in routes if not (out / r[0] / ".done").exists()]
    done = len(routes) - len(todo)
    progress(done / len(routes), done, len(routes))
    if any(r[0] == PROFILE_ROUTE for r in todo) or not base_ms.exists():
        one(*[r for r in routes if r[0] == PROFILE_ROUTE][0])     # the profile first, alone
        todo = [r for r in todo if r[0] != PROFILE_ROUTE]
        done = len(routes) - len(todo)
        progress(done / len(routes), done, len(routes))
    todo.sort(key=lambda r: -r[1])   # the longest first, so the last one running is a short one
    with ThreadPoolExecutor(max_workers=workers or dump_workers()) as pool:
        futs = [pool.submit(one, *r) for r in todo]
        try:
            for fut in as_completed(futs):
                fut.result()
                done += 1
                progress(done / len(routes), done, len(routes))
        except BaseException:
            for f in futs:
                f.cancel()
            raise
    progress(1.0, len(routes), len(routes))
    return merge_dump(out, [n for n, _, _ in routes])


def merge_dump(out: Path, names: List[str]) -> int:
    """The union of the routes' PNGs in out/all (one file per content key)."""
    allp = out / "all"
    allp.mkdir(exist_ok=True)
    for name in names:
        for f in sorted((out / name).glob("*.png")):
            dst = allp / f.name
            if not dst.exists():
                try:
                    os.link(f, dst)
                except OSError:
                    shutil.copy2(f, dst)
    return sum(1 for _ in allp.glob("*.png"))


# -- the job: tools -> dump -> build -> BC7 -----------------------------------------------------------

class Job:
    WEIGHT = {"tools": 0.05, "dump": 0.45, "build": 0.50}

    def __init__(self, edata: Path, game_exe: Path, model: str = DEFAULT_MODEL,
                 progress: Callable[[float], None] = lambda f: None,
                 step: Callable[[str], None] = lambda s: None,
                 cancelled: Callable[[], bool] = lambda: False,
                 log: Callable[[str], None] = lambda s: None, edition: str = metro_edition.DEFAULT):
        if "texpack_build" in metro_edition.unavailable(edition):
            raise TexPackError(f"the texture pack is not available yet for {metro_edition.EDITIONS[edition].title}")
        if model not in TEX_MODELS:
            raise TexPackError(f"unknown model '{model}' (expected one of {TEX_MODELS})")
        self.edata, self.game_exe, self.model, self.edition = Path(edata), Path(game_exe), model, edition
        self.progress, self.step, self.cancelled, self.log = progress, step, cancelled, log

    def _frac(self, name: str, f: float) -> None:
        base = 0.0
        for k, w in self.WEIGHT.items():
            if k == name:
                break
            base += w
        self.progress(base + self.WEIGHT[name] * max(0.0, min(1.0, f)))

    def _backend(self) -> Callable:
        if self.model == "avideo4":
            tools = dl.ensure_tools(self.edata, lambda f: self._frac("tools", f), self.cancelled, self.log, "avideo4")
            return Ncnn(tools["realesrgan"], self.cancelled)
        ort = dl.ensure_ort(self.edata, lambda f: self._frac("tools", f * 0.5), self.cancelled, self.log)
        if dl.cuda_hint():
            self.log(dl.CUDA_HINT)
        weights = dl.ensure_model(self.edata, lambda f: self._frac("tools", 0.5 + f * 0.5), self.cancelled)
        return Dat2(ort, weights, cancelled=self.cancelled)

    def _gear(self, backend: Callable) -> Callable:
        if self.model == "avideo4":
            return backend
        return Ncnn(dl.ensure_tools(self.edata, lambda f: None, self.cancelled, self.log, "avideo4")["realesrgan"], self.cancelled)

    def _build(self, src: Path, backend: Callable) -> int:
        m = self.model
        p = pack_dir(self.edata, m)
        # textures already there with no marker of ours were put there by the player
        own = _pack_own(self.edata, m) or (not pack_built(self.edata, m) and not pack_building(self.edata, m) and pack_textures(self.edata, m) > 0)
        p.mkdir(parents=True, exist_ok=True)
        (p / BUILDING_MARKER).write_text(m)
        (p / COMPLETE_MARKER).unlink(missing_ok=True)
        n = build_pack(src, p, backend, self.cancelled, lambda i, t: self._frac("build", i / max(t, 1) * 0.9), log=self.log,
                       gear=self._gear(backend))
        compress_pack(self.edata, self.game_exe, self.log, folder=p)
        (p / COMPLETE_MARKER).write_text(json.dumps({"textures": pack_textures(self.edata, m), "model": self.model, "rules": RULES_VERSION, "own": own}) + "\n")
        (p / BUILDING_MARKER).unlink(missing_ok=True)
        return n

    def run(self) -> int:
        """The whole pack from the disc: -> number of textures collected."""
        if needs_rebuild(self.edata, self.model):          # older rules made this model's pack: start it over
            self.log(f"the {self.model} pack was made with older rules: rebuilding it")
            shutil.rmtree(pack_dir(self.edata, self.model), ignore_errors=True)
        self.step("tools")
        backend = self._backend()
        self.step("dump")
        root = self.edata / "texdump"
        n = dump_textures(self.edata, self.game_exe, root, lambda f, i, t: self._frac("dump", f), self.cancelled, self.log,
                          edition=self.edition)
        if n == 0:
            raise TexPackError("the game produced no textures (is there a Vulkan device?)")
        self.log(f"{n} textures collected")
        self.step("build")
        self._build(root / "all", backend)
        self.progress(1.0)
        return n

    def run_queue(self) -> int:
        """Upscale the textures the game queued (<data>/texqueue) into the chosen model's pack, then empty the queue."""
        q = queue_dir(self.edata)
        if not queue_count(self.edata):
            return 0
        self.WEIGHT = {"tools": 0.05, "dump": 0.0, "build": 0.95}
        self.step("tools")
        backend = self._backend()
        self.step("build")
        n = self._build(q, backend)
        for f in q.glob("*.png"):                      # everything in the queue is in the pack now
            if _in_pack(pack_dir(self.edata, self.model), f.name):
                f.unlink()
        self.progress(1.0)
        return n


def dump_estimate_text(model: str) -> str:
    """For the build screen: what will be downloaded and how long it takes ("about")."""
    return (f"{dl.download_size_mb(model)} MB to download, about {dl.estimate_minutes(model)} min"
            + ("" if model == "avideo4" or dl.uses_gpu(model) else " (CPU)"))


# -- upscale new textures while the game runs (Round 28; ported from the P3 launcher) -------------------------

AUTO_ENV = "EMOTIONALSENSE_METRO_TEXPACK_AUTO"
STAGE_DIR, BATCH_DIR = "texstage", "texbatch"       # inside the edition data: the finished files, and the copies being upscaled
ADDED_MARKER = ".added"                             # inside texpack/: its content changes when files were added (the engine reloads)
SCENE_FILE, STATUS_FILE = ".scene", ".status"       # inside texqueue/: the game writes the first (on a change), the launcher the second


def auto_wanted(edata: Path, cfg: dict) -> bool:
    """Only with the pack on (a stock folder, never a hand-chosen one), the chosen model's pack built, and the option on. Either model: nothing runs during a song."""
    v = os.environ.get(AUTO_ENV) or str(cfg.get("texpack_auto", "on"))
    return ("texpack_auto" not in metro_edition.unavailable(cfg.get("edition", metro_edition.DEFAULT)) and v == "on" and cfg.get("tex_pack", "auto") in ("on", "auto")
            and pack_built(edata, cfg.get("tex_model", DEFAULT_MODEL)) and not needs_rebuild(edata, cfg.get("tex_model", DEFAULT_MODEL)))


def tools_ready(edata: Path, model: str = DEFAULT_MODEL) -> bool:
    """Everything the model needs is on disk: the background upscaler never downloads."""
    key = dl.platform_key()
    if not key:
        return False
    tools = Path(edata) / "tools"
    if model == "avideo4":
        return all((tools / t.exe).exists() and (tools / t.models).exists() for t in dl.tools_for(key, model))
    if not dl.dat2_weights(edata).is_file():
        return False
    if os.environ.get("METRO_ORT_PATH"):
        return True
    try:
        return (dl.ort_dir(edata) / "onnxruntime").is_dir()
    except TexPackError:             # no runtime for this Python: a game still has to start
        return False


def ensure_tools_present(edata: Path) -> Dict[str, Path]:
    """The avideo4 tools if they are on disk (never downloads)."""
    return {t.name: Path(edata) / "tools" / t.exe for t in dl.tools_for(dl.platform_key(), "avideo4")}


def bump_added(edata: Path, model: str = DEFAULT_MODEL) -> None:
    """Tell a running game that files were added: the marker's content changes (a counter), written beside it and renamed."""
    m = pack_dir(edata, model) / ADDED_MARKER
    try:
        n = int(m.read_text().strip() or 0)
    except (OSError, ValueError):
        n = 0
    write_atomic(m, f"{n + 1}\n")


def write_atomic(path: Path, text: str) -> None:
    tmp = path.with_name(path.name + ".part")
    tmp.write_text(text)
    os.replace(tmp, path)


def game_in_match(edata: Path) -> bool:
    """The game says it is in a song (MainGame) in <data>/texqueue/.scene: `play`, or `out` for menus and the song list.
    No file (the game has not said yet) counts as outside."""
    try:
        return (queue_dir(edata) / SCENE_FILE).read_text().split()[0] == "play"
    except (OSError, IndexError):
        return False


class AutoUpscaler(threading.Thread):
    """While the game runs, and only outside a song (the game says so in texqueue/.scene): look at <data>/texqueue and upscale what
    the game queued with the chosen model, a few files at a time (dat2, seconds each on a CPU: one, so what is done is kept), at low priority, into a staging folder, then move the finished files into the pack
    (rename: the game never sees half a file) and bump `.added`. A song that starts in the middle of a batch kills the upscaler
    process: the files stay queued, nothing partial enters the pack, and the work resumes when the song is over (at once, not
    after `period`). Progress goes to texqueue/.status for the game's notice (`run <n left> <seq>`, `done <n made> <seq>`,
    `idle 0 <seq>`). `stop()` (the game ended) cuts the batch in hand short and ends."""

    def __init__(self, edata: Path, game_exe: Optional[Path], cfg: dict, period: float = 30.0, batch: int = 8, min_age: float = 3.0,
                 log: Callable[[str], None] = lambda s: None, tick: float = 1.0, boot_wait: Optional[float] = None,
                 others: tuple = ()):
        super().__init__(daemon=True, name="texpack-auto")
        self.edata, self.game_exe, self.cfg, self.period, self.batch, self.min_age, self.log, self.tick = \
            Path(edata), game_exe, cfg, period, batch, min_age, log, tick
        self.games = [(self.edata, game_exe), *others]    # (edition data, its game): every queue served; edata is the current one
        self.halt = threading.Event()
        self.abort = threading.Event()                    # a song began: the batch in hand is cut short
        self.lock = threading.Lock()
        self.child: Optional[subprocess.Popen] = None
        self.model = cfg.get("tex_model", DEFAULT_MODEL)
        if self.model != "avideo4":
            self.batch = 1
        self.dat2: Optional[Dat2] = None
        self.done = 0
        self.seq = 0
        self.was_play = False
        self.boot_wait = period if boot_wait is None else boot_wait

    def stop(self, wait: float = 60.0) -> None:
        """The game is over: halt, and cut a batch in hand short (its files stay queued for the next session)."""
        self.halt.set()
        self.interrupt()
        if self.is_alive():
            self.join(wait)

    def note(self, msg: str) -> None:
        self.log(f"{time.strftime('%H:%M:%S')} auto upscale: {msg}")

    def status(self, state: str, n: int = 0) -> None:
        self.seq += 1
        for edata, _ in self.games:                       # whichever game is on screen reads its own
            try:
                write_atomic(queue_dir(edata) / STATUS_FILE, f"{state} {n} {self.seq}\n")
            except OSError:
                pass

    def _playing(self) -> bool:
        return any(game_in_match(e) for e, _ in self.games)

    def in_match(self) -> bool:
        p = self._playing()
        if p != self.was_play:
            self.note("song started" if p else "song over")
        self.was_play = p
        return p

    def spawned(self, proc: subprocess.Popen) -> None:
        with self.lock:
            self.child = proc
            if self.abort.is_set():
                proc.kill()

    def interrupt(self) -> None:
        with self.lock:
            self.abort.set()
            if self.child is not None and self.child.poll() is None:
                self.child.kill()
            if self.dat2 is not None:
                self.dat2.interrupt()

    def pending(self) -> List[Path]:
        """The queued files of the first game that has any; that game becomes the current one."""
        for self.edata, self.game_exe in self.games:
            files = self._queued()
            if files:
                return files
        return []

    def _queued(self) -> List[Path]:
        q, pack, now = queue_dir(self.edata), pack_dir(self.edata, self.model), time.time()
        out = []
        for f in sorted(q.glob("*.png")) if q.is_dir() else []:
            if _in_pack(pack, f.name):
                f.unlink(missing_ok=True)                  # already in the pack
            elif now - f.stat().st_mtime >= self.min_age:   # the game may still be writing it
                out.append(f)
        return out

    def _watch(self, finished: threading.Event) -> None:
        while not finished.wait(min(self.tick, 0.1)):     # a tiny file read: the tool is gone a tenth of a second after the song began
            if self._playing():
                self.interrupt()
                return

    def process(self, files: List[Path]) -> int:
        """One batch: upscale into <data>/texstage, move into the pack, bump .added, drop them from the queue.
        Raises Cancelled when a song interrupted it (the files are still queued, the pack untouched)."""
        stage, batch, pack = self.edata / STAGE_DIR, self.edata / BATCH_DIR, pack_dir(self.edata, self.model)
        for d in (stage, batch):
            shutil.rmtree(d, ignore_errors=True)
        batch.mkdir(parents=True)
        finished = threading.Event()
        watcher = threading.Thread(target=self._watch, args=(finished,), daemon=True, name="texpack-watch")
        self.abort.clear()
        self.child = None
        try:
            for f in files:
                shutil.copy2(f, batch / f.name)
            watcher.start()
            try:
                backend = self._backend()
                build_pack(batch, stage, backend, self.abort.is_set, gear=self._gear(backend))
            except Exception:
                if self.abort.is_set():                    # the tool was killed or the inference stopped: not a failure
                    raise Cancelled("a song started")
                raise
            if self.abort.is_set():
                raise Cancelled("a song started")
            if self.game_exe is not None:
                compress_pack(self.edata, self.game_exe, self.log, folder=stage)
            moved = 0
            for g in sorted(stage.iterdir(), key=lambda p: p.suffix != ".estx"):   # .estx first: a key with both uses it
                if g.suffix in (".png", ".estx"):
                    os.replace(g, pack / g.name)
                    moved += 1
            for f in files:
                f.unlink(missing_ok=True)
            if moved:
                try:
                    (pack / COMPLETE_MARKER).write_text(json.dumps({"textures": pack_textures(self.edata, self.model), "model": self.model,
                                                                    "rules": RULES_VERSION, "own": _pack_own(self.edata, self.model)}) + "\n")
                except OSError:
                    pass
                bump_added(self.edata, self.model)
            return moved
        finally:
            finished.set()
            if watcher.is_alive():
                watcher.join(5)
            for d in (stage, batch):
                shutil.rmtree(d, ignore_errors=True)

    def _gear(self, backend: Callable) -> Optional[Callable]:
        if self.model == "avideo4":
            return backend
        if not tools_ready(self.edata, "avideo4"):      # never downloads: a pack build fetches it
            return None
        return Ncnn(ensure_tools_present(self.edata)["realesrgan"], self.abort.is_set, self.spawned)

    def _backend(self) -> Callable:
        if self.model == "avideo4":
            return Ncnn(ensure_tools_present(self.edata)["realesrgan"], self.abort.is_set, self.spawned)
        if self.dat2 is None:            # kept for the session: loading it takes seconds
            self.dat2 = Dat2(dl.ensure_ort(self.edata), dl.dat2_weights(self.edata), cancelled=self.abort.is_set,
                             threads=max(1, (os.cpu_count() or 2) // 2))
        return self.dat2

    def _wait(self, seconds: float) -> None:
        """Sleep up to `seconds` in ticks; return early when the game leaves a song (work may be waiting) or stops."""
        end = time.time() + seconds
        while not self.halt.is_set() and time.time() < end:
            was = self.was_play
            if self.halt.wait(self.tick):
                return
            if self.in_match() is False and was:
                return

    def run(self) -> None:
        try:
            if sys.platform.startswith("win"):
                import ctypes
                ctypes.windll.kernel32.SetThreadPriority(ctypes.windll.kernel32.GetCurrentThread(), -1)
            else:
                os.nice(19)                               # Linux: this thread (and what it starts) only
        except Exception:                                 # noqa: BLE001  priority is a courtesy
            pass
        fails, burst = 0, 0
        self.halt.wait(self.boot_wait)                    # not while the game boots: the first seconds lose frames
        while not self.halt.is_set():
            if self.in_match():                           # never upscale during a song
                self.halt.wait(self.tick)
                continue
            files = self.pending()
            if files:
                self.status("run", len(files))
                self.note(f"batch start, {min(len(files), self.batch)} of {len(files)} queued")
                try:
                    n = self.process(files[:self.batch])
                    self.done += n
                    burst += n
                    fails = 0
                    self.note(f"batch end, {n} textures")
                except Cancelled:                         # a song began: the queue is intact, resume after it
                    self.note("batch interrupted by a song, files stay queued")
                    self.status("idle")
                    burst = 0
                except Exception as e:                    # noqa: BLE001  never take the game down; stop after 3 in a row
                    fails += 1
                    self.log(f"auto upscale: {e}")
                    if fails >= 3:
                        self.status("idle")
                        return
                continue                                  # more may be waiting: no sleep between batches
            if burst:
                self.status("done", burst)
                burst = 0
            self._wait(self.period)


def start_auto(edata: Path, game_exe: Path, cfg: dict, log: Callable[[str], None] = lambda s: None,
               others: tuple = ()) -> Optional[AutoUpscaler]:
    """Start the background upscaler beside a game that is starting, or None when it is not wanted (or nothing to use).
    A scene/status file left by a game that crashed is cleared first (it would say `play` to nobody)."""
    games = [(Path(edata), game_exe), *others]
    model = cfg.get("tex_model", DEFAULT_MODEL)
    for e, _ in games:
        for f in (SCENE_FILE, STATUS_FILE):
            (queue_dir(e) / f).unlink(missing_ok=True)
    wanted = [(e, x) for e, x in games if auto_wanted(e, cfg) and tools_ready(e, model)]
    if len(wanted) < len(games):    # a game without a pack never says it is in a song: serve only the one being started
        wanted = [g for g in wanted if g[0] == Path(edata)]
    if not wanted:
        return None
    for e, _ in wanted:             # a batch cut short by a crash
        shutil.rmtree(e / STAGE_DIR, ignore_errors=True)
        shutil.rmtree(e / BATCH_DIR, ignore_errors=True)
    u = AutoUpscaler(wanted[0][0], wanted[0][1], cfg, log=log, others=tuple(wanted[1:]))
    u.start()
    return u
