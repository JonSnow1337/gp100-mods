"""The two modes: OpenGP100 (bundled new firmware) and Original firmware + mods (patches to Valeton's V2.1)."""
from __future__ import annotations

import json

from pathlib import Path

from PySide6.QtCore import QSettings, QTimer, Qt, Signal
from PySide6.QtGui import QColor
from PySide6.QtWidgets import (QCheckBox, QColorDialog, QFileDialog, QHBoxLayout, QLineEdit, QMessageBox, QProgressBar, QPushButton,
                               QScrollArea, QSizePolicy, QStackedWidget, QVBoxLayout, QWidget)

from gp100mods import drums, features, frmw, presets as presets_mod, update_file, valeton, video_support
from gp100mods.bundle import latest
from gp100mods.update_check import newer_than
from gp100mods.defaults import DOGBOOT_GIF, dogboot_bytes
from gp100mods.bootanim import encode as E
from gp100mods.bootanim import format as F
from gp100mods.i18n import tr, trn
from gp100mods.stock import about_text, boot_gif, master_volume, wah_in_mod

from .widgets import (Card, NoWheelComboBox, NoWheelDoubleSpinBox, NoWheelSlider, PreviewScreen, ask_save_path, centred, form_row, label)
from . import firmware_tiles as tiles
from .pieces import READING_WIDTH, AsHighAsItsWidget, Panel, quiet, round_button, section, two_columns
from .preset_list import PresetList
from .theme import C
from .look import FoldCard, ToggleRow, help_button
from .drum_kit_page import DrumKitRow
from .effect_choice_card import EffectChoiceCard
from .screen_theme_card import TILE, ScreenThemeCard, picture as theme_picture
from .learn_widgets import Segments, bar_with_gap, scrolled
from .workers import Job

MEDIA_FILTER = (tr("Animations, videos and images") + " (*.gif *.apng *.webp *.png *.jpg *.jpeg *.bmp "
                "*.mp4 *.mov *.mkv *.webm *.avi *.m4v);;" + tr("All files") + " (*)")
RECOVERY_HELP = tr("If something goes wrong: unplug the power (keep USB), hold BOTH footswitches and the PARA knob, open the GP-100 "
                   "app, then plug the power back in while holding. It will let you install a firmware file again.")
INSTALL_HELP = (tr("1. Click Generate and save the file.\n"
                   "2. Connect the GP-100 by USB and open the official GP-100 app.\n"
                   "3. Use its firmware update and pick the saved file. Every firmware update erases your presets - back them up first.\n\n")
                + RECOVERY_HELP)
OPENGP100_HELP = (tr("1. Click Generate and save the file.\n"
                     "2. Connect the GP-100 by USB and open Firmware → Update pedal.\n"
                     "3. Click Install on pedal. Presets and settings on an OpenGP100 pedal are kept.\n\n"
                     "Coming from Valeton's firmware? Export your presets in the official GP-100 app first.\n"
                     "Running OpenGP100 0.3.2 or older? It cannot enter recovery by itself: do it by hand (below) before you click "
                     "Install on pedal.\n"
                     "The official GP-100 app can also install the file, but it can erase your presets.\n\n")
                  + RECOVERY_HELP)


# --------------------------------------------------------------------------------------------- preview column
class _Nowhere:
    """In place of a layout. A card must not go into one layout and then into another: Qt goes on measuring it with what it remembers from the first,
    and one that grows later is squashed."""

    def addWidget(self, *_):
        pass

    addStretch = addWidget


class PreviewPanel(Card):
    def __init__(self, scale=2.0, bezel=14):
        super().__init__()
        self.layout().setContentsMargins(11, 16, 11, 18)       # leaves room for a scroll bar beside it
        self.screen = PreviewScreen(scale, bezel)
        self.body.addWidget(self.screen, 0, Qt.AlignHCenter)
        self.progress = QProgressBar()
        self.progress.setRange(0, 100)
        self.progress.setTextVisible(False)
        self.body.addWidget(self.progress)
        self.progress.hide()
        self.info = label("", role="small")
        self.info.setMinimumHeight(34)
        self.body.addWidget(self.info)
        self.space = QProgressBar()
        self.space.setRange(0, 1000)
        self.space.setTextVisible(False)
        self.body.addWidget(self.space)
        self.space_text = label("", role="small")
        self.body.addWidget(self.space_text)
        self.space_text.hide()

    def show_space(self, used: int, room: int, text: str):
        """How full the space in the update file is, in bytes. More than there is: the bar is full and the text red."""
        self.space.setValue(min(1000, 1000 * used // room))
        self.space_text.setText(text)
        self.space_text.setStyleSheet(f"color:{C['danger']}" if used > room else "")
        self.space_text.setVisible(bool(text))

    def set_progress(self, v):
        self.progress.setValue(v)
        self.progress.setVisible(0 < v < 100)

    def reset(self, text):
        self.screen.show_text(text)
        self.progress.setValue(0)
        self.space.setValue(0)
        self.info.setText("")


# --------------------------------------------------------------------------------------------- animation picker
class MediaCard(Card):
    """What plays at boot: the default dog boot, the user's own GIF/video/image, or the original logo.
    kind 'gpba' = OpenGP100's own format; kind 'gif' = the GIF stored inside the original firmware."""
    stateChanged = Signal()
    previewReady = Signal(bytes)
    previewCleared = Signal()
    infoChanged = Signal(str, int)        # text, permille of the space used (-1 = none, or the page counts it with its presets)
    progressChanged = Signal(int)
    failed = Signal(str)

    MODES = ((tr("Dog boot with loading bar (default)"), "default"), (tr("My own animation"), "custom"), (tr("Original logo"), "original"))

    def __init__(self, kind: str, settings: QSettings):
        super().__init__(tr("Boot animation"))
        self.kind, self.settings = kind, settings
        self.mode = "default"
        self.media = None
        self.missing = ""                 # last time's file, if it is gone
        self.result = None                # converted custom animation
        self.default_result = None        # the bundled default, converted once at start-up
        self.encoding = False
        self.broken = False               # the chosen file could not be converted
        self.job_id = 0
        self._job = self._default_job = None
        self.bg = QColor(0, 0, 0)
        self.debounce = QTimer(self, singleShot=True, interval=350)
        self.debounce.timeout.connect(self.start_encode)

        self.mode_box = NoWheelComboBox()
        for text, key in self.MODES:
            self.mode_box.addItem(text, key)
        # Re-laying-out the page while the popup is still closing can leave the popup stuck open on some desktops,
        # so a user's pick is handled on the next event-loop tick (set_mode() below stays synchronous).
        self.mode_box.activated.connect(lambda _i: (self.mode_box.hidePopup(), QTimer.singleShot(0, self, self._mode_changed)))
        self.body.addWidget(self.mode_box)
        self.choice = None
        if kind == "gpba":                                   # three choices are better seen than behind a box
            self.choice = Segments((("default", tr("Dog boot")), ("custom", tr("My own")), ("original", tr("Original logo"))))
            self.choice.changed.connect(self.set_mode)
            self.body.addWidget(self.choice, 0, Qt.AlignLeft)
            self.mode_box.hide()
        self.hint = label("", role="small")
        self.body.addWidget(self.hint)

        self.custom = QWidget()
        cv = QVBoxLayout(self.custom)
        cv.setContentsMargins(0, 0, 0, 0)
        cv.setSpacing(10)
        row = QHBoxLayout()
        b1 = QPushButton(tr("Choose GIF, video or image…"))
        b1.clicked.connect(self.pick_media)
        b1.setProperty("primary", kind == "gpba")
        b2 = QPushButton(tr("Folder…"))
        b2.clicked.connect(self.pick_folder)
        row.addWidget(b1, 3)
        row.addWidget(b2, 1)
        cv.addLayout(row)
        self.media_label = label(tr("No file chosen yet. You can also drop one onto the window."), muted=True)
        cv.addWidget(self.media_label)
        cv.addWidget(self._video_part())

        self.look = QWidget()
        lv = QVBoxLayout(self.look)
        lv.setContentsMargins(0, 4, 0, 0)
        lv.setSpacing(10)
        self.fit = NoWheelComboBox()
        self.fit.addItem(tr("Fit inside (bars)"), "contain")
        self.fit.addItem(tr("Fill the screen (crop)"), "cover")
        self.fit.addItem(tr("Stretch"), "stretch")
        self.fps = NoWheelDoubleSpinBox(); self.fps.setRange(2, 30); self.fps.setValue(15); self.fps.setSuffix(" " + tr("fps"))
        self.speed = NoWheelDoubleSpinBox(); self.speed.setRange(0.25, 4); self.speed.setSingleStep(0.25); self.speed.setValue(1.0)
        self.maxs = NoWheelDoubleSpinBox(); self.maxs.setRange(0.5, 10); self.maxs.setValue(5.0); self.maxs.setSuffix(" " + tr("s"))
        for box in (self.fps, self.speed, self.maxs):
            box.lineEdit().setTextMargins(8, 0, 0, 0)
        self.colors = NoWheelSlider(Qt.Horizontal)
        self.colors.setRange(8, 256 if kind == "gpba" else 127)
        self.colors.setValue(128 if kind == "gpba" else 127)
        self.colors_label = label(str(self.colors.value()), muted=True, wrap=False)
        self.colors_label.setFixedWidth(30)
        crow = QWidget(); cl = QHBoxLayout(crow); cl.setContentsMargins(0, 0, 0, 0)
        cl.addWidget(self.colors); cl.addWidget(self.colors_label)
        self.dither = QCheckBox(tr("Smooth gradients (dithering)"))
        self.bgbtn = QPushButton()
        self.bgbtn.clicked.connect(self.pick_bg)
        self._paint_bg()
        lv.addWidget(form_row(tr("Fit"), self.fit))
        if kind == "gpba":
            lv.addWidget(form_row(tr("Bar color"), self.bgbtn))
        lv.addWidget(form_row(tr("Frame rate"), self.fps))
        lv.addWidget(form_row(tr("Speed"), self.speed))
        if kind == "gpba":
            lv.addWidget(form_row(tr("Max length"), self.maxs))
        lv.addWidget(form_row(tr("Colors"), crow))
        if kind == "gpba":
            lv.addWidget(self.dither)
        else:
            lv.addWidget(label(tr("The original firmware has limited space for the animation; long or detailed ones are "
                                  "reduced automatically."), role="small"))
        self.look.setEnabled(False)
        cv.addWidget(self.look)
        self.body.addWidget(self.custom)
        if kind == "gpba":
            self._restore()

        for w in (self.fps, self.speed, self.maxs):
            w.valueChanged.connect(self.changed)
        self.fit.currentIndexChanged.connect(self.changed)
        self.colors.valueChanged.connect(lambda v: (self.colors_label.setText(str(v)), self.changed()))
        self.dither.toggled.connect(self.changed)
        self._mode_changed()
        start = QTimer(self, singleShot=True, interval=0)         # a child: when the window is closed at once, nothing starts
        start.timeout.connect(self.start_default)
        start.timeout.connect(self.start_encode)                  # the file of last time, if there is one
        start.start()

    # ---- ffmpeg, which the packaged app downloads for the first video
    def _video_part(self):
        self.video_job = None
        self.need = QWidget()
        v = QVBoxLayout(self.need)
        v.setContentsMargins(0, 4, 0, 4)
        v.setSpacing(8)
        v.addWidget(label(tr("Videos need one more part, about {size} MB to download. You need it only once.", size=video_support.DOWNLOAD_MB)))
        row = QHBoxLayout()
        self.video_btn = QPushButton(tr("Download video support"))
        self.video_btn.setProperty("primary", True)
        self.video_btn.clicked.connect(self._get_video_part)
        self.video_cancel = QPushButton(tr("Cancel"))
        self.video_cancel.clicked.connect(lambda: self._cancel_video_part(tr("Cancelled.")))
        self.video_cancel.hide()
        self.video_text = label("", role="small")
        row.addWidget(self.video_btn)
        row.addWidget(self.video_cancel)
        row.addWidget(self.video_text, 1)
        v.addLayout(row)
        self.need.hide()
        return self.need

    def needs_video_part(self) -> bool:
        path = Path(self.media)
        video = path.suffix.lower() in E.VIDEO_EXT if self.kind == "gpba" else path.suffix.lower() not in E.IMAGE_EXT
        return video and not path.is_dir() and not video_support.available()

    def _get_video_part(self):
        self.video_btn.hide()
        self.video_cancel.show()
        self.video_text.setText(tr("Connecting…"))
        self.video_job = Job(0, video_support.install, self)
        self.video_job.signals.progress.connect(lambda _i, text, _part: self.video_text.setText(text) if self.video_job else None)
        self.video_job.signals.done.connect(lambda *_: (self._cancel_video_part(), self.start_encode()))
        self.video_job.signals.failed.connect(lambda _i, text: self._cancel_video_part(tr("It did not work: {reason}", reason=text)))
        self.video_job.start()

    def _cancel_video_part(self, text=""):
        if self.video_job:
            self.video_job.cancel()
        self.video_job = None
        self.video_cancel.hide()
        self.video_btn.show()
        self.video_text.setText(text)

    # ---- remembered from one start to the next (the OpenGP100 page)
    def _saved_controls(self):
        """[(settings key, read, write, type)]"""
        return [("fit", self.fit.currentIndex, self.fit.setCurrentIndex, int), ("fps", self.fps.value, self.fps.setValue, float),
                ("speed", self.speed.value, self.speed.setValue, float), ("max_seconds", self.maxs.value, self.maxs.setValue, float),
                ("colors", self.colors.value, self.colors.setValue, int),
                ("dither", self.dither.isChecked, self.dither.setChecked, bool)]

    def _restore(self):
        def saved(key, default, kind):
            return self.settings.value(f"animation/{key}", default, type=kind)
        for key, read, write, kind in self._saved_controls():
            write(saved(key, read(), kind))
        self.colors_label.setText(str(self.colors.value()))
        self.bg = QColor(saved("bars", self.bg.name(), str))
        self._paint_bg()
        mode, path = saved("mode", "default", str), saved("file", "", str)
        if mode == "custom" and not path:
            mode = "default"
        self.mode_box.setCurrentIndex(max(0, self.mode_box.findData(mode)))
        if path and Path(path).exists():
            self._show_media(path)
        elif path and mode == "custom":                     # do not quietly install something else instead
            self.missing = path
            self.media_label.setText(tr("{file} is no longer there. Choose it again.", file=Path(path).name))

    def _remember(self):
        if self.kind != "gpba":
            return
        for key, read, _write, _kind in self._saved_controls():
            self.settings.setValue(f"animation/{key}", read())
        self.settings.setValue("animation/bars", self.bg.name())
        self.settings.setValue("animation/mode", self.mode)
        self.settings.setValue("animation/file", self.media or self.missing)

    # ---- inputs
    def _paint_bg(self):
        self.bgbtn.setText(self.bg.name().upper())
        self.bgbtn.setStyleSheet(f"background:{self.bg.name()}; color:{'#000' if self.bg.lightness() > 128 else '#fff'};")

    def pick_media(self):
        p, _ = QFileDialog.getOpenFileName(self, tr("Animation"), self.settings.value("media_dir", ""), MEDIA_FILTER)
        if p:
            self.set_media(p)

    def pick_folder(self):
        p = QFileDialog.getExistingDirectory(self, tr("Folder of images (played in name order)"))
        if p:
            self.set_media(p)

    def pick_bg(self):
        c = QColorDialog.getColor(self.bg, self, tr("Bar color"))
        if c.isValid():
            self.bg = c
            self._paint_bg()
            self.changed()

    def set_mode(self, mode):
        self.mode_box.setCurrentIndex(self.mode_box.findData(mode))
        self._mode_changed()

    def set_media(self, path):
        """Use the user's own file (switches to 'My own animation')."""
        self._show_media(path)
        self.settings.setValue("media_dir", str(Path(path).parent))
        self.result = None
        self.set_mode("custom")
        self.start_encode()

    def _show_media(self, path):
        self.media = path
        self.media_label.setText(Path(path).name)
        self.media_label.setProperty("muted", False)
        self.media_label.style().polish(self.media_label)
        self.look.setEnabled(True)
        self.look.show()

    def changed(self):
        self._remember()
        if self.media:
            self.debounce.start()

    def _mode_changed(self):
        self.mode = self.mode_box.currentData()
        self._remember()
        if self.choice is not None:
            self.choice.set_value(self.mode)
        self.custom.setVisible(self.mode == "custom")
        self.look.setVisible(self.kind != "gpba" or self.look.isEnabled())       # nothing to adjust before there is a file
        self.hint.setText({"default": tr("Our dog boot animation with a loading bar. This is what you get unless you pick something else."),
                           "custom": "", "original": tr("Keeps the logo that comes with the firmware.")}[self.mode])
        self.hint.setVisible(bool(self.hint.text()))
        self.publish()

    # ---- what is currently selected
    @property
    def active_result(self):
        if self.mode == "default":
            return self.default_result
        if self.mode == "custom" and self.media:
            return self.result
        return None

    @property
    def ready(self) -> bool:
        if self.mode == "original":
            return True
        if self.mode == "default":
            return self.default_result is not None
        return not self.encoding and self.media is not None and self.result is not None

    @property
    def uses_animation(self) -> bool:
        return self.mode != "original"

    @property
    def animation(self):                               # gpba
        r = self.active_result
        return r["anim"] if r and self.kind == "gpba" else None

    @property
    def animation_bytes(self) -> int:                  # gpba: what it takes in the update file
        r = self.active_result
        return r["report"].bytes_used if r and self.kind == "gpba" else 0

    @property
    def gif(self):                                     # stock
        r = self.active_result
        return r["gif"] if r and self.kind == "gif" else None

    def empty_text(self):
        return {"original": tr("Original logo\n(no custom animation)"), "default": tr("Loading…")}.get(self.mode, tr("Choose an animation"))

    # ---- show the selection in the preview column
    def _text_for(self, res):
        if self.kind == "gpba":
            rep = res["report"]
            note = ("\n" + "; ".join(rep.notes)) if rep.notes else ""
            return (" · ".join((trn(rep.frames, "{n} frames", "{n} frames"), trn(rep.colors, "{n} colors", "{n} colors"),
                                tr("{seconds} s", seconds=f"{rep.total_ms / 1000:.2f}"))) + note, -1)
        i = res["info"]
        colours = [trn(i["colors"], "{n} colors", "{n} colors")] if i.get("colors") else []
        return (" · ".join((trn(i["frames"], "{n} frames", "{n} frames"), *colours, tr("{seconds} s", seconds=f"{i['ms'] / 1000:.1f}")))
                + "\n" + tr("{used} KB of {room} KB used", used=f"{i['bytes'] / 1024:.0f}", room=f"{i['capacity'] / 1024:.0f}"),
                int(1000 * i["bytes"] / i["capacity"]))

    def publish(self):
        res = self.active_result
        if res:
            text, permille = self._text_for(res)
            self.progressChanged.emit(100)
            self.previewReady.emit(res["gif"])
            self.infoChanged.emit(text, permille)
        else:
            self.progressChanged.emit(0)
            self.previewCleared.emit()
            busy = (self.mode == "default" and self.default_result is None) or (self.mode == "custom" and self.encoding)
            self.infoChanged.emit(tr("Converting…") if busy else "", 0 if busy else -1)
        self.stateChanged.emit()

    # ---- conversion (background)
    def _work_for(self, path, custom: bool):
        if self.kind == "gpba":
            if custom:
                opts = E.Options(fit=self.fit.currentData(), background=(self.bg.red(), self.bg.green(), self.bg.blue()),
                                 fps=self.fps.value(), speed=self.speed.value(), max_ms=int(self.maxs.value() * 1000),
                                 colors=self.colors.value(), dither=self.dither.isChecked())
            else:
                opts = E.Options(fit="contain", colors=128, dither=False)

            def work(progress):
                anim, report = E.encode(path, opts, progress=progress)
                return {"anim": anim, "report": report, "gif": E.preview_gif(anim)}
        elif custom:
            kw = dict(fit_mode=self.fit.currentData(), fps=self.fps.value(), speed=self.speed.value(), colors=self.colors.value())

            def work(progress):
                progress("converting", 0.3)
                gif, info = boot_gif.encode_gif(path, **kw)
                return {"gif": gif, "info": info}
        else:
            def work(progress):                       # the default is already in the firmware's own format: use it as is
                import io
                from PIL import Image, ImageSequence
                gif = dogboot_bytes()
                im = Image.open(io.BytesIO(gif))
                ms = sum(f.info.get("duration", 0) for f in ImageSequence.Iterator(im))
                return {"gif": gif, "info": {"frames": im.n_frames, "colors": None, "bytes": len(gif),
                                             "capacity": boot_gif.GIF_END - boot_gif.GIF_START, "ms": ms}}
        return work

    def _start(self, work, job_id, done):
        job = Job(job_id, work, self)
        job.signals.done.connect(done)
        job.signals.failed.connect(self._failed)
        job.signals.progress.connect(lambda i, m, p: self.progressChanged.emit(int(p * 100)) if (i == self.job_id and self.mode == "custom") else None)
        job.start()
        return job

    def start_default(self):
        self._default_job = self._start(self._work_for(str(DOGBOOT_GIF), False), -1, self._default_done)
        self.publish()

    def _default_done(self, job_id, res):
        self.default_result = res
        if self.mode == "default":
            self.publish()
        else:
            self.stateChanged.emit()

    def cancel(self):
        """Nobody waits for the conversions that are still running."""
        self.debounce.stop()
        for job in (self._job, self._default_job, self.video_job):
            if job:
                job.cancel()

    def start_encode(self):
        if not self.media:
            return
        if self._job:
            self._job.cancel()                      # it converts with settings that are out of date
        self.job_id += 1
        self.result = None
        missing = self.needs_video_part()
        self.need.setVisible(missing)
        if missing:
            self.encoding = self.broken = False
            self.publish()
            return
        self.encoding, self.broken = True, False
        self._job = self._start(self._work_for(self.media, True), self.job_id, self._done)
        self.progressChanged.emit(5)
        self.publish()

    def _done(self, job_id, res):
        if job_id != self.job_id:
            return
        self.encoding = False
        self.result = res
        self.publish()

    def _failed(self, job_id, msg):
        if job_id != self.job_id and job_id != -1:
            return
        if job_id == self.job_id:
            self.result = None
            self.encoding, self.broken = False, True
        self.failed.emit(msg)
        self.stateChanged.emit()


# --------------------------------------------------------------------------------------------- page base
class BasePage(QWidget):
    install_help = INSTALL_HELP
    erase_note = tr("Presets on the pedal are erased by every firmware update.")

    def __init__(self, title, subtitle, settings: QSettings, get_parts):
        super().__init__()
        self.settings, self.get_parts = settings, get_parts
        self._frame(title, subtitle)

    def _frame(self, title, subtitle):
        page = QWidget()
        outer = QHBoxLayout(page)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.setSpacing(16)
        root = centred(page)
        self.setLayout(root)

        left = QWidget()
        self.left = QVBoxLayout(left)
        self.left.setContentsMargins(0, 0, 8, 0)
        self.left.setSpacing(14)
        self.left.addWidget(label(title, role="h1"))
        sub = label(subtitle, muted=True)
        self.left.addWidget(sub)
        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setWidget(left)
        scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        outer.addWidget(scroll, 1)

        right = QWidget()
        right.setFixedWidth(F.WIDTH * 2 + 28 + 36 + 4)
        rv = QVBoxLayout(right)
        rv.setContentsMargins(0, 0, 0, 0)
        rv.setSpacing(14)
        self.panel = PreviewPanel()
        self.screen = self.panel.screen
        view = AsHighAsItsWidget()                           # a small window has no room for the whole picture and what is said about it
        view.setWidgetResizable(True)
        view.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        view.setWidget(self.panel)
        bar_with_gap(view)
        view.setSizePolicy(QSizePolicy.Preferred, QSizePolicy.Maximum)
        rv.addWidget(view)
        self.generate = QPushButton(tr("Generate firmware"))
        self.generate.setProperty("primary", True)
        self.generate.clicked.connect(self.generate_file)
        rv.addWidget(self.generate)
        self.why = label("", role="small")
        self.why.setAlignment(Qt.AlignCenter)
        rv.addWidget(self.why)
        rv.addStretch(1)
        outer.addWidget(right, 0)

    def wire_media(self, media: MediaCard):
        self.media = media
        media.previewReady.connect(self.screen.play)
        media.previewCleared.connect(lambda: self.panel.reset(self.media.empty_text()))
        media.infoChanged.connect(self._info)
        media.progressChanged.connect(self.panel.set_progress)
        media.failed.connect(self._media_failed)
        media.stateChanged.connect(self.refresh)

    def finish(self):
        """Last step of a page: the install instructions, then push everything up."""
        self.help_card = FoldCard(tr("How to install"), self.install_help)
        self.left.addWidget(self.help_card)
        self.left.addStretch(1)

    def _info(self, text, permille):
        self.panel.info.setText(text)
        if permille >= 0:
            self.panel.space.setValue(permille)

    def _media_failed(self, msg):
        self.panel.progress.setValue(0)
        self.screen.show_text(tr("Could not convert"))
        self.panel.info.setText(tr(msg))

    def hint_text(self, ready: str) -> str:
        """The line under Generate: why it is disabled, or `ready`."""
        if self.get_parts() is None:
            return tr("Select Valeton's official file first.")
        if self.media.ready:
            return ready
        if self.media.mode == "custom" and not self.media.media:
            return tr("Choose an animation file.")
        if self.media.mode == "custom" and self.media.broken:
            return tr("This file could not be converted. Choose another one, or set Boot animation to the default.")
        if self.media.mode == "custom" and self.media.needs_video_part():
            return tr("Download video support first, under Boot animation.")
        return tr("Waiting for the animation…")

    def refresh(self):
        raise NotImplementedError

    def generate_file(self):
        raise NotImplementedError

    def save_dialog(self, default_name):
        start = str(Path(self.settings.value("out_dir", str(Path.home()))) / default_name)
        dst = ask_save_path(self, tr("Save firmware"), start, tr("Firmware") + " (*.bin)", ".bin")
        if dst:
            self.settings.setValue("out_dir", str(Path(dst).parent))
        return dst

    def done_message(self, dst):
        QMessageBox.information(self, tr("Firmware ready"), tr("Saved {file}.\n\nNow install it with the official GP-100 "
                                "app (see the notes on the right). Presets are erased by every update.", file=Path(dst).name))


# --------------------------------------------------------------------------------------------- mode 1: OpenGP100
class OpenGP100Page(BasePage):
    install_help = OPENGP100_HELP
    erase_note = tr("To install it, use Firmware → Update pedal.")
    generated = Signal(str)               # the path of a finished firmware file
    installRequested = Signal(str)
    updateRequested = Signal(str)         # the same, and the player has asked for the installing already

    def _frame(self, _title, _subtitle):
        """The first page: at the left what one can choose, at the right the pedal's screen, the steps and one button for all of it."""
        self.left = _Nowhere()                                # `finish` gives each card its place
        self.panel = PreviewPanel(1.7, 12)
        self.screen = self.panel.screen
        self.generate = quiet(tr("Save as a file…"), self.generate_file, tr("Makes the firmware file without installing it"))
        self.update_btn = QPushButton(tr("Build and update pedal"))
        self.update_btn.setProperty("primary", True)
        self.update_btn.setCursor(Qt.PointingHandCursor)
        self.update_btn.clicked.connect(lambda _=False: self.update_pedal())
        self.why = label("", role="small")

    def finish(self):
        column = QVBoxLayout(self)
        column.setContentsMargins(0, 0, 0, 0)
        self.parts = QStackedWidget()
        column.addWidget(self.parts)
        front = QWidget()
        v = QVBoxLayout(front)
        v.setContentsMargins(0, 0, 0, 0)
        v.setSpacing(4)
        self.on_pedal = label("", muted=True, wrap=False)
        for w in (self.on_pedal, self.version_label, self.notes):
            v.addWidget(w)
        v.addSpacing(18)
        v.addWidget(section(tr("Make it yours")))
        v.addSpacing(8)
        self.rows = tiles.Tiles()
        self.small_screen = PreviewScreen(.62, 0)
        self.small_screen.setAttribute(Qt.WA_TransparentForMouseEvents)
        self.media.previewReady.connect(self.small_screen.play)
        animation = tiles.Picture(lambda p, r: None)
        inside = QHBoxLayout(animation)
        inside.setContentsMargins(0, 0, 0, 0)
        inside.addWidget(self.small_screen, 0, Qt.AlignCenter)
        self.part_rows, self.part_pages = {}, {}
        for key, title, picture, cards in (
                ("effects", tr("Effects"), tiles.Picture(tiles.draw_effects), [self.effects_card]),
                ("kit", tr("Drum kit"), tiles.Picture(tiles.draw_beat), None),
                ("animation", tr("Boot animation"), animation, [self.panel, self.media]),
                ("look", tr("Screen and effect names"), tiles.Picture(tiles.draw_picture(lambda: theme_picture(self.theme_card.theme(), TILE))),
                 [self.theme_card, self.names_card]),
                ("presets", tr("Valeton presets"), tiles.Picture(tiles.draw_presets(lambda: [p.name for p in self.presets])), [self.presets_card]),
                ("options", tr("Options"), tiles.Picture(tiles.draw_switches(lambda: [row.isChecked() for row, _ in self.saved_options.values()])), [self.options_card])):
            tile = self.part_rows[key] = self.rows.add(tiles.Tile(title, picture))
            if cards is None:                                 # the kits have a page of their own
                tile.clicked.connect(self.drum_kit.opened)
            else:
                tile.clicked.connect(lambda k=key: self.open_part(k))
                self.part_pages[key] = self.parts.addWidget(self._part(title, cards))
        v.addWidget(self.rows)
        v.addStretch(1)

        console = Panel(hero=True, margins=(20, 20, 20, 18), spacing=12)      # always in sight: the pedal as it will start, and the way there
        self.big_screen = PreviewScreen(1.5, 12)
        self.media.previewReady.connect(self.big_screen.play)
        console.body.addWidget(self.big_screen, 0, Qt.AlignHCenter)
        console.body.addSpacing(4)
        self.official = tiles.StepLine(1, tr("Valeton's official file"), tr("Change…"))
        self.device = tiles.StepLine(2, tr("Your pedal"))
        for step in (self.official, self.device):
            console.body.addWidget(step)
        console.body.addSpacing(2)
        self.update_btn.setMinimumHeight(46)
        console.body.addWidget(self.update_btn)
        self.why.setAlignment(Qt.AlignCenter)
        console.body.addWidget(self.why)
        console.body.addWidget(self.generate, 0, Qt.AlignHCenter)
        self.front = scrolled(front)
        self.parts.insertWidget(0, two_columns(self.front, console))          # so the others are one further
        self.parts.setCurrentIndex(0)
        self.set_pedal(False)

    def _part(self, title, cards) -> QWidget:
        preview = cards[0] if isinstance(cards[0], PreviewPanel) else None      # stands beside what changes it
        cards = [c for c in cards if c is not preview]
        for card in cards:
            if card.title is not None and card.title.text() == title:
                card.title.hide()
        page = QWidget()
        page.setMaximumWidth(READING_WIDTH)
        v = QVBoxLayout(page)
        v.setContentsMargins(0, 0, 0, 0)
        v.setSpacing(14)
        row = QHBoxLayout()
        row.setSpacing(12)
        row.addWidget(round_button("‹", tr("Back"), lambda: self.open_part("")))
        row.addWidget(label(title, role="h2", wrap=False), 1)
        v.addLayout(row)
        for card in cards:
            v.addWidget(card)
        v.addStretch(1)
        return two_columns(scrolled(page), preview) if preview else scrolled(page)

    def open_part(self, key: str):
        """"" = the first page."""
        self._show_rows()
        self.parts.setCurrentIndex(1 + self.part_pages[key] if key else 0)

    def hideEvent(self, e):
        super().hideEvent(e)
        if not e.spontaneous():
            self.open_part("")

    def set_pedal(self, connected: bool, version: str = "", why: str = ""):
        """What the app knows of the pedal; `why` it is not connected."""
        self.pedal_version = version
        fw = self.current
        self.update_waits = bool(fw and version) and newer_than(fw.version, version)
        self.on_pedal.setText(tr("Update available") if self.update_waits else tr("Firmware for your pedal") if not (fw and version) else
                              tr("Your pedal has this version") if version == fw.version else tr("Your pedal has a newer version"))
        self.device.say((f"OpenGP100 {version}" if version else tr("Connected")) if connected else why or tr("Connect it by USB and switch it on"), connected)

    def _show_rows(self):
        """What is chosen now, in one line for each row."""
        if not hasattr(self, "part_rows"):
            return
        on = sum(row.isChecked() for row, _ in self.saved_options.values())
        theme = self.theme_card.buttons.get(self.theme_card.theme())
        for key, text, there in (("effects", self.effects_card.summary(), not self.effects_card.isHidden()),
                                 ("kit", self.drum_kit.about.text(), self.has_drums),
                                 ("animation", self.media.mode_box.currentText() + (f"  ·  {self.media.media.name}" if isinstance(self.media.media, Path) else ""), True),
                                 ("look", "  ·  ".join(x for x in (theme.text() if theme else "", tr("Classic") if self.effect_names.value() == "classic" else tr("Real gear")) if x),
                                  not (self.theme_card.isHidden() and self.names_card.isHidden())),
                                 ("presets", self.presets_info.text().split("\n")[0], self.takes_presets),
                                 ("options", tr("{n} of {all} on", n=on, all=len(self.saved_options)),
                                  not self.options_card.isHidden())):
            self.part_rows[key].say(text)
            self.rows.show_tile(self.part_rows[key], there)

    def update_pedal(self):
        """Make the file and go on to the page that installs it. Nothing is written to the pedal before the player has said yes there."""
        folder = valeton.user_data_dir() / "firmware"
        folder.mkdir(parents=True, exist_ok=True)
        dst = folder / self.default_name()
        if self._make_file(dst):
            self.updateRequested.emit(str(dst))

    def __init__(self, settings, get_parts, firmwares):
        self.pedal_version, self.current, self.has_drums = "", None, False
        super().__init__("OpenGP100", "", settings, get_parts)
        self.firmwares = firmwares
        self.feature_boxes = {}
        self.presets = []                 # converted presets (presets.Preset), slot P01 first
        self.takes_presets = False        # can the firmware carry any?
        self.version_label = label("", role="huge")            # always the newest bundled build, so there is no version picker
        self.notes = label("", role="small")
        self.effects_card = EffectChoiceCard(settings)
        self.left.addWidget(self.effects_card)

        self.options_card = Card(tr("Options"))
        self.left.addWidget(self.options_card)

        self.fine_master = ToggleRow(tr("Finer MASTER volume steps"), tr("Quieter at the low end of the knob."),
                                     tr("Fixes MASTER being too loud: the quiet end of the knob gets much finer steps, the new 20 is "
                                        "about as loud as the old 2. The loudest setting is unchanged."))
        self.live_preview = ToggleRow(tr("Live preview"), tr("Hear effects while browsing the effect list."),
                                      tr("When you scroll through effects on the pedal, the highlighted one plays right away; EXIT puts "
                                         "the old one back. Turn off if you do not want sound changes (or a small click) while "
                                         "scrolling: then an effect only loads when you press PARA."))
        self.drum_kit = DrumKitRow(settings, get_parts)
        self.drum_kit.changed.connect(self._show_reset)
        self.drum_kit.changed.connect(self._show_rows)
        self.left_hold_tap = ToggleRow(tr("Hold left footswitch for tap tempo"), tr("Off: holding it switches Patch/Stomp mode."),
                                       tr("Off, holding either footswitch switches between Patch and Stomp mode. On, holding the left "
                                          "footswitch starts tap tempo instead, like the stock firmware; hold again to leave it."))
        self.global_bpm = ToggleRow(tr("Global BPM"), tr("One BPM for all patches. Change it under Pedal → Tempo or on the pedal: Global > Global BPM."),
                                    tr("On: every patch plays one shared BPM. Off: each patch keeps its own BPM. This only sets the "
                                       "start on a new install or after a factory reset; an updated pedal keeps its setting. You can "
                                       "change it any time under Pedal → Tempo or on the pedal: Global > Global BPM."))
        self.loud_count_in = ToggleRow(tr("Loud count-in"), tr("The looper counts in with a bell on every beat, not with the hi-hat."),
                                       tr("Before a loop is recorded the pedal can count one bar. On: every beat is a ride bell, and the first "
                                          "has a kick with it. For a loud room, or drum sounds with a quiet hi-hat."))
        self.has_looper = ToggleRow(tr("Looper"), tr("Hold both footswitches to open it."),
                                    tr("Off: the Looper cannot be opened, not even by accident. It frees no memory for effects."))
        self.has_drum_machine = ToggleRow(tr("Drum machine"), tr("The DRUM button starts and stops it."),
                                          tr("Off: the DRUM button does nothing and the drums never play."))
        self.saved_options = {}                             # settings key -> (switch row, default)
        self.reset_btn = QPushButton(tr("Reset to defaults"))
        self.reset_btn.setProperty("link", True)
        self.reset_btn.clicked.connect(self.reset_options)
        self.options_card.layout().addWidget(self.reset_btn, 0, Qt.AlignLeft)
        for key in ("fine_master", "live_preview", "left_hold_tap", "global_bpm", "has_looper", "has_drum_machine"):
            row = getattr(self, key)
            self._remember_option(key, row, True)           # on by default, all but the count-in
            self.options_card.body.addWidget(row)
        self._remember_option("loud_count_in", self.loud_count_in, False)
        self.options_card.body.addWidget(self.loud_count_in)
        self.options_card.body.insertWidget(2, self.drum_kit)   # hidden: "Make it yours" has a row for it
        self.fine_master_note, self.live_preview_note = self.fine_master, self.live_preview

        self.theme_card = ScreenThemeCard(settings)
        self.names_card = Card(tr("Effect names"))
        self.names_card.body.addWidget(label(tr("On the pedal's screen and in the app. To change them later, generate and install the "
                                                "firmware again."), role="small"))
        self.effect_names = Segments((("gear", tr("Real gear")), ("classic", tr("Classic"))),
                                     self.settings.value("options/effect_names", "gear", str))
        self.effect_names.changed.connect(lambda v_: self.settings.setValue("options/effect_names", v_))
        self.names_card.body.addWidget(self.effect_names)
        self.names_card.body.addWidget(label(tr("Real gear: Ibanez TS-808, Marshall JCM800. Classic: Green OD, UK 800, as before 0.6."),
                                             role="small"))
        self.left.addWidget(self.names_card)
        self.left.addWidget(self.theme_card)

        self.presets_card = Card(tr("Valeton presets"))
        top = QHBoxLayout()
        top.addWidget(label(tr("Put Valeton .prst presets in slots P01, P02, …"), role="small"), 1)
        top.addWidget(help_button(
            tr("Add presets from the Valeton editor (.prst files). They are converted to OpenGP100 presets and installed in "
               "slots P01, P02, ... in the order of the list (up to 99). Drag them to change the order, or press Alt+Up and Alt+Down; "
               "Delete removes the selected ones. A slot shows its installed preset until you save "
               "something else there; a factory reset brings them back. With none added, every slot starts empty.")))
        self.presets_card.body.addLayout(top)
        row = QWidget()
        rl = QHBoxLayout(row)
        rl.setContentsMargins(0, 0, 0, 0)
        self.add_presets_btn = QPushButton(tr("Add preset files..."))
        self.add_presets_btn.clicked.connect(self.choose_preset_files)
        self.clear_presets_btn = QPushButton(tr("Clear"))
        self.clear_presets_btn.clicked.connect(self.clear_presets)
        self.remove_presets_btn = QPushButton(tr("Remove"))
        self.remove_presets_btn.clicked.connect(lambda: self.remove_presets(self.preset_list.rows()))
        rl.addWidget(self.add_presets_btn)
        rl.addWidget(self.remove_presets_btn)
        rl.addWidget(self.clear_presets_btn)
        rl.addStretch(1)
        self.presets_card.body.addWidget(row)
        self.preset_list = PresetList()
        self.preset_list.setAccessibleName(tr("Valeton presets"))
        self.preset_list.moveAsked.connect(self.move_presets)
        self.preset_list.removeAsked.connect(self.remove_presets)
        self.preset_list.itemSelectionChanged.connect(self._enable_preset_buttons)
        self.presets_card.body.addWidget(self.preset_list)
        self.presets_info = label("", role="small")
        self.presets_card.body.addWidget(self.presets_info)
        self.left.addWidget(self.presets_card)
        self._show_presets()

        self.wire_media(MediaCard("gpba", settings))
        self.left.addWidget(self.media)
        self.finish()
        self._fill_versions()

    # -- versions + switches
    def _fill_versions(self):
        self.current = latest(self.firmwares)
        if not self.current:
            self.notes.setText(tr("No firmware is installed in this copy of the app. Reinstall the app."))
            self.options_card.hide()
            self.effects_card.hide()
            self.theme_card.hide()
            return
        self._version_changed()

    def current_firmware(self):
        return self.current

    def _version_changed(self):
        fw = self.current_firmware()
        if not fw:
            return
        self.version_label.setText(f"{fw.label} {fw.version}")
        self.notes.setText(tr(fw.notes or ""))
        self.effects_card.set_firmware(fw)
        has_drums = "drum samples" in {f.name for f in fw.fills}     # only builds that have the drum-sample region
        self.has_drums = has_drums
        self.drum_kit.hide()
        while self.options_card.body.count() > 8:           # keep the fixed rows (fine MASTER, live preview, drum kit, left-hold tap tempo, Global BPM, Looper, drums, count-in)
            it = self.options_card.body.takeAt(8)
            if it.widget():
                it.widget().deleteLater()
        has_fine = features.supports_fine_master(fw.load())
        self.fine_master.setVisible(has_fine)
        self.fine_master_note.setVisible(has_fine)
        has_preview = features.supports_live_preview_switch(fw.load())
        self.live_preview.setVisible(has_preview)
        self.live_preview_note.setVisible(has_preview)
        has_left_hold = features.supports_left_hold_tap_tempo(fw.load())
        self.left_hold_tap.setVisible(has_left_hold)
        has_global_bpm = features.supports_global_bpm_default(fw.load())
        self.global_bpm.setVisible(has_global_bpm)
        has_loud_count_in = features.supports_loud_count_in(fw.load())
        self.loud_count_in.setVisible(has_loud_count_in)
        can_leave_out = features.supports_leaving_out(fw.load())
        self.has_looper.setVisible(can_leave_out)
        self.has_drum_machine.setVisible(can_leave_out)
        self.feature_boxes = {}
        for ft in fw.features:
            row = ToggleRow(tr(ft.label), tr(ft.description or ""))
            self._remember_option(f"feature_{ft.id}", row, ft.default)
            self.options_card.body.addWidget(row)
            self.feature_boxes[ft.id] = row
        self.options_card.setVisible(bool(fw.features) or has_fine or has_preview or has_left_hold or has_global_bpm or has_loud_count_in or can_leave_out)
        self.names_card.setVisible(features.supports_classic_names(fw.load()))
        self.theme_card.setVisible(features.supports_screen_theme(fw.load()))
        self.takes_presets = features.supports_presets(fw.load())
        self.presets_card.setVisible(self.takes_presets)
        self.refresh()

    # -- options: the switches start as they were last time
    def _remember_option(self, key, row, default):
        self.saved_options[key] = row, default
        row.setChecked(self.settings.value(f"options/{key}", default, type=bool))

        def changed(on):
            self.settings.setValue(f"options/{key}", on)
            self._show_reset()
        row.toggle.toggled.connect(changed)
        self._show_reset()

    def _show_reset(self):
        self.reset_btn.setVisible(self.drum_kit.id != drums.USUAL or any(row.isChecked() != default for row, default in self.saved_options.values()))

    def reset_options(self):
        for row, default in self.saved_options.values():
            row.setChecked(default)
        self.drum_kit.choose(drums.USUAL)

    # -- presets
    def choose_preset_files(self):
        start = self.settings.value("preset_dir", str(Path.home()))
        paths, _ = QFileDialog.getOpenFileNames(self, tr("Choose preset files"), start,
                                                tr("Valeton presets") + " (*.prst);;" + tr("All files") + " (*)")
        if paths:
            self.settings.setValue("preset_dir", str(Path(paths[0]).parent))
            self.add_preset_files(paths)

    def add_preset_files(self, paths):
        """Convert .prst files and append their presets. Returns the error text (empty if all went well)."""
        errors, added = [], []
        for path in paths:
            try:
                new, bad = presets_mod.read_prst(path)
            except presets_mod.PresetError as e:
                errors.append(str(e))
                continue
            if bad:
                errors.append(tr("{file}: {added} of {total} added; not added:", file=Path(path).name, added=len(new), total=len(new) + len(bad))
                              + "\n" + "\n".join(bad))
            if not new:
                continue
            room = presets_mod.MAX_PRESETS - len(self.presets)
            if len(new) > room:
                errors.append(trn(room, "{file}: only {n} more preset(s) fit; the rest were skipped",
                                  "{file}: only {n} more preset(s) fit; the rest were skipped", file=Path(path).name))
                new = new[:room]
            self.presets += new
            added += new
        self._presets_changed()
        if errors:
            QMessageBox.warning(self, tr("Some presets were not added"), "\n".join(errors))
        notes = [f"{p.name}: {w}" for p in added for w in p.warnings]
        if notes:                                          # tell the user right away what the conversion had to change
            box = QMessageBox(QMessageBox.Warning, tr("Some presets were changed"),
                              tr("{n} change(s) were needed to make your presets work on the pedal. "
                                 "They will sound slightly different from the originals. See Details.", n=len(notes)), QMessageBox.Ok, self)
            box.setDetailedText("\n".join(notes))
            box.exec()
        return "\n".join(errors)

    def clear_presets(self):
        self.presets = []
        self._presets_changed()

    def remove_presets(self, rows):
        if not rows:
            return
        gone = set(rows)
        self.presets = [p for i, p in enumerate(self.presets) if i not in gone]
        self._presets_changed([min(rows[0], len(self.presets) - 1)] if self.presets else [])

    def move_presets(self, rows, to):
        """Put the presets of these rows, in their order, in front of row `to` (as it is now)."""
        if not rows:
            return
        moved = set(rows)
        above = [p for i, p in enumerate(self.presets) if i < to and i not in moved]
        below = [p for i, p in enumerate(self.presets) if i >= to and i not in moved]
        self.presets = above + [self.presets[i] for i in rows] + below
        self._presets_changed(list(range(len(above), len(above) + len(rows))))

    def _presets_changed(self, selected=()):
        self._show_presets(selected)
        self.refresh()                                     # they share their space with the animation

    def _enable_preset_buttons(self):
        self.clear_presets_btn.setEnabled(bool(self.presets))
        self.remove_presets_btn.setEnabled(bool(self.preset_list.rows()))

    def _show_presets(self, selected=()):
        self.preset_list.show_names([p.name for p in self.presets], selected)
        self._enable_preset_buttons()
        self.effects_card.set_presets([p.record for p in self.presets])
        if not self.presets:
            self.presets_info.setText(tr("No presets added."))
            return
        notes = [f"{p.name}: {w}" for p in self.presets for w in p.warnings]
        text = tr("{used} of {total} slots used", used=len(self.presets), total=presets_mod.MAX_PRESETS)
        if notes:
            text += "\n\n" + trn(len(notes), "{n} adjustment(s):", "{n} adjustment(s):") + "\n" + "\n".join(notes)
        self.presets_info.setText(text)

    # -- state
    def refresh(self):
        self.drum_kit.refresh()
        too_big = self._show_space()
        can = bool(self.current_firmware()) and self.get_parts() is not None and self.media.ready
        self.generate.setEnabled(can and not too_big)
        self.update_btn.setEnabled(can and not too_big)
        self._show_rows()
        self.why.setText(too_big if can and too_big else self.hint_text(tr("About 2 minutes. Your presets and settings stay.")))

    def _info(self, text, _permille):
        self.panel.info.setText(text)

    def _presets_in_file(self) -> list:
        return [p.record for p in self.presets] if self.takes_presets else []

    def _show_space(self) -> str:
        """The bar below the preview: animation and presets lie in the same part of the update file. -> what to do if they do not fit, or ""."""
        if not self.media.ready:
            self.panel.show_space(0, F.AREA_BYTES, "")
            return ""
        presets, room = len(self._presets_in_file()), F.AREA_BYTES
        used = update_file.area_needed(self.media.animation_bytes, presets)
        values = {"used": -(-used // 1024), "room": room // 1024}
        if not presets:
            text = tr("{used} KB of {room} KB used", **values)
        elif self.media.uses_animation:
            text = trn(presets, "{used} KB of {room} KB used: animation and {n} preset", "{used} KB of {room} KB used: animation and {n} presets", **values)
        else:
            text = trn(presets, "{used} KB of {room} KB used: {n} preset", "{used} KB of {room} KB used: {n} presets", **values)
        self.panel.show_space(used, room, text)
        if used <= room:
            return ""
        over = -((room - used) // 1024)
        return tr("Too big by {over} KB: remove presets or make the animation shorter.", over=over) if presets else \
            tr("Too big by {over} KB: make the animation shorter.", over=over)

    def selected_patches(self):
        fw = self.current_firmware()
        return [p for ft in fw.features if self.feature_boxes.get(ft.id) and self.feature_boxes[ft.id].isChecked()
                for p in ft.patches]

    def build_bytes(self) -> bytes:
        fw = self.current_firmware()
        recs = self._presets_in_file()
        sec0 = self.effects_card.section0(fw.load())
        flags = None
        if features.supports(sec0):
            flags = features.read(sec0) or 0
            if features.supports_fine_master(sec0):
                flags = (flags | features.FINE_MASTER_VOLUME) if self.fine_master.isChecked() else (flags & ~features.FINE_MASTER_VOLUME)
            if features.supports_live_preview_switch(sec0):       # the flag turns the preview OFF; it is on unless unticked
                flags = (flags & ~features.NO_LIVE_PREVIEW) if self.live_preview.isChecked() else (flags | features.NO_LIVE_PREVIEW)
            if features.supports_left_hold_tap_tempo(sec0):
                flags = (flags | features.LEFT_HOLD_TAP_TEMPO) if self.left_hold_tap.isChecked() else (flags & ~features.LEFT_HOLD_TAP_TEMPO)
            if features.supports_global_bpm_default(sec0):        # the flag turns Global BPM OFF; it is on unless unticked
                flags = (flags & ~features.PATCH_BPM_DEFAULT) if self.global_bpm.isChecked() else (flags | features.PATCH_BPM_DEFAULT)
            if features.supports_loud_count_in(sec0):
                flags = (flags | features.LOUD_COUNT_IN) if self.loud_count_in.isChecked() else (flags & ~features.LOUD_COUNT_IN)
            if features.supports_leaving_out(sec0):
                for row, flag in ((self.has_looper, features.NO_LOOPER), (self.has_drum_machine, features.NO_DRUMS)):
                    flags = (flags & ~flag) if row.isChecked() else (flags | flag)
            if features.supports_classic_names(sec0):
                classic = self.effect_names.value() == "classic"
                flags = (flags | features.CLASSIC_NAMES) if classic else (flags & ~features.CLASSIC_NAMES)
        kit = self.drum_kit.build() if self.has_drums else None
        return update_file.compose(sec0, self.get_parts(), self.media.animation, self.selected_patches(),
                                   flags=flags, fills=fw.fills, presets=recs, drums=kit,
                                   theme=self.theme_card.theme() if features.supports_screen_theme(sec0) else None)

    def default_name(self):
        return f"GP100_{self.current_firmware().id}{'_animation' if self.media.uses_animation else ''}.bin"

    def generate_file(self):
        dst = self.save_dialog(self.default_name())
        if dst and self._make_file(dst):
            self.done_message(dst)

    def _make_file(self, dst) -> bool:
        try:
            Path(dst).write_bytes(self.build_bytes())
            check = update_file.inspect(dst)
            if not (check.ok and check.supports_animation):
                raise RuntimeError(tr("the generated file failed its self-check: {reason}", reason=check.message))
        except Exception as e:                            # noqa: BLE001
            QMessageBox.critical(self, tr("Could not generate the firmware"), str(e))
            return False
        self.settings.setValue("last_package_kit", json.dumps([str(dst), *self.drum_kit.kits.state()] if self.has_drums else []))
        self.settings.setValue("last_package", str(dst))       # the Update pedal page starts with it next time
        self.generated.emit(str(dst))                     # and shows it now, whatever it had before
        return True

    def done_message(self, dst):
        box = QMessageBox(QMessageBox.Information, tr("Firmware ready"), tr("Saved {file}.", file=Path(dst).name), parent=self)
        install = box.addButton(tr("Install on pedal…"), QMessageBox.AcceptRole)
        box.addButton(QMessageBox.Close)
        box.setDefaultButton(install)
        box.exec()
        if box.clickedButton() is install:
            self.installRequested.emit(str(dst))


# --------------------------------------------------------------------------------------------- mode 2: original firmware + mods
class StockPage(BasePage):
    def __init__(self, settings, get_parts):
        super().__init__(tr("Original firmware + mods"), tr("Valeton's own V2.1 firmware with a few changes. Pick what you want."),
                         settings, get_parts)
        c = Card(tr("Changes"))
        self.wah = QCheckBox(tr("V-Wah and C-Wah in the modulation slot"))
        c.body.addWidget(self.wah)
        c.body.addWidget(label(tr("Adds the two pedal wahs to the MOD slot (replacing Sine and Triangle Trem), so you can run a wah "
                                  "and a compressor together. The PC editor still shows the old names."), role="small"))
        self.volume = QCheckBox(tr("Finer MASTER volume steps"))
        c.body.addWidget(self.volume)
        c.body.addWidget(label(tr("Makes the quiet end of the MASTER knob much finer: the new 20 is about as loud as the old 2. "
                                  "The loudest setting is unchanged."), role="small"))
        self.about = QCheckBox(tr("Custom text on the About screen"))
        c.body.addWidget(self.about)
        self.about_fields = QWidget()
        af = QVBoxLayout(self.about_fields)
        af.setContentsMargins(28, 0, 0, 0)
        af.setSpacing(8)
        self.lines = []
        for key, default in (("line1", "Modded firmware"), ("line2", "gp100-mods"), ("line3", "My build")):
            e = QLineEdit()
            e.setMaxLength(about_text.LIMITS[key])
            e.setText(default[:about_text.LIMITS[key]])
            e.setPlaceholderText(trn(about_text.LIMITS[key], "up to {n} characters", "up to {n} characters"))
            self.lines.append(e)
            af.addWidget(e)
        af.addWidget(label(tr("Letters, digits and punctuation only. The version number is no longer shown."), role="small"))
        self.about_fields.setVisible(False)
        self.about.toggled.connect(self.about_fields.setVisible)
        c.body.addWidget(self.about_fields)
        self.left.addWidget(c)

        self.wire_media(MediaCard("gif", settings))
        self.left.addWidget(self.media)
        self.finish()

    def refresh(self):
        self.generate.setEnabled(self.get_parts() is not None and self.media.ready)
        self.why.setText(self.hint_text(self.erase_note))

    def build_bytes(self) -> bytes:
        data = self.get_parts().file
        if self.wah.isChecked():
            data = wah_in_mod.apply(data)
        if self.media.gif:
            data = boot_gif.install(data, self.media.gif)
        if self.about.isChecked():
            data = about_text.apply(data, *[e.text() for e in self.lines])
        if self.volume.isChecked():
            data = master_volume.apply(data)
        return data

    def default_name(self):
        return "GP100_V2.1_mod.bin"

    def generate_file(self):
        dst = self.save_dialog(self.default_name())
        if not dst:
            return
        try:
            out = self.build_bytes()
            if not frmw.parse(out)["ok"]:
                raise RuntimeError(tr("the generated file failed its self-check"))
            Path(dst).write_bytes(out)
        except Exception as e:                            # noqa: BLE001
            QMessageBox.critical(self, tr("Could not generate the firmware"), tr(str(e)))
            return
        self.done_message(dst)
