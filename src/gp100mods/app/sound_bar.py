"""The bar below every page. At its left the one play button of the app: what the page has to play, or else the metronome and the drums. At its right the
tuner, the Looper, the last minutes, and the volume with the panel for where one listens."""
from __future__ import annotations

from PySide6.QtCore import QSize, Qt, QTimer
from PySide6.QtWidgets import QHBoxLayout, QVBoxLayout, QWidget

from gp100mods.i18n import tr

from . import theme
from .last_minutes import LastMinutes, LastMinutesButton
from .look import nav_icon
from .volume import SoundPanel
from .widgets import NoWheelSlider, label

SAID_MS = 9000
LEVELS = 4                                                    # how far its parts move together in a narrow window


class SoundBar(QWidget):
    """`editor` is the EditorPage, whose connection to the pedal the drums, the tuner and MASTER use; its tools move in here."""

    def __init__(self, editor, studio, last_minutes: LastMinutes):
        super().__init__()
        self.setObjectName("soundbar")
        self.setAttribute(Qt.WA_StyledBackground)
        self.beat, self.beat_panel, self.level, self.page_part = editor.beat, editor.beat_panel, None, None
        self.windows = [(b, b.text(), kind) for b, kind in ((editor.tuner_btn, "tuner"), (editor.looper_btn, "looper"))]
        for b, text, kind in self.windows:
            b.setAccessibleName(text)
            b.setProperty("side", True)
            b.setIconSize(QSize(18, 18))
        theme.changed.signal.connect(self._name_windows)
        self.volumes = SoundPanel(studio, self.beat, self.window())
        self.sound_btn = self.volumes.button
        self.sound_btn.resized.connect(self._again)
        self.volumes.light.resized.connect(self._again)
        self.volumes.opened.connect(self.beat_panel.hide)     # both lie over the page, and there is no room for two
        self.beat.name.clicked.connect(self.volumes.hide)
        self.volumes.pedalOutputs.connect(editor.output_btn.click)
        for signal in (self.volumes.opened, editor.masterChanged):
            signal.connect(lambda *_: self.volumes.outputs_btn.setEnabled(editor.output_btn.isEnabled()))
        self.volumes.masterMoved.connect(editor.set_master)
        editor.phonesPlay.connect(self.volumes.show_phones)
        self.master = NoWheelSlider(Qt.Horizontal)            # the same as the pedal's in the panel
        self.master.setRange(0, 99)
        self.master.setFixedWidth(100)
        self.master.setAccessibleName(tr("Pedal volume"))
        self.master.valueChanged.connect(self.volumes.master.setValue)
        self.master.setEnabled(False)
        editor.masterChanged.connect(self._show_master)
        self.volumes.master.valueChanged.connect(lambda _: self._copy_master())
        self.remember = LastMinutesButton(last_minutes, lambda: editor.spectrum.preset)
        self.note = label("", role="small")
        self.note.hide()
        self.said = QTimer(self)
        self.said.setSingleShot(True)
        self.said.setInterval(SAID_MS)
        self.said.timeout.connect(self.note.hide)
        self.beat.say.connect(self.say)
        column = QVBoxLayout(self)
        column.setContentsMargins(16, 9, 16, 9)
        column.setSpacing(6)
        for w in (editor.tools, self.beat.problem):
            editor.layout().removeWidget(w)
        editor.tools.hide()
        column.addWidget(self.beat.problem)
        column.addWidget(self.beat.where_note)
        column.addWidget(self.note)
        self.row = QHBoxLayout()
        self.row.setSpacing(6)
        self.row.addStretch(1)
        for w in (self.beat, editor.tuner_btn, editor.looper_btn, self.remember, self.volumes.light, self.sound_btn, self.master):
            self.row.addWidget(w)
        column.addLayout(self.row)
        self.set_page(None)

    def set_page(self, part: QWidget | None):
        """`part`: what the page shown now has to play (pieces.transport), None = the metronome and the drums."""
        old = self.page_part
        if old is part and old is not None:
            return
        if old is not None:
            self.row.removeWidget(old)
            old.hide()
        self.page_part = part
        self.row.removeWidget(self.beat)
        if part is None:
            self.row.insertWidget(0, self.beat)
        else:
            self.row.insertWidget(0, part, 1000)
            part.show()
            self.row.insertWidget(2, self.beat)
        self.beat.set_mini(part is not None)
        self.beat_panel.hide()
        self._again()

    def say(self, text: str):
        self.note.setText(text)
        self.note.setVisible(bool(text))
        self.said.start()

    def _show_master(self, value):
        self.volumes.show_master(value)
        if (value is None) != self.master.isHidden():
            self.master.setVisible(value is not None)
            self._again()
        self._copy_master()

    def _copy_master(self):
        there = self.volumes.master
        self.master.setEnabled(there.isEnabled())
        self.master.setToolTip(there.toolTip())
        if not self.master.isSliderDown():
            self.master.blockSignals(True)
            self.master.setValue(there.value())
            self.master.blockSignals(False)

    def minimumSizeHint(self):
        return QSize(0, super().minimumSizeHint().height())    # it makes itself smaller, see _fit

    def _fit(self):
        """The first of a few sizes that has room: the names of the tuner and the Looper go first, then the words of the others."""
        for level in range(LEVELS):
            if level != self.level:
                self.level = level
                self.sound_btn.set_narrow(True, level > 1)
                self.remember.set_short(True)
                self.master.setFixedWidth(100 if level < 3 else 64)
                self._name_windows()
                self.row.invalidate()
            if self.row.minimumSize().width() + 32 <= self.width():
                break

    def _again(self):
        """Something in it has another width."""
        self.level = None
        self._fit()

    def _name_windows(self):
        """The buttons for the tuner and the Looper: an icon, and their words where there is room."""
        for b, text, kind in self.windows:
            b.setText("" if self.level or self.page_part is not None else " " + text)
            b.setIcon(nav_icon(kind))

    def resizeEvent(self, e):
        super().resizeEvent(e)
        self._fit()
        self._place_panel()

    def moveEvent(self, e):
        super().moveEvent(e)
        self._place_panel()

    def _place_panel(self):
        for panel in (self.beat_panel, self.volumes):
            if panel.isVisible():
                panel.place()
