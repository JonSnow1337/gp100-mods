"""Choose the scenes of a preset: any other presets, or copies of this one."""
from __future__ import annotations

from PySide6.QtCore import QEvent, Qt, QTimer
from PySide6.QtWidgets import QComboBox, QCompleter, QDialog, QGridLayout, QHBoxLayout, QVBoxLayout

from gp100mods.editor import scenes
from gp100mods.i18n import tr

from .learn_widgets import button
from .widgets import NoWheelComboBox, label

COPY = -1


class ScenesDialog(QDialog):
    def __init__(self, song, names, may_copy, parent=None):
        """`names`: {position: what to show} of the presets to choose from."""
        super().__init__(parent)
        self.first = song[0]
        self.setWindowTitle(tr("Scenes"))
        self.setMinimumWidth(420)
        lay = QVBoxLayout(self)
        lay.setContentsMargins(22, 20, 22, 18)
        lay.setSpacing(12)
        lay.addWidget(label(tr("Shortcuts to other presets: with the footswitches on “Switch scenes”, − and + go through these. "
                               "The presets stay where they are."), muted=True))
        grid = QGridLayout()
        grid.setHorizontalSpacing(12)
        grid.setVerticalSpacing(8)
        grid.setColumnStretch(1, 1)
        grid.addWidget(label("1", wrap=False), 0, 0)
        grid.addWidget(label(names[self.first], wrap=False), 0, 1)
        self.boxes = []
        for n in range(1, scenes.MOST):
            box = NoWheelComboBox()
            box.setEditable(True)                              # typing searches
            box.setInsertPolicy(QComboBox.NoInsert)
            box.addItem(tr("None"), None)
            if may_copy:
                box.addItem(tr("A new copy of this preset"), COPY)
            for slot, name in names.items():
                if slot != self.first:
                    box.addItem(name, slot)
            finder = QCompleter(box.model(), box)
            finder.setFilterMode(Qt.MatchContains)
            finder.setCaseSensitivity(Qt.CaseInsensitive)
            box.setCompleter(finder)
            box.setCurrentIndex(max(0, box.findData(song[n])) if n < len(song) else 0)
            box.lineEdit().setCursorPosition(0)
            box.editTextChanged.connect(self._check)
            box.installEventFilter(self)
            grid.addWidget(label(str(n + 1), wrap=False), n, 0)
            grid.addWidget(box, n, 1)
            self.boxes.append(box)
        lay.addLayout(grid)
        self.note = label("", role="small")
        lay.addWidget(self.note)
        foot = QHBoxLayout()
        foot.addStretch(1)
        self.ok = button(tr("OK"), self.accept, primary=True)
        self.ok.setDefault(True)
        foot.addWidget(button(tr("Cancel"), self.reject))
        foot.addWidget(self.ok)
        lay.addLayout(foot)
        self._check()
        self.ok.setFocus()

    def eventFilter(self, watched, event):
        if event.type() == QEvent.FocusIn:
            QTimer.singleShot(0, watched, watched.lineEdit().selectAll)     # typing replaces what is there
        return super().eventFilter(watched, event)

    def _row(self, box) -> int:
        """What the text says, not the last choice: it may be half typed."""
        return box.findText(box.currentText().strip(), Qt.MatchFixedString)

    def _check(self, _text=None):
        rows = [self._row(b) for b in self.boxes]
        chosen = [b.itemData(r) for b, r in zip(self.boxes, rows) if r >= 0]
        slots = [s for s in chosen if s not in (None, COPY)]
        problem = (tr("Choose a preset from the list.") if min(rows) < 0 else
                   tr("The same preset is chosen twice.") if len(set(slots)) < len(slots) else "")
        self.note.setText(problem)
        self.ok.setEnabled(not problem)

    def song(self) -> list:
        """The positions; None = a new copy."""
        chosen = [b.itemData(self._row(b)) for b in self.boxes]
        return [self.first] + [None if c == COPY else c for c in chosen if c is not None]
