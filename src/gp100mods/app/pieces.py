"""The building blocks of the pages: quiet panels, rows of a list and of settings, a ring for a result, the round play button, a menu of parts.

One page has one orange button, for what one most likely wants to do there. What is set once stands behind "⋯" or in a row with "›"."""
from __future__ import annotations

from PySide6.QtCore import QEvent, QPointF, QRectF, QSize, Qt, Signal
from PySide6.QtGui import QColor, QFont, QPainter, QPainterPath, QPen
from PySide6.QtWidgets import QButtonGroup, QFrame, QHBoxLayout, QPushButton, QScrollArea, QSizePolicy, QVBoxLayout, QWidget

from gp100mods.i18n import tr

from .theme import C
from .widgets import PAGE_WIDTH, label

READING_WIDTH = 860              # lists and settings stop growing here: a line across a whole wide screen is hard to follow


class Panel(QFrame):
    """A plain surface without a border; `hero` = the one that is meant first. Add to .body."""

    def __init__(self, hero=False, margins=(20, 16, 20, 16), spacing=8):
        super().__init__()
        self.setObjectName("panel")
        self.setProperty("hero", hero)
        self.body = QVBoxLayout(self)
        self.body.setContentsMargins(*margins)
        self.body.setSpacing(spacing)


class RowsPanel(Panel):
    """Rows with a thin line between them."""

    def __init__(self):
        super().__init__(margins=(20, 4, 20, 4), spacing=0)
        self.rows = []

    def add(self, row: QWidget) -> QWidget:
        if self.rows:
            row.line = hair()
            self.body.addWidget(row.line)
        self.rows.append(row)
        self.body.addWidget(row)
        return row

    def show_row(self, row: QWidget, on: bool):
        """With the line above it."""
        row.setVisible(on)
        if hasattr(row, "line"):
            row.line.setVisible(on)

    def clear(self):
        while self.body.count():
            w = self.body.takeAt(0).widget()
            if w is not None:
                w.hide()
                w.deleteLater()
        self.rows = []


def hair() -> QFrame:
    line = QFrame()
    line.setObjectName("line")
    return line


def section(text: str):
    return label(text, role="section", wrap=False)


def quiet(text: str, call=None, tip="") -> QPushButton:
    """A button that is only words, until the mouse is over it."""
    return _button(text, "quiet", call, tip)


def soft(text: str, call=None, tip="") -> QPushButton:
    """The second choice beside the orange button."""
    return _button(text, "soft", call, tip)


def round_button(sign: str, name: str, call=None) -> QPushButton:
    b = _button(sign, "round", call, name)
    b.setAccessibleName(name)
    return b


def _button(text, kind, call, tip) -> QPushButton:
    b = QPushButton(text)
    b.setProperty(kind, True)
    b.setCursor(Qt.PointingHandCursor)
    b.setFocusPolicy(Qt.TabFocus)
    if tip:
        b.setToolTip(tip)
    if call is not None:
        b.clicked.connect(lambda *_: call())
    return b


class SettingRow(QWidget):
    """A name, what it does in one line, and what sets it at the right."""

    def __init__(self, title: str, about: str = "", right: QWidget | None = None):
        super().__init__()
        row = QHBoxLayout(self)
        row.setContentsMargins(0, 11, 0, 11)
        row.setSpacing(16)
        texts = QVBoxLayout()
        texts.setSpacing(2)
        self.title, self.about = label(title, role="strong"), label(about, role="small")
        texts.addWidget(self.title)
        texts.addWidget(self.about)
        self.about.setVisible(bool(about))
        row.addLayout(texts, 1)
        self.right = right
        if right is not None:
            row.addWidget(right, 0, Qt.AlignVCenter)

    def say(self, about: str):
        self.about.setText(about)
        self.about.setVisible(bool(about))


class ClickRow(QFrame):
    """A row of a list that is one big button; more widgets go into `.row`."""
    clicked = Signal()

    def __init__(self, name: str = "", height=0):
        super().__init__()
        self.setObjectName("clickRow")
        self.setCursor(Qt.PointingHandCursor)
        self.setFocusPolicy(Qt.TabFocus)
        self.setAttribute(Qt.WA_Hover)
        self.setAccessibleName(name)
        if height:
            self.setFixedHeight(height)
        self.row = QHBoxLayout(self)
        self.row.setContentsMargins(8, 4, 8, 4)
        self.row.setSpacing(14)

    def mouseReleaseEvent(self, e):
        if e.button() == Qt.LeftButton and self.rect().contains(e.position().toPoint()):
            self.clicked.emit()

    def keyPressEvent(self, e):
        if e.key() in (Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space):
            self.clicked.emit()
        else:
            super().keyPressEvent(e)


class Ring(QWidget):
    """A result, 0 to 1, as a ring with its number; None = nothing yet."""

    def __init__(self, value=None, size=40):
        super().__init__()
        self.setFixedSize(size, size)
        self.set_value(value)

    def set_value(self, value):
        self.value = value
        self.setAccessibleName("" if value is None else f"{round(100 * value)}%")
        self.setToolTip("" if value is None else tr("Best result: {result}", result=f"{round(100 * value)}%"))
        self.update()

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        r = QRectF(self.rect()).adjusted(3, 3, -3, -3)
        p.setPen(QPen(QColor(C["track"]), 3))
        p.drawEllipse(r)
        if self.value is None:
            return
        p.setPen(QPen(QColor(C["ok"] if self.value >= .85 else C["accent"]), 3, Qt.SolidLine, Qt.RoundCap))
        p.drawArc(r, 90 * 16, round(-360 * 16 * self.value))
        font = QFont(self.font())
        font.setPixelSize(11)
        font.setBold(True)
        p.setFont(font)
        p.setPen(QColor(C["text"]))
        p.drawText(self.rect(), Qt.AlignCenter, str(round(100 * self.value)))


class RoundPlay(QPushButton):
    """The play button at the left end of the bar: a triangle, or a square while it plays (checked, or its text is a word for stopping).
    Its text is not drawn; it is what a screen reader says."""
    SIZE = 44

    def __init__(self, text="", call=None, tip=""):
        super().__init__(text)
        self.setObjectName("roundPlay")
        self.setFixedSize(self.SIZE, self.SIZE)
        self.setCursor(Qt.PointingHandCursor)
        self.setFocusPolicy(Qt.TabFocus)
        self.setToolTip(tip)
        if call is not None:
            self.clicked.connect(lambda *_: call())

    def sizeHint(self):
        return QSize(self.SIZE, self.SIZE)

    def plays(self) -> bool:
        return self.isChecked() or any(word in self.text() for word in (tr("Stop"), tr("Pause"), "■"))

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        there = self.isEnabled()
        p.setPen(QPen(QColor(C["text"]), 2) if self.hasFocus() else Qt.NoPen)
        p.setBrush(QColor(C["primary_off"] if not there else C["accent_hover"] if self.underMouse() else C["accent"]))
        p.drawEllipse(QRectF(self.rect()).adjusted(1, 1, -1, -1))
        p.setPen(Qt.NoPen)
        p.setBrush(QColor(C["on_accent"] if there else C["primary_off_text"]))
        middle = QRectF(self.rect()).center()
        if self.plays():
            p.drawRoundedRect(QRectF(middle.x() - 6.5, middle.y() - 6.5, 13, 13), 2.5, 2.5)
        else:
            path = QPainterPath(middle + QPointF(-4.5, -8))
            path.lineTo(middle + QPointF(9, 0))
            path.lineTo(middle + QPointF(-4.5, 8))
            path.closeSubpath()
            p.drawPath(path)


class SegmentBox(QFrame):
    """The frame around choices that stand side by side; put check buttons with the property "seg" into `.row`."""

    def __init__(self):
        super().__init__()
        self.setObjectName("segbox")
        self.setSizePolicy(QSizePolicy.Maximum, QSizePolicy.Fixed)
        self.row = QHBoxLayout(self)
        self.row.setContentsMargins(3, 3, 3, 3)
        self.row.setSpacing(2)


class PartsMenu(QWidget):
    """The parts of a page, one under the other at its left."""
    chosen = Signal(str)
    WIDTH = 176

    def __init__(self):
        super().__init__()
        self.setFixedWidth(self.WIDTH)
        self.lay = QVBoxLayout(self)
        self.lay.setContentsMargins(0, 0, 0, 0)
        self.lay.setSpacing(2)
        self.lay.addStretch(1)
        self.group, self.buttons = QButtonGroup(self), {}

    def add(self, key: str, text: str) -> QPushButton:
        b = _button(text.replace("&", "&&"), "part", None, "")
        b.setCheckable(True)
        b.clicked.connect(lambda _=False: self.chosen.emit(key))
        self.group.addButton(b)
        self.lay.insertWidget(self.lay.count() - 1, b)
        self.buttons[key] = b
        return b

    def gap(self):
        self.lay.insertSpacing(self.lay.count() - 1, 14)

    def mark(self, key: str):
        if key in self.buttons:
            self.buttons[key].setChecked(True)


def transport(play: QPushButton, title: QWidget | None = None, sub: QWidget | None = None, *more) -> QWidget:
    """What a page puts into the bar below it instead of the metronome: play, what plays, and what one changes while it plays. An int in `more` =
    a gap, a (widget, stretch) = one that takes the room."""
    w = QWidget()
    row = QHBoxLayout(w)
    row.setContentsMargins(0, 0, 0, 0)
    row.setSpacing(10)
    row.addWidget(play)
    if title is not None:
        texts = QVBoxLayout()
        texts.setSpacing(1)
        texts.addStretch(1)
        for part in (title, sub):
            if part is not None:
                texts.addWidget(part)
        texts.addStretch(1)
        row.addLayout(texts)
        row.addSpacing(6)
    for x in more:
        if isinstance(x, int):
            row.addSpacing(x)
        elif isinstance(x, tuple):
            row.addWidget(*x)
        else:
            row.addWidget(x)
    return w


class AsHighAsItsWidget(QScrollArea):
    """It scrolls only when the window is lower than what is in it."""

    def sizeHint(self):
        inside, hint = self.widget(), self.widget().sizeHint()
        return hint.expandedTo(QSize(0, inside.heightForWidth(self.viewport().width()) if inside.hasHeightForWidth() else 0))

    def setWidget(self, widget):
        super().setWidget(widget)
        widget.installEventFilter(self)

    def eventFilter(self, watched, e):
        if e.type() == QEvent.LayoutRequest:                   # a text got longer or shorter
            self.updateGeometry()
        return super().eventFilter(watched, e)


BESIDE = 340


def two_columns(main: QWidget, *beside) -> QWidget:
    """`main` takes the room; `beside` stands at its right with a width of its own and scrolls by itself, so it stays in sight."""
    column = QWidget()
    inside = QVBoxLayout(column)
    inside.setContentsMargins(0, 0, 0, 0)
    inside.setSpacing(14)
    for w in beside:
        inside.addWidget(w)
    area = AsHighAsItsWidget()
    area.setWidgetResizable(True)
    area.setFrameShape(QScrollArea.NoFrame)
    area.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
    area.setWidget(column)
    area.verticalScrollBar().setStyleSheet("QScrollBar:vertical { width: 14px; margin: 0 0 0 6px; }")
    area.setFixedWidth(BESIDE)
    area.setSizePolicy(QSizePolicy.Fixed, QSizePolicy.Maximum)
    right = QVBoxLayout()
    right.addWidget(area)
    right.addStretch(1)
    whole = QWidget()
    whole.setMaximumWidth(PAGE_WIDTH)
    across = QHBoxLayout(whole)
    across.setContentsMargins(0, 0, 0, 0)
    across.setSpacing(24)
    across.addWidget(main, 1)
    across.addLayout(right)
    page = QWidget()
    row = QHBoxLayout(page)
    row.setContentsMargins(0, 0, 0, 0)
    row.addWidget(whole, 1000)
    row.addStretch(1)
    return page
