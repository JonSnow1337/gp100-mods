"""The "Add effect" screen: pick a group on the left, then an effect in it on the right."""
from __future__ import annotations

from PySide6.QtCore import QSize, Qt
from PySide6.QtGui import QIcon
from PySide6.QtWidgets import (QDialog, QDialogButtonBox, QHBoxLayout, QLabel, QListWidget, QListWidgetItem, QVBoxLayout)

from . import effect_icons
from .theme import C


class AddEffectDialog(QDialog):
    def __init__(self, catalog, parent=None, position_text: str = ""):
        super().__init__(parent)
        self.cat = catalog
        self.setWindowTitle("Add effect")
        self.setMinimumSize(760, 520)
        self.choice = None                       # (family, algorithm index)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(20, 18, 20, 18)
        outer.setSpacing(12)
        head = QLabel("Add effect")
        head.setProperty("role", "h2")
        outer.addWidget(head)
        sub_text = QLabel(position_text)
        sub_text.setProperty("role", "small")
        outer.addWidget(sub_text)
        row = QHBoxLayout()
        self.groups = QListWidget()
        self.groups.setFixedWidth(200)
        self.groups.setIconSize(QSize(27, 25))
        self.effects = QListWidget()
        self.effects.setIconSize(QSize(54, 50))
        self.effects.setViewMode(QListWidget.IconMode)
        self.effects.setMovement(QListWidget.Static)
        self.effects.setResizeMode(QListWidget.Adjust)
        self.effects.setGridSize(QSize(100, 96))
        self.effects.setStyleSheet("QListWidget::item { padding: 6px 2px; border: 2px solid transparent; }"
                                   f"QListWidget::item:selected {{ border-color: {C['accent']}; }}")
        for f, name in enumerate(catalog.families):
            effects = catalog.effects(f)
            if not effects:
                continue
            item = QListWidgetItem(effect_icons.icon(f, effects[0].index), f"{name}  ({len(effects)})")
            item.setData(Qt.UserRole, f)
            self.groups.addItem(item)
        row.addWidget(self.groups)
        row.addWidget(self.effects, 1)
        outer.addLayout(row, 1)
        self.buttons = QDialogButtonBox(QDialogButtonBox.Cancel)
        self.add_btn = self.buttons.addButton("Add", QDialogButtonBox.AcceptRole)
        self.add_btn.setProperty("primary", True)
        self.add_btn.setEnabled(False)
        self.buttons.accepted.connect(self._accept)
        self.buttons.rejected.connect(self.reject)
        outer.addWidget(self.buttons)
        self.groups.currentItemChanged.connect(self._fill)
        self.effects.currentItemChanged.connect(lambda cur, _: self.add_btn.setEnabled(cur is not None))
        self.effects.itemDoubleClicked.connect(lambda _: self._accept())
        self.groups.setCurrentRow(0)

    def _fill(self, item, _prev=None):
        self.effects.clear()
        if item is None:
            return
        f = item.data(Qt.UserRole)
        for e in self.cat.effects(f):
            it = QListWidgetItem(QIcon(effect_icons.pixmap(f, e.index, 2)), e.name)
            it.setTextAlignment(Qt.AlignHCenter)
            it.setSizeHint(QSize(96, 92))
            it.setData(Qt.UserRole, e.index)
            self.effects.addItem(it)
        self.effects.setCurrentRow(0)

    def _accept(self):
        g, e = self.groups.currentItem(), self.effects.currentItem()
        if g and e:
            self.choice = (g.data(Qt.UserRole), e.data(Qt.UserRole))
            self.accept()
