"""The first page: what one can do here, what one did last, and the pedal."""
from __future__ import annotations

import threading
from datetime import date, timedelta

from PySide6.QtCore import QLocale, QPointF, QRectF, Qt, QTimer, Signal
from PySide6.QtGui import QColor, QFont, QPainter, QPen
from PySide6.QtWidgets import QHBoxLayout, QSizePolicy, QVBoxLayout, QWidget

from gp100mods import pedal
from gp100mods.editor.protocol import PROTOCOL_VERSION
from gp100mods.fxbuilder import library
from gp100mods.i18n import language, tr
from gp100mods.music.exercises import BEGINNER, BY_ID, EXERCISES, LEVELS, suggest

from . import effect_icons, theme
from .editor_page import LAST_PRESET, SEEN
from .learn_widgets import bars_text, button, scrolled
from .look import Dot
from .pieces import Panel, Ring, quiet, soft
from .progress_page import duration
from .theme import C
from .widgets import app_settings, label

LOOK_MS = 2000


class Again(Panel):
    """Something to go on with: what kind it is, its name, a result, and a button. A click anywhere on it does the same."""
    clicked = Signal()

    def __init__(self, kind: str):
        super().__init__(margins=(22, 16, 22, 16), spacing=10)
        self.setCursor(Qt.PointingHandCursor)
        row = QHBoxLayout()
        texts = QVBoxLayout()
        texts.setSpacing(3)
        self.title, self.text = label("", role="h2"), label("", role="small")
        texts.addWidget(label(kind, role="small", wrap=False))
        texts.addWidget(self.title)
        texts.addWidget(self.text)
        row.addLayout(texts, 1)
        self.ring = Ring(None, 50)
        row.addWidget(self.ring, 0, Qt.AlignTop)
        self.body.addLayout(row)
        self.body.addStretch(1)
        self.button = soft(tr("Start"), self.clicked.emit)
        self.body.addWidget(self.button, 0, Qt.AlignLeft)

    def show_texts(self, title: str, text: str, action: str, result=None):
        self.title.setText(title)
        self.text.setText(text)
        self.button.setText(action)
        self.button.setAccessibleName(f"{action}: {title}")
        self.ring.setVisible(result is not None)
        if result is not None:
            self.ring.set_value(result)

    def mouseReleaseEvent(self, e):
        if e.button() == Qt.LeftButton and self.rect().contains(e.position().toPoint()):
            self.clicked.emit()


class ChainPicture(QWidget):
    """The effects of a preset, only to look at."""
    GAP = 34

    def __init__(self):
        super().__init__()
        self.effects = []                                     # [(family, index or None, on)]
        self.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Fixed)
        self.setFixedHeight(120)

    def show_effects(self, effects: list):
        if effects != self.effects:
            self.effects = effects
            self.updateGeometry()
            self.update()

    def _pictures(self) -> list:
        """As large as they fit, in whole pixels of their own."""
        for scale in (4, 3, 2, 1):
            pictures = [effect_icons.pixmap(family, index, scale) for family, index, _ in self.effects]
            if sum(p.width() for p in pictures) + self.GAP * (len(pictures) - 1) <= self.width():
                break
        return pictures

    def paintEvent(self, _):
        if not self.effects:
            return
        p = QPainter(self)
        x, middle, pictures = 0, self.height() / 2, self._pictures()
        for i, (picture, (_, _, on)) in enumerate(zip(pictures, self.effects)):
            p.setOpacity(1 if on else .3)
            p.drawPixmap(round(x), round(middle - picture.height() / 2), picture)
            p.setOpacity(1)
            x += picture.width()
            if i + 1 < len(pictures):
                p.setPen(QPen(QColor(C["off"]), 2))
                p.drawLine(QPointF(x + 7, middle), QPointF(x + self.GAP - 7, middle))
            x += self.GAP


class WeekDays(QWidget):
    """Monday to Sunday: on which days one practised."""

    def __init__(self):
        super().__init__()
        self.done, self.today = set(), 0
        self.setFixedSize(266, 44)

    def show_days(self, done: set, today: int):
        """Days of the week, 0 = Monday."""
        self.done, self.today = done, today
        names = [QLocale(language()).dayName(d + 1, QLocale.LongFormat) for d in sorted(done)]
        self.setAccessibleName(", ".join(names))
        self.update()

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        font = QFont(self.font())
        font.setPixelSize(11)
        p.setFont(font)
        for d in range(7):
            x = 19 + 38 * d
            p.setPen(Qt.NoPen)
            p.setBrush(QColor(C["accent" if d in self.done else "track"]))
            p.drawEllipse(QPointF(x, 12), 11, 11)
            if d in self.done:
                p.setPen(QPen(QColor(C["on_accent"]), 2.2, Qt.SolidLine, Qt.RoundCap, Qt.RoundJoin))
                p.drawPolyline([QPointF(x - 4.5, 12.5), QPointF(x - 1.2, 15.8), QPointF(x + 5, 8.8)])
            p.setPen(QColor(C["text" if d == self.today else "muted"]))
            p.drawText(QRectF(x - 19, 28, 38, 15), Qt.AlignCenter, QLocale(language()).dayName(d + 1, QLocale.NarrowFormat))


class HomePage(QWidget):
    """What one did last, ready to go on with; nothing here that the menu beside it says already."""
    _looked = Signal(str)

    def __init__(self, studio, editor, look=pedal.kind):
        super().__init__()
        self.studio, self.window_, self.editor, self.look = studio, studio.window, editor, look
        self.kind, self._looking, self.why = pedal.NONE, False, ""
        inner = QWidget()
        v = QVBoxLayout(inner)
        v.setContentsMargins(0, 0, 0, 0)
        v.setSpacing(14)
        self.title = label("", role="h1")
        v.addWidget(self.title)

        self.install = Panel(hero=True, margins=(24, 20, 24, 20))
        row = QHBoxLayout()
        row.setSpacing(18)
        texts = QVBoxLayout()
        texts.setSpacing(3)
        texts.addWidget(label(tr("Put OpenGP100 on your pedal"), role="h2"))
        self.install_text = label("", role="small")
        texts.addWidget(self.install_text)
        row.addLayout(texts, 1)
        self.install_btn = button(tr("Install OpenGP100"), self._install, primary=True)
        row.addWidget(self.install_btn)
        self.install.body.addLayout(row)
        v.addWidget(self.install)

        self.preset = Panel(hero=True, margins=(28, 20, 28, 18))      # the preset, as big as what one most likely came for
        row = QHBoxLayout()
        texts = QVBoxLayout()
        texts.setSpacing(2)
        self.preset_slot, self.preset_name = label("", muted=True, wrap=False), label("", role="huge", wrap=False)
        texts.addWidget(self.preset_slot)
        texts.addWidget(self.preset_name)
        row.addLayout(texts, 1)
        self.open_btn = button(tr("Open"), self._open_preset, primary=True)
        row.addWidget(self.open_btn, 0, Qt.AlignVCenter)
        self.preset.body.addLayout(row)
        self.chain = ChainPicture()
        self.preset.body.addWidget(self.chain)
        v.addWidget(self.preset)

        row = QHBoxLayout()
        row.setSpacing(14)
        self.practised, self.next, self.effect = Again(tr("Play it again")), Again(tr("Next exercise")), Again(tr("Your effect"))
        self.practised.clicked.connect(lambda: self.window_.practise_again(self.entry))
        self.next.clicked.connect(lambda: self.window_.practise_again({"kind": "exercise", "id": self.exercise.id}))
        self.effect.clicked.connect(self._open_effect)
        for c in (self.practised, self.next, self.effect):
            row.addWidget(c, 1)
        v.addLayout(row)

        self.week = Panel(margins=(22, 12, 14, 12))
        row = QHBoxLayout()
        row.setSpacing(28)
        texts = QVBoxLayout()
        texts.setSpacing(2)
        texts.addWidget(label(tr("This week"), role="small", wrap=False))
        self.week_time = label("", role="section", wrap=False)
        texts.addWidget(self.week_time)
        row.addLayout(texts)
        self.days = WeekDays()
        row.addWidget(self.days)
        row.addStretch(1)
        row.addWidget(quiet(tr("My progress") + "  ›", self.window_.show_progress))
        self.week.body.addLayout(row)
        v.addWidget(self.week)

        self.trouble = Panel(margins=(18, 10, 14, 10))               # only when the pedal is not there, or older than the app
        row = QHBoxLayout()
        row.setSpacing(10)
        self.dot = Dot()
        row.addWidget(self.dot, 0, Qt.AlignVCenter)
        self.state = label("", role="strong", wrap=False)
        row.addWidget(self.state)
        self.state_note = label("", role="small")
        row.addWidget(self.state_note, 1)
        self.update_btn = soft(tr("Firmware"), lambda: self.window_.show_page(0))
        row.addWidget(self.update_btn)
        self.trouble.body.addLayout(row)
        v.addWidget(self.trouble)
        v.addStretch(1)
        out = QVBoxLayout(self)
        out.setContentsMargins(0, 0, 0, 0)
        out.addWidget(scrolled(inner))

        self._looked.connect(self._saw)
        self.timer = QTimer(self)
        self.timer.setInterval(LOOK_MS)
        self.timer.timeout.connect(self._look)
        editor.pedalState.connect(self._pedal_state)
        editor.presetRemembered.connect(self._show_last)
        editor.presetPlays.connect(lambda *_: self._show_last())
        theme.changed.signal.connect(self._draw)
        self._show_last()
        self._show_pedal()

    def showEvent(self, e):
        super().showEvent(e)
        self._show_last()
        self._show_pedal()
        self._look()
        self.timer.start()

    def hideEvent(self, e):
        super().hideEvent(e)
        self.timer.stop()

    def _draw(self):
        self._show_pedal()

    # ---- the pedal
    def _pedal_state(self, _ok, why):
        self.why = why
        self._show_pedal()

    def _look(self):
        """What is on the cable, only by its name: the port belongs to the Effects page's connection."""
        if self.editor.connected_ok or self._looking:
            return
        self._looking = True

        def ask():
            try:
                kind = self.look()
            except Exception:                                 # noqa: BLE001 - no MIDI library, no permission: the Firmware page explains it
                kind = pedal.OTHER
            try:
                self._looked.emit(kind)
            except RuntimeError:                              # the window is gone
                pass
        threading.Thread(target=ask, daemon=True).start()

    def _saw(self, kind):
        self._looking, self.kind = False, kind
        self._show_pedal()

    def _show_pedal(self):
        ok = self.editor.connected_ok
        kind = pedal.OPENGP100 if ok else self.kind
        older = ok and self.editor.protocol < PROTOCOL_VERSION
        self.dot.set_color(C["warn"] if older else C["ok"] if ok else C["muted"] if kind == pedal.NONE else C["warn"])
        self.state.setText(tr("Connected") if ok else tr("Not connected") if kind == pedal.NONE else
                           {pedal.STOCK: tr("Valeton's firmware"), pedal.RECOVERY: tr("Recovery mode")}.get(kind, tr("Connecting…")))
        self.state_note.setText(
            tr("Its OpenGP100 is older than this app: some things need a newer one.") if older else
            tr("OpenGP100, new enough for everything in this app") if ok else
            tr("Connect the GP-100 by USB and switch it on. This page notices it by itself.") if kind == pedal.NONE else
            "" if kind in (pedal.STOCK, pedal.RECOVERY) else self.why)
        self.trouble.setVisible(older or not ok)
        self.update_btn.setVisible(older)
        bare = kind in (pedal.STOCK, pedal.RECOVERY)
        self.install.setVisible(bare or kind == pedal.NONE and not app_settings().value(SEEN, False, type=bool))
        self.install_text.setText(
            tr("Your pedal runs Valeton's own firmware. The effects, the tuner and the editing in this app need OpenGP100. Going back is possible at any "
               "time.") if kind == pedal.STOCK else
            tr("Your pedal waits in recovery mode for a firmware.") if kind == pedal.RECOVERY else
            tr("The effects, the tuner and the editing in this app need this free firmware. The app builds it and installs it over USB; going back to "
               "Valeton's own is possible at any time."))

    def _install(self):
        self.window_.show_page(self.window_.install_page())

    # ---- what was there last
    def _show_last(self):
        slot, name = app_settings().value(LAST_PRESET + "/slot", -1, int), app_settings().value(LAST_PRESET + "/name", "", str)
        self.slot, patch = slot, self.editor.patch
        self.preset_name.setText(name or tr("(no name)"))
        self.preset_slot.setText(tr("Preset {slot}", slot=f"{slot + 1:02d}"))
        self.chain.show_effects([(b.family, b.effect.index if b.effect else None, b.enabled) for b in patch.blocks] if patch and self.editor.position == slot else [])
        self.chain.setVisible(bool(self.chain.effects))
        self.preset.setVisible(slot >= 0)
        history = self.studio.history
        self.entry = next((h for h in reversed(history) if h.get("kind") != "exercise" or h["id"] in BY_ID), None)
        if self.entry is not None:
            exercise = self.entry.get("kind") == "exercise"
            best = max((h["overall"] for h in history if h["id"] == self.entry["id"] and h.get("overall") is not None), default=None)
            worst = self.entry.get("worst")
            self.practised.show_texts(tr(self.entry["title"]) if exercise else self.entry["title"],
                                      (tr("Exercise") if exercise else tr("Song")) + ("  ·  " + tr("hardest: {bars}", bars=bars_text(*worst)) if worst else ""),
                                      tr("Start") if exercise else tr("Play along"), best)
        self.practised.setVisible(self.entry is not None)
        done = self.entry["id"] if self.entry else None
        self.exercise = next((e for e in suggest(history, app_settings().value("practice/level", BEGINNER, int) or BEGINNER, 3) if e.id != done), EXERCISES[0])
        self.next.show_texts(tr(self.exercise.title), tr(LEVELS[self.exercise.level]), tr("Start"))
        try:
            mine = sorted(library.my_effects(library.my_dir()), key=lambda e: e.path.stat().st_mtime)
        except OSError:
            mine = []
        self.own = next((e for e in reversed(mine) if not e.error), None)
        if self.own is not None:
            self.effect.show_texts(self.own.name, tr("Made in the Effect builder"), tr("Open"))
        self.effect.setVisible(self.own is not None)
        self.title.setText(tr("Pick up where you left off") if slot >= 0 or self.entry is not None else tr("Welcome"))
        today = date.today()
        monday = today - timedelta(days=today.weekday())
        week = [h for h in history if date.fromtimestamp(h["when"]) >= monday]
        self.days.show_days({date.fromtimestamp(h["when"]).weekday() for h in week}, today.weekday())
        self.week_time.setText(tr("{time} of practice", time=duration(sum(h.get("seconds", 0) for h in week))) if week else tr("Not practised yet"))
        self.week.setVisible(bool(history))

    def _open_preset(self):
        self.window_.show_effects()
        self.editor.go_to_preset(self.slot)

    def _open_effect(self):
        self.window_.show_builder()
        self.window_.open_effect(self.own)
