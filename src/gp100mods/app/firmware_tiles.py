"""What one can choose for the firmware, as tiles with a picture of what is chosen now; and the steps beside them (pages.OpenGP100Page)."""
from __future__ import annotations

from PySide6.QtCore import QPointF, QRectF, QSize, Qt, Signal
from PySide6.QtGui import QColor, QFont, QPainter
from PySide6.QtWidgets import QFrame, QGridLayout, QHBoxLayout, QSizePolicy, QVBoxLayout, QWidget

from . import effect_icons
from .look import StepNumber
from .pieces import soft
from .theme import C, family_color
from .widgets import label

PICTURE, LEAST = 118, 200                                       # height of the picture, width of a tile
SHOWN_EFFECTS = ((1, 6), (2, 18), (6, 6), (7, 3), (8, 4))      # a drive, an amp, a modulation, a delay, a reverb
HITS = ("x-x-x-x-x-x-x-x-", "----x-------x---", "x-----x-x-------")      # hi-hat, snare, kick


class Picture(QWidget):
    """`draw(painter, rect)` paints it."""

    def __init__(self, draw):
        super().__init__()
        self.draw = draw
        self.setFixedHeight(PICTURE)
        self.setAttribute(Qt.WA_TransparentForMouseEvents)

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        p.setPen(Qt.NoPen)
        p.setBrush(QColor(C["input"]))
        p.drawRoundedRect(QRectF(self.rect()), 10, 10)
        self.draw(p, QRectF(self.rect()))


class Tile(QFrame):
    clicked = Signal()

    def __init__(self, title: str, picture: QWidget):
        super().__init__()
        self.setObjectName("card")
        self.setProperty("choice", True)
        self.setAttribute(Qt.WA_Hover)
        self.setCursor(Qt.PointingHandCursor)
        self.setFocusPolicy(Qt.TabFocus)
        self.setAccessibleName(title)
        self.setMinimumWidth(LEAST)
        self.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Fixed)
        column = QVBoxLayout(self)
        column.setContentsMargins(10, 10, 10, 12)
        column.setSpacing(3)
        self.picture = picture
        column.addWidget(picture)
        column.addSpacing(6)
        self.about = label("", role="small", wrap=False)
        self.about.setSizePolicy(QSizePolicy.Ignored, QSizePolicy.Preferred)
        for w in (label(title, role="strong", wrap=False), self.about):
            w.setIndent(4)
            column.addWidget(w)

    def say(self, text: str):
        self.about.setText(text)
        self.about.setToolTip(text)
        self.setAccessibleDescription(text)
        self.picture.update()

    def mouseReleaseEvent(self, e):
        if e.button() == Qt.LeftButton and self.rect().contains(e.position().toPoint()):
            self.clicked.emit()

    def keyPressEvent(self, e):
        if e.key() in (Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space):
            self.clicked.emit()
        else:
            super().keyPressEvent(e)


class Tiles(QWidget):
    """As many beside each other as fit, two or three."""

    def __init__(self):
        super().__init__()
        self.grid = QGridLayout(self)
        self.grid.setContentsMargins(0, 0, 0, 0)
        self.grid.setSpacing(12)
        self.grid.setSizeConstraint(QGridLayout.SetNoConstraint)      # three beside each other must not keep a narrower window from having two
        self.tiles, self.across = [], 0

    def add(self, tile: Tile) -> Tile:
        self.tiles.append(tile)
        return tile

    def show_tile(self, tile: Tile, on: bool):
        if tile.isHidden() == on or self.across == 0:
            tile.setVisible(on)
            self._place(force=True)

    def _place(self, force=False):
        across = max(2, min(3, (self.width() + self.grid.spacing()) // (LEAST + self.grid.spacing())))
        if across == self.across and not force:
            return
        self.across = across
        for t in self.tiles:
            self.grid.removeWidget(t)
        for i, t in enumerate(t for t in self.tiles if not t.isHidden()):
            self.grid.addWidget(t, i // across, i % across)
        for column in range(3):
            self.grid.setColumnStretch(column, int(column < across))
        self.setMinimumHeight(self.grid.sizeHint().height())
        self.updateGeometry()

    def minimumSizeHint(self):
        return QSize(2 * LEAST + self.grid.spacing(), self.grid.sizeHint().height())

    def sizeHint(self):
        return self.minimumSizeHint()

    def resizeEvent(self, e):
        super().resizeEvent(e)
        self._place()


class StepLine(QWidget):
    """A step on the way to a pedal with the new firmware: its number (a tick once it is done), what it says now, and a button."""

    def __init__(self, number: int, title: str, action: str = "", call=None):
        super().__init__()
        row = QHBoxLayout(self)
        row.setContentsMargins(0, 0, 0, 0)
        row.setSpacing(12)
        self.number = StepNumber(number)
        row.addWidget(self.number, 0, Qt.AlignTop)
        texts = QVBoxLayout()
        texts.setSpacing(1)
        self.about = label("", role="small")
        texts.addWidget(label(title, role="strong"))
        texts.addWidget(self.about)
        row.addLayout(texts, 1)
        self.right = soft(action, call)
        self.right.setVisible(bool(action))
        row.addWidget(self.right, 0, Qt.AlignVCenter)

    def say(self, text: str, done: bool, action: str | None = None):
        self.about.setText(text)
        self.about.setVisible(bool(text))
        self.number.set_state("done" if done else "now")
        if action is not None:
            self.right.setText(action)
            for name, on in (("primary", not done), ("soft", done)):          # the next step has the orange button
                self.right.setProperty(name, on)
            self.right.style().unpolish(self.right)
            self.right.style().polish(self.right)


# ---- the pictures
def draw_effects(p: QPainter, r: QRectF):
    pictures = [effect_icons.pixmap(family, index, 2) for family, index in SHOWN_EFFECTS]
    while pictures and sum(x.width() for x in pictures) + 10 * (len(pictures) - 1) > r.width() - 20:
        pictures.pop()
    x = r.center().x() - (sum(i.width() for i in pictures) + 10 * (len(pictures) - 1)) / 2
    for picture in pictures:
        p.drawPixmap(round(x), round(r.center().y() - picture.height() / 2), picture)
        x += picture.width() + 10


def draw_beat(p: QPainter, r: QRectF):
    size = min(12.0, (r.width() - 28) / 16 - 3)
    left, top = r.center().x() - 8 * (size + 3), r.center().y() - (3 * size + 16) / 2
    for y, line in enumerate(HITS):
        for x, hit in enumerate(line):
            p.setBrush(QColor(family_color(1 + 2 * y) if hit == "x" else C["track"]))
            p.drawRoundedRect(QRectF(left + x * (size + 3), top + y * (size + 8), size, size), 3, 3)


def draw_switches(states: list):
    """`states`: a call that gives which of the options are on."""
    def draw(p: QPainter, r: QRectF):
        shown = states()[:6]
        for i, on in enumerate(shown):
            x, y = r.center().x() - 78 + 56 * (i % 3), r.center().y() - 28 + 34 * (i // 3)
            p.setBrush(QColor(C["accent" if on else "off"]))
            p.drawRoundedRect(QRectF(x, y, 40, 22), 11, 11)
            p.setBrush(QColor("white"))
            p.drawEllipse(QPointF(x + (29 if on else 11), y + 11), 8, 8)
    return draw


def draw_presets(names):
    """`names`: a call that gives the names of the presets that go in."""
    def draw(p: QPainter, r: QRectF):
        font = QFont(p.font())
        font.setPixelSize(12)
        p.setFont(font)
        there = names()
        for i in range(3):
            line = QRectF(r.left() + 14, r.top() + 11 + 26 * i, r.width() - 28, 22)
            p.setPen(Qt.NoPen)
            p.setBrush(QColor(C["raised"]))
            p.drawRoundedRect(line, 6, 6)
            p.setPen(QColor(C["accent"] if i < len(there) else C["empty"]))
            p.drawText(line.adjusted(8, 0, 0, 0), Qt.AlignVCenter, f"P{i + 1:02d}")
            p.setPen(QColor(C["text"]))
            p.drawText(line.adjusted(42, 0, -6, 0), Qt.AlignVCenter, there[i] if i < len(there) else "")
    return draw


def draw_picture(pixmap):
    """`pixmap`: a call that gives the picture, shown whole."""
    def draw(p: QPainter, r: QRectF):
        picture = pixmap()
        if picture is not None and not picture.isNull():
            picture = picture.scaled(int(r.width()) - 16, int(r.height()) - 12, Qt.KeepAspectRatio, Qt.SmoothTransformation)
            p.drawPixmap(round(r.center().x() - picture.width() / 2), round(r.center().y() - picture.height() / 2), picture)
    return draw
