"""The effect builder's blocks: the grouped, searchable panel on the left (click or drag a block) and the quick-add popup on the canvas."""
from __future__ import annotations

from PySide6.QtCore import QMimeData, QPoint, Qt, Signal
from PySide6.QtGui import QDrag
from PySide6.QtWidgets import (QApplication, QFrame, QHBoxLayout, QLabel, QLineEdit, QListWidget, QListWidgetItem, QPushButton, QScrollArea,
                               QSizePolicy, QVBoxLayout, QWidget)

from gp100mods import finding, fxbuilder as fx
from gp100mods.i18n import tr

from . import fx_texts, theme
from .fx_graph_view import BLOCK_MIME, CATEGORY, CONTROL, DRIVE, LEVEL, TIME, TITLE, TONE, title
from .search_field import SearchField
from .widgets import app_settings, label

C = theme.C
GROUPS = (("Time", TIME), ("Tone", TONE), ("Drive", DRIVE), ("Level", LEVEL), ("Control", CONTROL))
GLOW = f" QPushButton {{ border: 2px solid {C['accent']}; font-weight: 700; }}"
SHORT = {"vca": "Gain"}
OPEN = "fx/groups"                                          # setting: the groups that are open, "Time" until the player says otherwise


def block_names() -> list[str]:
    """Every block, group by group, in the order the panel shows them."""
    order = list(TITLE)
    groups = [group for _name, group in GROUPS]
    names = [b["name"] for b in fx.table()["blocks"]]
    return sorted(names, key=lambda n: (groups.index(CATEGORY[n]) if n in CATEGORY else len(groups),
                                        order.index(n) if n in order else len(order)))


def title_of(name: str) -> str:
    return tr(SHORT[name]) if name in SHORT else title(name)


def matches(name: str, text: str) -> bool:
    return not text.strip() or finding.matches(text, title_of(name), title(name), TITLE.get(name, name), name)


def found(names, text: str) -> list[str]:
    """Blocks with that name first, then those that do what was typed ("echo", "wah")."""
    text = text.strip().lower()
    named = [n for n in names if matches(n, text)]
    return named + [n for n in names if n not in named and any(w.startswith(text) for w in fx_texts.words(n).split())]


class _BlockButton(QPushButton):
    """A click adds the block, a drag drops it where the person wants it."""

    def __init__(self, name):
        super().__init__(title_of(name))
        self.name, self._from = name, None

    def mousePressEvent(self, e):
        self._from = e.position().toPoint() if e.button() == Qt.LeftButton else None
        super().mousePressEvent(e)

    def mouseReleaseEvent(self, e):
        self._from = None
        super().mouseReleaseEvent(e)

    def mouseMoveEvent(self, e):
        # the style sheet turns mouse tracking on: moves come without a button held, too
        if e.buttons() & Qt.LeftButton and self._from is not None and (e.position().toPoint() - self._from).manhattanLength() >= QApplication.startDragDistance():
            self._from = None
            self.setDown(False)                              # no click after the drag
            mime = QMimeData()
            mime.setData(BLOCK_MIME, self.name.encode())
            drag = QDrag(self)
            drag.setMimeData(mime)
            drag.setPixmap(self.grab())
            drag.setHotSpot(QPoint(self.width() // 2, self.height() // 2))
            drag.exec(Qt.CopyAction)
            return
        super().mouseMoveEvent(e)


class _GroupHead(QPushButton):
    """The name of a group with its colour; a click opens and closes it."""

    def __init__(self, text: str, color: str):
        super().__init__()
        self.setCheckable(True)
        self.setProperty("part", True)
        self.setCursor(Qt.PointingHandCursor)
        self.setFocusPolicy(Qt.TabFocus)
        self.setAccessibleName(text)
        self.setFixedHeight(32)
        self.setStyleSheet("background: transparent;")
        row = QHBoxLayout(self)
        row.setContentsMargins(8, 0, 8, 0)
        row.setSpacing(10)
        dot = QLabel()
        dot.setFixedSize(9, 9)
        dot.setStyleSheet(f"background: {color}; border-radius: 4px;")
        self.sign = label("", muted=True, wrap=False)
        for w in (dot, label(text, role="strong", wrap=False), self.sign):
            w.setAttribute(Qt.WA_TransparentForMouseEvents)
            row.addWidget(w, 1 if isinstance(w, QLabel) and w.text() else 0)
        self.toggled.connect(lambda on: self.sign.setText("⌄" if on else "›"))
        self.sign.setText("›")


class BlockPalette(QScrollArea):
    picked = Signal(str)

    def __init__(self):
        super().__init__()
        self.setWidgetResizable(True)
        self.setFrameShape(QFrame.NoFrame)
        self.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        box = QWidget()
        v = QVBoxLayout(box)
        v.setContentsMargins(0, 0, 4, 0)
        v.setSpacing(2)
        self.search = SearchField(tr("Find a block…"))
        self.search.textChanged.connect(self._filter)
        self.search.entered.connect(self._enter)
        v.addWidget(self.search)
        v.addSpacing(6)
        self.buttons, self._groups = {}, []
        opened = app_settings().value(OPEN, "Time", str).split(",")
        for group, family in GROUPS:
            color = theme.family_color(family)
            names = [n for n in block_names() if CATEGORY.get(n) == family]
            head = _GroupHead(tr(group), color)
            v.addWidget(head)
            box_ = QWidget()
            column = QVBoxLayout(box_)
            column.setContentsMargins(20, 0, 0, 4)
            column.setSpacing(1)
            v.addWidget(box_)
            for name in names:
                b = _BlockButton(name)
                b.setToolTip(fx_texts.block_tip(name))
                b.setCursor(Qt.PointingHandCursor)
                b.setStyleSheet(f"QPushButton {{ text-align: left; padding: 4px 8px; font-weight: 500; background: transparent; border: 1px solid transparent; "
                                f"border-radius: 7px; color: {C['text']}; }} QPushButton:hover {{ background: {C['raised']}; }} "
                                f"QPushButton:focus {{ border-color: {C['accent']}; }}")
                b.setMinimumWidth(0)
                b.setSizePolicy(QSizePolicy.Ignored, QSizePolicy.Fixed)
                b.clicked.connect(lambda _=False, n=name: self.picked.emit(n))
                self.buttons[name] = b
                column.addWidget(b)
            head.setChecked(group in opened)
            head.clicked.connect(self._opened)
            self._groups.append((group, head, box_, names))
        v.addStretch(1)
        self.setWidget(box)
        self._filter("")

    def shown(self) -> list[str]:
        return found(block_names(), self.search.text())

    def glow(self, name: str):
        """Point at one block ("" = none): the guide's missions."""
        for n, b in self.buttons.items():
            plain = b.styleSheet().replace(GLOW, "")
            b.setStyleSheet(plain + GLOW if n == name else plain)
        if name:
            self.search.clear()
            self.open_group_of(name)
            self.widget().layout().activate()
            self.ensureWidgetVisible(self.buttons[name])

    def open_group_of(self, name: str):
        for _, head, _, names in self._groups:
            if name in names and not head.isChecked():
                head.setChecked(True)
        self._filter(self.search.text())

    def _opened(self, _=False):
        app_settings().setValue(OPEN, ",".join(group for group, head, _, _ in self._groups if head.isChecked()))
        self._filter(self.search.text())

    def _filter(self, text):
        """While one searches, every group that has something is open."""
        searching = bool(text.strip())
        for _, head, box, names in self._groups:
            fit = found(names, text)
            for n in names:
                self.buttons[n].setVisible(n in fit)
            head.setVisible(bool(fit))
            box.setVisible(bool(fit) and (searching or head.isChecked()))

    def _enter(self):
        fit = self.shown()
        if fit and self.search.text().strip():
            self.picked.emit(fit[0])
            self.search.clear()


class QuickAdd(QFrame):
    """Type a few letters, Enter: the block appears where the canvas was double-clicked or the cable dropped."""
    picked = Signal(str)

    def __init__(self, parent, names: list[str]):
        super().__init__(parent, Qt.Popup)
        self.setObjectName("quickAdd")
        self.setStyleSheet(f"QFrame#quickAdd {{ background: {C['raised']}; border: 1px solid {C['accent']}; }}")
        self.setAttribute(Qt.WA_DeleteOnClose)
        self.names = names
        v = QVBoxLayout(self)
        v.setContentsMargins(8, 8, 8, 8)
        v.setSpacing(6)
        self.search = QLineEdit()
        self.search.setPlaceholderText(tr("Add which block?"))
        v.addWidget(self.search)
        self.list = QListWidget()
        self.list.setFocusPolicy(Qt.NoFocus)
        v.addWidget(self.list)
        self.about = label("", role="small")
        self.about.setFixedHeight(50)
        self.about.setAlignment(Qt.AlignTop | Qt.AlignLeft)
        v.addWidget(self.about)
        self.list.currentItemChanged.connect(lambda item, _=None: self.about.setText(fx_texts.about(item.data(Qt.UserRole)) if item else ""))
        self.list.setMouseTracking(True)
        self.list.itemEntered.connect(self.list.setCurrentItem)
        self.setFixedSize(270, 310)
        self.search.textChanged.connect(self._filter)
        self.search.returnPressed.connect(self._enter)
        self.search.installEventFilter(self)
        self.list.itemClicked.connect(self._pick)
        self._filter("")

    def open_at(self, global_pos: QPoint):
        screen = QApplication.screenAt(global_pos) or QApplication.primaryScreen()
        area = screen.availableGeometry()
        self.move(min(global_pos.x(), area.right() - self.width()), min(global_pos.y(), area.bottom() - self.height()))
        self.show()
        self.search.setFocus()

    def _filter(self, text):
        self.list.clear()
        for n in found(self.names, text):
            item = QListWidgetItem(title(n))
            item.setData(Qt.UserRole, n)
            self.list.addItem(item)
        self.list.setCurrentRow(0)

    def eventFilter(self, obj, e):
        if e.type() == e.Type.KeyPress and e.key() in (Qt.Key_Up, Qt.Key_Down) and self.list.count():
            row = self.list.currentRow() + (1 if e.key() == Qt.Key_Down else -1)
            self.list.setCurrentRow(max(0, min(self.list.count() - 1, row)))
            return True
        return False

    def _enter(self):
        if self.list.currentItem():
            self._pick(self.list.currentItem())

    def _pick(self, item):
        name = item.data(Qt.UserRole)
        self.close()
        self.picked.emit(name)
