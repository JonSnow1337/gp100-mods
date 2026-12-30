"""Playing freely over chords that go round and round: nothing is recorded and nothing is marked. The neck shows which notes of the scale belong
to the chord that sounds."""
from __future__ import annotations

import time

from PySide6.QtCore import QRectF, QTimer, Qt, Signal
from PySide6.QtGui import QColor, QFont, QFontMetrics, QPainter
from PySide6.QtWidgets import QHBoxLayout, QVBoxLayout, QWidget

from gp100mods.i18n import tr, trn
from gp100mods.music import jam
from gp100mods.music.theory import SCALES, SHARPS

from .learn_widgets import Popup, RootBox, Segments, scrolled, tempo_controls
from .look import Toggle
from .neck import Neck, scale_marks
from .pieces import Panel, RoundPlay, round_button, soft, transport
from .theme import C, changed
from .widgets import NoWheelComboBox, app_settings, label

AHEAD = 0.8                                    # seconds before its end the next bar is made: as late as is safe, so that a change is heard soon


def shown(name: str) -> str:
    return name.replace("#", "♯").replace("b", "♭")


class ChordCards(QWidget):
    """The chords of the progression, one after the other; the one that sounds is large, with how much of it is over."""
    GAP, WIDER = 12, 2.0

    def __init__(self):
        super().__init__()
        self.names, self.at, self.part = [], None, 0.0
        self.setFixedHeight(150)

    def show_chords(self, names: list, at):
        self.setAccessibleName(" – ".join(names))
        self.names, self.at = names, at
        self.update()

    def set_part(self, part: float):
        self.part = part
        self.update()

    def paintEvent(self, _):
        if not self.names:
            return
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        gap = self.GAP if len(self.names) < 8 else 5
        weights = [self.WIDER if i == self.at else 1.0 for i in range(len(self.names))]
        one, x = (self.width() - gap * (len(weights) - 1)) / sum(weights), 0.0
        for i, (name, weight) in enumerate(zip(self.names, weights)):
            now, w = i == self.at, one * weight
            p.setPen(Qt.NoPen)
            p.setBrush(QColor(C["raised" if now else "card"]))
            p.drawRoundedRect(QRectF(x, 0, w, self.height()), 14, 14)
            font = QFont(self.font())
            font.setBold(True)
            font.setPixelSize(56 if now else 30)
            width = QFontMetrics(font).horizontalAdvance(name)
            if width > w - 12:
                font.setPixelSize(max(12, int(font.pixelSize() * (w - 12) / width)))
            p.setFont(font)
            p.setPen(QColor(C["text" if now else "muted"]))
            p.drawText(QRectF(x, 0, w, self.height() - (24 if now else 0)), Qt.AlignCenter, name)
            if now:
                line = QRectF(x + 20, self.height() - 26, w - 40, 5)
                p.setPen(Qt.NoPen)
                p.setBrush(QColor(C["track"]))
                p.drawRoundedRect(line, 2.5, 2.5)
                if self.part > 0:
                    p.setBrush(QColor(C["accent"]))
                    p.drawRoundedRect(QRectF(line.x(), line.y(), max(5.0, line.width() * min(1.0, self.part)), 5), 2.5, 2.5)
            x += w + gap


class JamPage(QWidget):
    back = Signal()
    _starts = Signal(int, float)               # from the player's thread: which start of ours, and when the bar will be heard
    _failed = Signal(int, str)

    def __init__(self, studio):
        super().__init__()
        self.studio, self.player, self.run = studio, None, 0
        self.round, self.at = [], 0                                 # a chord for every bar; the one to be made next
        self.now, self.coming = None, None                          # the chord that sounds, and the one after it when it is made already
        s = app_settings()
        inner = QWidget()
        v = QVBoxLayout(inner)
        v.setContentsMargins(0, 0, 0, 0)
        v.setSpacing(14)
        top = QHBoxLayout()
        top.setSpacing(10)
        top.addWidget(round_button("‹", tr("All exercises"), self._leave))
        top.addWidget(label(tr("Play over chords"), role="h1", wrap=False))
        top.addStretch(1)
        self.root = RootBox(s.value("jam/root", "A", str))
        self.root.chosen.connect(lambda _: self._chosen())
        top.addWidget(self.root)
        self.scale = NoWheelComboBox()
        self.scale.setAccessibleName(tr("Scale"))
        for scale in SCALES.values():
            if jam.progressions(scale):
                self.scale.addItem(tr(scale.name), scale.id)
        self.scale.setCurrentIndex(max(0, self.scale.findData(s.value("jam/scale", "minor_pentatonic", str))))
        self.scale.activated.connect(lambda _: self._chosen())
        top.addWidget(self.scale)
        self.chords = NoWheelComboBox()
        self.chords.setAccessibleName(tr("Chords"))
        self.chords.setSizeAdjustPolicy(NoWheelComboBox.AdjustToMinimumContentsLengthWithIcon)
        self.chords.setMinimumContentsLength(16)
        self.chords.activated.connect(lambda _: self._chosen())
        top.addWidget(self.chords)
        self.options_btn = soft(tr("Options"))
        top.addWidget(self.options_btn)
        v.addLayout(top)
        v.addWidget(label(tr("The chords go round and round, and you play what you like: nothing is marked. On the neck the notes of the chord "
                             "that sounds are bright, the rest of the scale is pale."), muted=True))
        options = Popup(self.options_btn)
        self.bars = Segments([(1, "1"), (2, "2")], s.value("jam/bars", 1, int))
        self.bars.changed.connect(self._bars_chosen)
        options.add_row(tr("Bars per chord"), self.bars)
        self.click = Toggle()
        self.click.setAccessibleName(tr("Metronome"))
        self.click.setChecked(s.value("jam/metronome", True, bool))
        self.click.toggled.connect(lambda on: app_settings().setValue("jam/metronome", on))
        options.add_row(tr("Metronome"), self.click)

        self.tempo, self.bpm = tempo_controls(40, 240)
        self.bpm.setValue(s.value("jam/bpm", 90, int))
        self.bpm.valueChanged.connect(lambda n: app_settings().setValue("jam/bpm", n))
        self.start_btn = RoundPlay(tr("Start"), self.toggle)
        self.big, self.next = label("", role="strong", wrap=False), label("", role="small", wrap=False)
        for w in (self.big, self.next):
            w.setMinimumWidth(110)                            # what stands beside it does not move with every chord
        self.bar = transport(self.start_btn, self.big, self.next, 4, label(tr("Tempo"), role="small", wrap=False), (self.tempo, 1), self.bpm)
        self.bar.setParent(self)
        self.bar.hide()

        self.cards = ChordCards()
        v.addWidget(self.cards)
        panel = Panel(margins=(18, 18, 18, 12))
        self.neck = Neck(studio.instrument)
        panel.body.addWidget(self.neck)
        v.addWidget(panel)
        self.note = label("", muted=True)
        v.addWidget(self.note)
        v.addStretch(1)
        out = QVBoxLayout(self)
        out.setContentsMargins(0, 0, 0, 0)
        out.addWidget(scrolled(inner))
        self.now_at = self.coming_at = 0                      # the places of these two in the round, None = not in it any more
        self.heard_at, self.length = None, 1.0
        self.moving = QTimer(self)
        self.moving.setInterval(40)
        self.moving.timeout.connect(self._move)

        self._starts.connect(self._bar_starts)
        self._failed.connect(self._player_failed)
        self.feed, self.turn = QTimer(self), QTimer(self)          # the next bar must be made; the bar that was announced is heard
        for timer, call in ((self.feed, self._add), (self.turn, self._heard)):
            timer.setSingleShot(True)
            timer.setTimerType(Qt.PreciseTimer)
            timer.timeout.connect(call)
        studio.volumeChanged.connect(self._volume)
        studio.instrumentChanged.connect(self._instrument_changed)
        changed.signal.connect(self._draw)
        self._chosen(s.value("jam/chords", "", str))

    # ---- choosing: what plays follows with its next bar
    def open(self, root: str = ""):
        if root and root != self.root.root():
            self.root.set_root(root)
            self._chosen()

    def _chosen(self, progression: str | None = None):
        """Another key, scale or progression: it begins with its first chord."""
        scale, root = SCALES[self.scale.currentData()], self.root.root()
        wanted = self.chords.currentData() if progression is None else progression
        self.chords.clear()
        for p in jam.progressions(scale):
            names = [shown(c.name) for c in jam.line(scale, root, p)]
            text = (tr("12-bar blues: {chords}", chords=", ".join(dict.fromkeys(names))) if p == jam.BLUES else
                    tr("Only {chord}", chord=names[0]) if len(p) == 1 else " – ".join(names))
            self.chords.addItem(text, "-".join(map(str, p)))
        self.chords.setCurrentIndex(max(0, self.chords.findData(wanted)))
        s = app_settings()
        for key, value in (("root", root), ("scale", scale.id), ("chords", self.chords.currentData())):
            s.setValue(f"jam/{key}", value)
        self.at, self.now_at, self.coming_at = 0, None, None
        self._new_round()

    def _bars_chosen(self, bars: int):
        before = app_settings().value("jam/bars", 1, int)
        app_settings().setValue("jam/bars", bars)
        self.at = self.at // before * bars                          # the chord that sounds is not begun anew
        self.now_at, self.coming_at = (None if i is None else i // before * bars + min(i % before, bars - 1) for i in (self.now_at, self.coming_at))
        self._new_round()

    def _progression(self) -> tuple:
        return tuple(map(int, self.chords.currentData().split("-")))

    def _new_round(self):
        progression = self._progression()
        self.bars.setEnabled(progression != jam.BLUES and len(progression) > 1)
        self.round = jam.line(SCALES[self.scale.currentData()], self.root.root(), progression, self.bars.value())
        self.at %= len(self.round)
        if self.player is None:
            self._wait()
        else:
            self._show()

    def _wait(self):
        """Nothing plays: show where it will begin."""
        self.now, self.coming, self.at = self.round[0], None, 1 % len(self.round)
        self.now_at, self.heard_at = 0, None
        self.moving.stop()
        self._show()

    # ---- playing
    def toggle(self):
        if self.player is None:
            self.start()
        else:
            self.stop()

    def start(self):
        self.stop()
        self.studio.performs.emit()                                 # the app's own metronome and drums end
        self.studio.stop_playing()
        self.run += 1
        self.at, run = 0, self.run
        self.player = self.studio.player_class(lambda text: self._failed.emit(run, text), to=self.studio.output())
        self._volume()
        self.note.setText("")
        self.start_btn.setText(tr("Stop"))
        self._add()
        self.player.start()

    def _add(self):
        if self.player is None:
            return
        run, self.coming, self.coming_at = self.run, self.round[self.at], self.at
        self.at = (self.at + 1) % len(self.round)
        sound = jam.bar(self.coming, self.bpm.value(), self.click.isChecked())
        self.length = len(sound) / jam.RATE
        self.player.add(sound, lambda when: self._starts.emit(run, when))

    def _bar_starts(self, run, when):
        if run != self.run or self.player is None:                  # of a player that was stopped meanwhile
            return
        self.feed.start(round((self.length - min(AHEAD, self.length / 2)) * 1000))
        self.turn.start(max(0, round((when - time.perf_counter()) * 1000)))

    def _heard(self):
        self.now, self.coming = self.coming, None
        self.now_at, self.heard_at = self.coming_at, time.perf_counter()
        self.moving.start()
        self._show()

    def _volume(self):
        if self.player is not None:
            self.player.gain = self.studio.volume()

    def _player_failed(self, run, text):
        if run == self.run and self.player is not None:
            self.stop()
            self.note.setText(tr(text))

    def stop(self):
        player, self.player = self.player, None
        if player is None:
            return
        self.feed.stop()
        self.turn.stop()
        player.stop()
        self.start_btn.setText(tr("Start"))
        self._wait()

    # ---- showing
    def _show(self):
        ahead = ([self.coming] if self.coming else []) + self.round[self.at:] + self.round[:self.at]
        then = next(((c, n) for n, c in enumerate(ahead, 1) if c != self.now), None)
        self.big.setText(shown(self.now.name))
        self.next.setText(trn(then[1], "{chord} in {n} bar", "{chord} in {n} bars", chord=shown(then[0].name)) if then else "")
        progression = self._progression()
        each = len(self.round) // len(progression)
        self.cards.show_chords([shown(c.name) for c in self.round[::each]], None if self.now_at is None else self.now_at // each)
        self._move()
        self._draw()

    def _move(self):
        """How much of the chord that sounds is over."""
        if self.heard_at is None or self.now_at is None:
            self.cards.set_part(0.0)
            return
        each = len(self.round) // len(self._progression())
        self.cards.set_part((self.now_at % each + min(1.0, (time.perf_counter() - self.heard_at) / self.length)) / each)

    def _draw(self):
        g = self.studio.instrument
        marks = scale_marks(g, self.root.root(), SCALES[self.scale.currentData()])
        for (string, fret), mark in marks.items():
            mark.dim = g.pitch(string, fret) % 12 not in self.now.classes
        self.neck.show_marks(marks)

    def _instrument_changed(self):
        self.neck.set_instrument(self.studio.instrument)
        self._draw()

    def _leave(self):
        self.stop()
        self.back.emit()

    def hideEvent(self, e):
        self.stop()
        super().hideEvent(e)
