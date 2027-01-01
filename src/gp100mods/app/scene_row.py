"""The scenes of the song that plays, as buttons under the chain. A preset without scenes has no such row."""
from __future__ import annotations

from PySide6.QtCore import Qt, Signal
from PySide6.QtWidgets import QHBoxLayout, QPushButton, QWidget

from gp100mods.editor import scenes
from gp100mods.i18n import tr

from .theme import C
from .widgets import label


class SceneRow(QWidget):
    chosen = Signal(int)                                      # the position of the preset
    addAsked = Signal()
    menuAsked = Signal(int, object)                           # right click: the preset, and where on the screen

    def __init__(self):
        super().__init__()
        row = QHBoxLayout(self)
        row.setContentsMargins(0, 2, 0, 2)
        row.setSpacing(8)
        row.addWidget(label(tr("Scenes"), muted=True, wrap=False))
        self.buttons, self.positions = [], []
        for i in range(scenes.MOST):
            b = QPushButton()
            b.setMinimumWidth(90)
            b.clicked.connect(lambda _checked=False, n=i: self.chosen.emit(self.positions[n]))
            b.setContextMenuPolicy(Qt.CustomContextMenu)
            b.customContextMenuRequested.connect(lambda at, n=i: self.menuAsked.emit(self.positions[n], self.buttons[n].mapToGlobal(at)))
            row.addWidget(b)
            self.buttons.append(b)
        self.add = QPushButton(tr("+ Add scene"))
        self.add.setProperty("quiet", True)
        self.add.clicked.connect(self.addAsked)
        row.addWidget(self.add)
        row.addStretch(1)
        self.hide()

    def show_song(self, positions, names, playing):
        self.positions = list(positions)
        for i, b in enumerate(self.buttons):
            b.setVisible(i < len(positions))
            if i < len(positions):
                b.setText(f"{i + 1}  {names[i]}".replace("&", "&&"))
                b.setStyleSheet(f"background:{C['accent']}; color:{C['on_accent']}; font-weight:bold;" if positions[i] == playing else "")
        self.add.setVisible(len(positions) < scenes.MOST)
        self.setVisible(len(positions) > 1)
