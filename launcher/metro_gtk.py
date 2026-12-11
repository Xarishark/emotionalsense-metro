"""GTK 3 desktop launcher for EmotionalSense-Metro (CE-KR).

Exposes only options currently supported by `game/host.c`:
  renderer, window scale, internal scale, fullscreen mode, verbose log, perf metrics, audio trace.
"""

from __future__ import annotations

import os
import subprocess
import sys
import threading
from pathlib import Path
from typing import Optional

import metro_config
import metro_edition
import metro_pipeline
import metro_texdl
import metro_texpack


def _open_folder(path: Path) -> None:
    path.mkdir(parents=True, exist_ok=True)
    if sys.platform.startswith("win"):
        os.startfile(str(path))  # type: ignore[attr-defined]
    elif sys.platform == "darwin":
        subprocess.Popen(["open", str(path)])
    else:
        subprocess.Popen(["xdg-open", str(path)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def run_gtk(data_dir: Path, initial_iso: Optional[Path] = None, jobs: Optional[int] = None) -> int:
    try:
        import gi  # type: ignore
        gi.require_version("Gtk", "3.0")
        from gi.repository import GLib, Gtk  # type: ignore
    except Exception as e:
        print(f"GTK 3 is not available ({e}). Use CLI mode (--help).", file=sys.stderr)
        return 1

    class MetroWindow(Gtk.Window):
        def __init__(self) -> None:
            super().__init__(title=f"EmotionalSense-Metro {metro_pipeline.VERSION}")
            self.set_default_size(720, 560)
            self.set_border_width(12)
            self.data_dir = Path(data_dir)
            self.cfg = metro_config.load_config(self.data_dir)
            self.jobs = jobs or (os.cpu_count() or 4)
            self._cancel = threading.Event()
            self._worker: Optional[threading.Thread] = None

            root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
            self.add(root)

            # Disc image + data dir
            grid = Gtk.Grid(column_spacing=8, row_spacing=6)
            root.pack_start(grid, False, False, 0)

            grid.attach(Gtk.Label(label="Disc image (ISO/CHD/CSO/ZSO):", xalign=0), 0, 0, 1, 1)
            self.iso_entry = Gtk.Entry()
            self.iso_entry.set_hexpand(True)
            if initial_iso:
                self.iso_entry.set_text(str(initial_iso))
            grid.attach(self.iso_entry, 1, 0, 1, 1)
            btn_iso = Gtk.Button(label="Browse...")
            btn_iso.connect("clicked", self._pick_iso)
            grid.attach(btn_iso, 2, 0, 1, 1)

            grid.attach(Gtk.Label(label="Data directory:", xalign=0), 0, 1, 1, 1)
            self.data_entry = Gtk.Entry()
            self.data_entry.set_hexpand(True)
            self.data_entry.set_text(str(self.data_dir))
            self.data_entry.connect("changed", self._on_data_changed)
            grid.attach(self.data_entry, 1, 1, 1, 1)
            btn_open = Gtk.Button(label="Open folder")
            btn_open.connect("clicked", lambda *_: _open_folder(self._current_data()))
            grid.attach(btn_open, 2, 1, 1, 1)

            # Host options frame (only options supported by game/host.c)
            frame = Gtk.Frame(label="Host options (CE-KR / ULKS-46190)")
            root.pack_start(frame, False, False, 0)
            opt = Gtk.Grid(column_spacing=12, row_spacing=6, border_width=8)
            frame.add(opt)

            opt.attach(Gtk.Label(label="Renderer:", xalign=0), 0, 0, 1, 1)
            self.renderer_cb = Gtk.ComboBoxText()
            for r in metro_config.RENDERER_VALUES:
                self.renderer_cb.append(r, r)
            self.renderer_cb.set_active_id(self.cfg["renderer"])
            self.renderer_cb.connect("changed", self._save_opts)
            opt.attach(self.renderer_cb, 1, 0, 1, 1)

            opt.attach(Gtk.Label(label="Internal scale:", xalign=0), 2, 0, 1, 1)
            self.iscale_cb = Gtk.ComboBoxText()
            for n in range(1, 9):
                self.iscale_cb.append(str(n), f"{n}x")
            self.iscale_cb.set_active_id(str(self.cfg["internal_scale"]))
            self.iscale_cb.connect("changed", self._save_opts)
            opt.attach(self.iscale_cb, 3, 0, 1, 1)

            opt.attach(Gtk.Label(label="Window scale:", xalign=0), 0, 1, 1, 1)
            self.scale_cb = Gtk.ComboBoxText()
            self.scale_cb.append("0", "auto")
            for n in range(1, 5):
                self.scale_cb.append(str(n), f"{n}x")
            self.scale_cb.set_active_id(str(self.cfg["scale"]))
            self.scale_cb.connect("changed", self._save_opts)
            opt.attach(self.scale_cb, 1, 1, 1, 1)

            opt.attach(Gtk.Label(label="Window mode:", xalign=0), 2, 1, 1, 1)
            self.fs_cb = Gtk.ComboBoxText()
            self.fs_cb.append("auto", "Remember last")
            self.fs_cb.append("0", "Windowed")
            self.fs_cb.append("1", "Fullscreen")
            self.fs_cb.set_active_id(str(self.cfg["fullscreen"]))
            self.fs_cb.connect("changed", self._save_opts)
            opt.attach(self.fs_cb, 3, 1, 1, 1)

            self.verbose_chk = Gtk.CheckButton(label="Verbose log (--verbose)")
            self.verbose_chk.set_active(bool(self.cfg["verbose"]))
            self.verbose_chk.connect("toggled", self._save_opts)
            opt.attach(self.verbose_chk, 0, 2, 2, 1)

            self.perf_chk = Gtk.CheckButton(label="Performance metrics (PERF)")
            self.perf_chk.set_active(bool(self.cfg["perf"]))
            self.perf_chk.connect("toggled", self._save_opts)
            opt.attach(self.perf_chk, 2, 2, 1, 1)

            self.audio_chk = Gtk.CheckButton(label="Trace audio")
            self.audio_chk.set_active(bool(self.cfg["trace_audio"]))
            self.audio_chk.connect("toggled", self._save_opts)
            opt.attach(self.audio_chk, 3, 2, 1, 1)

            # Respect options (default: original; Club Tour always original)
            respect_tips = {
                "speed": ("Speed:", "Auto Velocity: lane speed normalized by song BPM, adjusted in 0.1 steps with L/R."),
                "fever": ("Fever:", "Auto Fever: Fever starts by itself and never speeds up the lanes."),
                "score": ("Score:", "Respect score: 1,000,000-point scale shown on the result screen."),
            }
            self.respect_cb = {}
            for i, (key, (label, tip)) in enumerate(respect_tips.items()):
                lbl = Gtk.Label(label=label, xalign=0)
                cb = Gtk.ComboBoxText()
                for v in metro_config.RESPECT_VALUES:
                    cb.append(v, v)
                cb.set_active_id(self.cfg[key])
                cb.connect("changed", self._save_opts)
                lbl.set_tooltip_text(tip)
                cb.set_tooltip_text(tip)
                opt.attach(lbl, 0 if i % 2 == 0 else 2, 3 + i // 2, 1, 1)
                opt.attach(cb, 1 if i % 2 == 0 else 3, 3 + i // 2, 1, 1)
                self.respect_cb[key] = cb

            self.unlock_chk = Gtk.CheckButton(label="Unlock all songs & items")
            self.unlock_chk.set_active(self.cfg.get("unlock_all", "on") == "on")
            self.unlock_chk.set_tooltip_text(
                "Unlock all songs, modes, gears, notes, characters, gallery and OSTs (default: on). "
                "Only unlocks locked entries so existing SD.BIN records are preserved."
            )
            self.unlock_chk.connect("toggled", self._save_opts)
            opt.attach(self.unlock_chk, 2, 4, 2, 1)

            btn_lbl = Gtk.Label(label="Buttons:", xalign=0)
            self.buttons_cb = Gtk.ComboBoxText()
            for v in metro_config.BUTTONS_VALUES:
                self.buttons_cb.append(v, v)
            self.buttons_cb.set_active_id(self.cfg.get("buttons", "auto"))
            self.buttons_cb.connect("changed", self._save_opts)
            btn_tip = ("Button prompts in menus (Vulkan only; software renderer shows PlayStation icons). auto follows the controller you used last "
                       "(Xbox, PlayStation, Switch, Steam Deck; keyboard keeps the current one; starts as PlayStation).")
            btn_lbl.set_tooltip_text(btn_tip)
            self.buttons_cb.set_tooltip_text(btn_tip)
            opt.attach(btn_lbl, 0, 5, 1, 1)
            opt.attach(self.buttons_cb, 1, 5, 1, 1)

            cfm_lbl = Gtk.Label(label="Confirm:", xalign=0)
            self.confirm_cb = Gtk.ComboBoxText()
            for v in metro_config.CONFIRM_VALUES:
                self.confirm_cb.append(v, v)
            self.confirm_cb.set_active_id(self.cfg.get("confirm", "original"))
            self.confirm_cb.connect("changed", self._save_opts)
            cfm_tip = "Menu confirm button: original (Circle) or cross (Cross confirms outside active songs)."
            cfm_lbl.set_tooltip_text(cfm_tip)
            self.confirm_cb.set_tooltip_text(cfm_tip)
            opt.attach(cfm_lbl, 2, 5, 1, 1)
            opt.attach(self.confirm_cb, 3, 5, 1, 1)

            hfps_lbl = Gtk.Label(label="High FPS:", xalign=0)
            self.hfps_cb = Gtk.ComboBoxText()
            for v in metro_config.HIGH_FPS_VALUES:
                self.hfps_cb.append(v, v)
            cur_hfps = str(self.cfg.get("high_fps", "auto"))
            if cur_hfps not in metro_config.HIGH_FPS_VALUES:
                self.hfps_cb.append(cur_hfps, cur_hfps)
            self.hfps_cb.set_active_id(cur_hfps)
            self.hfps_cb.connect("changed", self._save_opts)
            hfps_tip = "High-FPS note extrapolation (Vulkan): auto (on for fixed refresh > 62 Hz), off, on, or target Hz."
            hfps_lbl.set_tooltip_text(hfps_tip)
            self.hfps_cb.set_tooltip_text(hfps_tip)
            opt.attach(hfps_lbl, 0, 6, 1, 1)
            opt.attach(self.hfps_cb, 1, 6, 1, 1)

            tp_lbl = Gtk.Label(label="Tex pack:", xalign=0)
            self.texpack_cb = Gtk.ComboBoxText()
            for v in metro_config.TEX_PACK_VALUES:
                self.texpack_cb.append(v, v)
            cur_tp = str(self.cfg.get("tex_pack", "off"))
            if cur_tp not in metro_config.TEX_PACK_VALUES:
                self.texpack_cb.append(cur_tp, cur_tp)
            self.texpack_cb.set_active_id(cur_tp)
            self.texpack_cb.connect("changed", self._save_opts)
            tp_tip = "Load AI-upscaled textures from <data>/texpack/ and capture missing ones into <data>/texqueue/ (Vulkan)."
            tp_lbl.set_tooltip_text(tp_tip)
            self.texpack_cb.set_tooltip_text(tp_tip)
            opt.attach(tp_lbl, 2, 6, 1, 1)
            opt.attach(self.texpack_cb, 3, 6, 1, 1)

            tf_lbl = Gtk.Label(label="Tex filter:", xalign=0)
            self.texfilter_cb = Gtk.ComboBoxText()
            for v in metro_config.TEX_FILTER_VALUES:
                self.texfilter_cb.append(v, v)
            self.texfilter_cb.set_active_id(str(self.cfg.get("tex_filter", "off")))
            self.texfilter_cb.connect("changed", self._save_opts)
            tf_tip = "Real-time 4x texture filter when no pack entry exists (Vulkan only; default: off)."
            tf_lbl.set_tooltip_text(tf_tip)
            self.texfilter_cb.set_tooltip_text(tf_tip)
            opt.attach(tf_lbl, 0, 7, 1, 1)
            opt.attach(self.texfilter_cb, 1, 7, 1, 1)

            tm_lbl = Gtk.Label(label="AI model:", xalign=0)
            self.texmodel_cb = Gtk.ComboBoxText()
            for v in metro_config.TEX_MODEL_VALUES:
                self.texmodel_cb.append(v, v)
            self.texmodel_cb.set_active_id(str(self.cfg.get("tex_model", "avideo4")))
            self.texmodel_cb.connect("changed", self._save_opts)
            tm_tip = "Open-source upscaling model for the texture pack: avideo4 (BSD-3, any Vulkan GPU, default) or dat2 (CC BY 4.0, CUDA/DirectML, else a slow CPU run). Changing it replaces the pack."
            tm_lbl.set_tooltip_text(tm_tip)
            self.texmodel_cb.set_tooltip_text(tm_tip)
            opt.attach(tm_lbl, 2, 7, 1, 1)
            opt.attach(self.texmodel_cb, 3, 7, 1, 1)

            ab_lbl = Gtk.Label(label="Audio buf:", xalign=0)
            self.audiobuf_cb = Gtk.ComboBoxText()
            for v in metro_config.AUDIO_BUF_VALUES:
                self.audiobuf_cb.append(v, v)
            cur_ab = str(self.cfg.get("audio_buf", "auto"))
            if cur_ab not in metro_config.AUDIO_BUF_VALUES:
                self.audiobuf_cb.append(cur_ab, cur_ab)
            self.audiobuf_cb.set_active_id(cur_ab)
            self.audiobuf_cb.connect("changed", self._save_opts)
            ab_tip = "Audio prefill/device buffer: auto (32 ms, 512 samples on desktop), low (16 ms), normal (32 ms), high (40 ms), or 5..100 ms. Lower reduces latency; raise if crackling."
            ab_lbl.set_tooltip_text(ab_tip)
            self.audiobuf_cb.set_tooltip_text(ab_tip)
            opt.attach(ab_lbl, 0, 8, 1, 1)
            opt.attach(self.audiobuf_cb, 1, 8, 1, 1)

            ao_lbl = Gtk.Label(label="Audio offset (ms):", xalign=0)
            self.audiooff_sp = Gtk.SpinButton.new_with_range(*metro_config.AUDIO_OFFSET_RANGE, 1)
            self.audiooff_sp.set_value(int(self.cfg.get("audio_offset", 0)))
            self.audiooff_sp.connect("value-changed", self._save_opts)
            ao_tip = "Delays the notes and the judgement against the music, in ms (-200..200, default 0). Positive when the sound reaches your ears late (notes look early), negative for the opposite. Start around the audio latency, e.g. 40-50."
            ao_lbl.set_tooltip_text(ao_tip)
            self.audiooff_sp.set_tooltip_text(ao_tip)
            opt.attach(ao_lbl, 2, 8, 1, 1)
            opt.attach(self.audiooff_sp, 3, 8, 1, 1)

            att = Gtk.Label(label="Texture models: " + metro_texdl.ATTRIBUTION, xalign=0, wrap=True)
            att.get_style_context().add_class("dim-label")
            opt.attach(att, 0, 9, 4, 1)

            # Action buttons
            bar = Gtk.Box(spacing=8)
            root.pack_start(bar, False, False, 0)
            self.btn_prepare = Gtk.Button(label="Prepare from disc")
            self.btn_prepare.connect("clicked", self._on_prepare)
            bar.pack_start(self.btn_prepare, False, False, 0)

            self.btn_cancel = Gtk.Button(label="Cancel")
            self.btn_cancel.set_sensitive(False)
            self.btn_cancel.connect("clicked", lambda *_: self._cancel.set())
            bar.pack_start(self.btn_cancel, False, False, 0)

            self.btn_texbuild = Gtk.Button(label="Build texture pack")
            self.btn_texbuild.set_tooltip_text("Download the upscaler, extract the textures from your disc, upscale and compress them (resumable, cancellable).")
            self.btn_texbuild.connect("clicked", self._on_build_texpack)
            bar.pack_start(self.btn_texbuild, False, False, 0)

            self.btn_texup = Gtk.Button(label="Upscale texqueue")
            self.btn_texup.set_tooltip_text("Upscale pending PNGs in <data>/texqueue/ into <data>/texpack/ (resumable).")
            self.btn_texup.connect("clicked", self._on_upscale_texqueue)
            bar.pack_start(self.btn_texup, False, False, 0)

            self.btn_play = Gtk.Button(label="Play")
            self.btn_play.connect("clicked", self._on_play)
            bar.pack_end(self.btn_play, False, False, 0)

            # Progress + log
            self.pbar = Gtk.ProgressBar()
            self.pbar.set_show_text(True)
            root.pack_start(self.pbar, False, False, 0)

            scroll = Gtk.ScrolledWindow()
            scroll.set_vexpand(True)
            self.log_view = Gtk.TextView(editable=False, monospace=True)
            scroll.add(self.log_view)
            root.pack_start(scroll, True, True, 0)

            self._refresh_buttons()

        def _current_data(self) -> Path:
            txt = self.data_entry.get_text().strip()
            return Path(os.path.expanduser(txt)) if txt else self.data_dir

        def _on_data_changed(self, *_) -> None:
            self._refresh_buttons()

        def _refresh_buttons(self) -> None:
            busy = self._worker is not None and self._worker.is_alive()
            exe = metro_config.game_binary(self._current_data(), metro_edition.DEFAULT)
            self.btn_prepare.set_sensitive(not busy)
            self.btn_texup.set_sensitive(not busy)
            self.btn_texbuild.set_sensitive(not busy and exe.is_file())
            self.btn_cancel.set_sensitive(busy)
            self.btn_play.set_sensitive((not busy) and exe.is_file())

        def _append_log(self, msg: str) -> None:
            buf = self.log_view.get_buffer()
            end = buf.get_end_iter()
            buf.insert(end, msg + "\n")
            self.log_view.scroll_to_mark(buf.get_insert(), 0.0, False, 0.0, 1.0)

        def _save_opts(self, *_) -> None:
            if getattr(self, "_syncing", False):      # the widgets are being filled from launcher.json (_game_exited)
                return
            self.cfg = metro_config.validate_config({
                "edition": metro_edition.DEFAULT,
                "renderer": self.renderer_cb.get_active_id() or "auto",
                "internal_scale": int(self.iscale_cb.get_active_id() or "1"),
                "scale": int(self.scale_cb.get_active_id() or "0"),
                "fullscreen": self.fs_cb.get_active_id() or "auto",
                "verbose": self.verbose_chk.get_active(),
                "perf": self.perf_chk.get_active(),
                "trace_audio": self.audio_chk.get_active(),
                **{k: cb.get_active_id() or "original" for k, cb in self.respect_cb.items()},
                "unlock_all": "on" if self.unlock_chk.get_active() else "off",
                "buttons": self.buttons_cb.get_active_id() or "auto",
                "confirm": self.confirm_cb.get_active_id() or "original",
                "high_fps": self.hfps_cb.get_active_id() or "auto",
                "tex_pack": self.texpack_cb.get_active_id() or "off",
                "tex_filter": self.texfilter_cb.get_active_id() or "off",
                "tex_model": self.texmodel_cb.get_active_id() or "avideo4",
                "audio_buf": self.audiobuf_cb.get_active_id() or "auto",
                "audio_offset": self.audiooff_sp.get_value_as_int(),
            })
            try:
                metro_config.save_config(self._current_data(), self.cfg)
            except OSError:
                pass

        def _pick_iso(self, *_) -> None:
            dlg = Gtk.FileChooserDialog(
                title="Select PSP disc image",
                parent=self,
                action=Gtk.FileChooserAction.OPEN,
            )
            dlg.add_buttons(Gtk.STOCK_CANCEL, Gtk.ResponseType.CANCEL, Gtk.STOCK_OPEN, Gtk.ResponseType.OK)
            flt = Gtk.FileFilter()
            flt.set_name("PSP disc images (*.iso, *.chd, *.cso, *.zso)")
            for pat in ("*.iso", "*.ISO", "*.chd", "*.CHD", "*.cso", "*.CSO", "*.zso", "*.ZSO"):
                flt.add_pattern(pat)
            dlg.add_filter(flt)
            if dlg.run() == Gtk.ResponseType.OK:
                self.iso_entry.set_text(dlg.get_filename() or "")
            dlg.destroy()

        def _on_prepare(self, *_) -> None:
            iso_txt = self.iso_entry.get_text().strip()
            if not iso_txt:
                self._append_log("Select a disc image first.")
                return
            self._save_opts()
            self._cancel.clear()
            opts = metro_pipeline.PipelineOptions(
                iso=Path(os.path.expanduser(iso_txt)),
                data_dir=self._current_data(),
                edition=metro_edition.DEFAULT,
                jobs=self.jobs,
            )

            def worker() -> None:
                try:
                    pipe = metro_pipeline.Pipeline(
                        opts,
                        log=lambda m: GLib.idle_add(self._append_log, m),
                        progress=lambda f, s: GLib.idle_add(self._set_progress, f, s),
                        cancelled=self._cancel.is_set,
                    )
                    exe = pipe.run()
                    GLib.idle_add(self._append_log, f"Ready: {exe}")
                except Exception as e:
                    GLib.idle_add(self._append_log, f"ERROR: {e}")
                finally:
                    GLib.idle_add(self._refresh_buttons)

            self._worker = threading.Thread(target=worker, daemon=True)
            self._worker.start()
            self._refresh_buttons()

        def _set_progress(self, frac: float, text: str) -> None:
            self.pbar.set_fraction(max(0.0, min(1.0, frac)))
            self.pbar.set_text(text)

        def _on_upscale_texqueue(self, *_) -> None:
            self._run_texjob(full=False)

        def _on_build_texpack(self, *_) -> None:
            self._save_opts()
            model = self.cfg.get("tex_model", "avideo4")
            dlg = Gtk.MessageDialog(transient_for=self, modal=True, message_type=Gtk.MessageType.QUESTION,
                                    buttons=Gtk.ButtonsType.OK_CANCEL, text=f"Build the AI texture pack ({model})?")
            dlg.format_secondary_text(
                f"{metro_texpack.dump_estimate_text(model)}. The game is run headless on a copy of your data (your save is "
                f"not touched), then the textures are upscaled here and compressed. You can cancel and resume later.\n\n"
                f"{metro_texdl.ATTRIBUTION}")
            ok = dlg.run() == Gtk.ResponseType.OK
            dlg.destroy()
            if ok:
                self._run_texjob(full=True)

        def _run_texjob(self, full: bool) -> None:
            self._save_opts()
            edata = metro_edition.edition_dir(self._current_data(), metro_edition.DEFAULT)
            exe = metro_config.game_binary(self._current_data(), metro_edition.DEFAULT)
            if not exe.is_file():
                self._append_log(f"Game binary not found: {exe} (prepare from disc first)")
                return
            self._cancel.clear()
            job = metro_texpack.Job(
                edata, exe, self.cfg.get("tex_model", "avideo4"), cancelled=self._cancel.is_set,
                progress=lambda f: GLib.idle_add(self._set_progress, f, f"{f * 100:.0f}%"),
                step=lambda st: GLib.idle_add(self._append_log, f"== {st}"),
                log=lambda m: GLib.idle_add(self._append_log, m))

            def worker() -> None:
                try:
                    n = job.run() if full else job.run_queue()
                    GLib.idle_add(self._append_log, f"Texture pack: {n} textures made, {metro_texpack.pack_textures(edata)} in the pack")
                except metro_texdl.Cancelled:
                    GLib.idle_add(self._append_log, "Cancelled (finished steps are kept; run again to resume)")
                except Exception as e:
                    GLib.idle_add(self._append_log, f"ERROR: {e}")
                finally:
                    GLib.idle_add(self._refresh_buttons)

            self._worker = threading.Thread(target=worker, daemon=True)
            self._worker.start()
            self._refresh_buttons()

        def _on_play(self, *_) -> None:
            self._save_opts()
            self._launch()

        def _launch(self) -> None:
            cmd = metro_config.build_run_cmd(self._current_data(), self.cfg)
            env = metro_config.build_run_env(self.cfg)
            self._append_log("$ " + " ".join(cmd))
            proc = subprocess.Popen(cmd, env=env)
            threading.Thread(target=lambda: GLib.idle_add(self._game_exited, proc.wait()), daemon=True).start()

        def _game_exited(self, rc: int) -> None:
            """The game may have changed options in its own dialog: take them from launcher.json (else the next Play would save
            the old values over them). "Restart the game" (76) runs it again, "Open the launcher" (75) brings this window up."""
            self.cfg = metro_config.load_config(self._current_data())
            self._syncing = True
            for k, cb in self.respect_cb.items():
                cb.set_active_id(self.cfg[k])
            self.unlock_chk.set_active(self.cfg["unlock_all"] == "on")
            for key, cb in (("buttons", self.buttons_cb), ("confirm", self.confirm_cb), ("high_fps", self.hfps_cb),
                            ("tex_pack", self.texpack_cb), ("tex_filter", self.texfilter_cb), ("audio_buf", self.audiobuf_cb)):
                cb.set_active_id(self.cfg[key])
            self._syncing = False
            if rc == metro_config.GAME_EXIT_RESTART:
                self._launch()
            elif rc == metro_config.GAME_EXIT_OPEN_LAUNCHER:
                self.present()

    win = MetroWindow()
    win.connect("destroy", Gtk.main_quit)
    win.show_all()
    Gtk.main()
    return 0
