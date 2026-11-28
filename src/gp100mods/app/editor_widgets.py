"""Editor controls: a knob you drag, scroll or type into; an on/off switch; a chain tile."""
from __future__ import annotations

from PySide6.QtCore import QMimeData, QRectF, QSize, Qt, Signal
from PySide6.QtGui import QColor, QDoubleValidator, QDrag, QFont, QPainter, QPen
from PySide6.QtWidgets import QAbstractButton, QApplication, QHBoxLayout, QLineEdit, QMenu, QWidget

from .theme import C

DRAG_PIXELS = 220          # pixels of mouse travel for the whole range
FINE_FACTOR = 5            # Shift = this much finer


class Knob(QWidget):
    """Drag up/down (Shift = fine), mouse wheel, arrow keys, double-click to type a number, right-click to reset."""
    valueChanged = Signal(float)          # only for changes made by the user
    expressionToggled = Signal(bool)      # right-click menu: link / unlink the expression pedal

    def __init__(self, name: str, minimum: float, maximum: float, step: float, decimals: int, default: float):
        super().__init__()
        self.name, self.min, self.max, self.step, self.decimals, self.default = name, minimum, maximum, step, decimals, default
        self._value = minimum
        self._drag = None
        self._edit = None
        self.exp_state = None             # None = menu entry hidden, False = not linked, True = linked
        self.setFixedSize(112, 132)
        self.setCursor(Qt.SizeVerCursor)
        self.setFocusPolicy(Qt.StrongFocus)
        self.setToolTip("Drag up/down (Shift = fine)  ·  scroll  ·  double-click to type  ·  right-click to reset")

    # -- value
    def value(self) -> float:
        return self._value

    def set_value(self, v: float):
        """Show a value from the pedal (no signal)."""
        v = min(self.max, max(self.min, v))
        if v != self._value:
            self._value = v
            self.update()

    def text(self) -> str:
        return f"{self._value:.{self.decimals}f}"

    def _user_set(self, v: float):
        v = round((min(self.max, max(self.min, v)) - self.min) / self.step) * self.step + self.min
        v = round(min(self.max, max(self.min, v)), 4)
        if v != self._value:
            self._value = v
            self.update()
            self.valueChanged.emit(v)

    # -- mouse / keyboard
    def mousePressEvent(self, e):
        if e.button() == Qt.LeftButton:
            self.setFocus()
            self._drag = (e.position().y(), self._value)
        e.accept()

    def mouseMoveEvent(self, e):
        if self._drag and e.buttons() & Qt.LeftButton:
            y0, v0 = self._drag
            span = (self.max - self.min) / (DRAG_PIXELS * (FINE_FACTOR if e.modifiers() & Qt.ShiftModifier else 1))
            self._user_set(v0 + (y0 - e.position().y()) * span)

    def mouseReleaseEvent(self, e):
        self._drag = None

    def mouseDoubleClickEvent(self, e):
        if e.button() == Qt.LeftButton:
            self._drag = None
            self.start_typing()

    def contextMenuEvent(self, e):
        menu = QMenu(self)
        menu.addAction(f"Reset to {self.default:g}", lambda: self._user_set(self.default))
        menu.addAction("Type a value…", self.start_typing)
        if self.exp_state is not None:
            menu.addSeparator()
            if self.exp_state:
                menu.addAction("Remove expression pedal link", lambda: self.expressionToggled.emit(False))
            else:
                menu.addAction("Control with expression pedal", lambda: self.expressionToggled.emit(True))
        menu.exec(e.globalPos())

    def wheelEvent(self, e):
        notches = e.angleDelta().y() / 120
        self._user_set(self._value + notches * self.step * (10 if e.modifiers() & Qt.ShiftModifier else 1))
        e.accept()

    def keyPressEvent(self, e):
        big = 10 if e.modifiers() & Qt.ShiftModifier else 1
        if e.key() in (Qt.Key_Up, Qt.Key_Right):
            self._user_set(self._value + self.step * big)
        elif e.key() in (Qt.Key_Down, Qt.Key_Left):
            self._user_set(self._value - self.step * big)
        elif e.key() in (Qt.Key_Return, Qt.Key_Enter):
            self.start_typing()
        else:
            super().keyPressEvent(e)

    # -- typing a number
    def start_typing(self):
        if self._edit:
            return
        edit = self._edit = QLineEdit(self.text(), self)
        v = QDoubleValidator(self.min, self.max, self.decimals, edit)
        v.setNotation(QDoubleValidator.StandardNotation)
        edit.setValidator(v)
        edit.setAlignment(Qt.AlignCenter)
        edit.setGeometry(26, 40, 60, 28)
        edit.selectAll()
        edit.editingFinished.connect(self._finish_typing)
        edit.show()
        edit.setFocus()

    def _finish_typing(self):
        edit, self._edit = self._edit, None
        if edit is None:
            return
        text = edit.text().replace(",", ".")
        edit.deleteLater()
        try:
            self._user_set(float(text))
        except ValueError:
            pass
        self.setFocus()

    # -- drawing
    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        cx, cy, r = self.width() / 2, 52, 40
        p.setBrush(QColor("#1e1f22"))
        p.setPen(QPen(QColor(C["border"]), 2))
        p.drawEllipse(QRectF(cx - r, cy - r, 2 * r, 2 * r))
        frac = 0 if self.max == self.min else (self._value - self.min) / (self.max - self.min)
        ring = QRectF(cx - r + 6, cy - r + 6, 2 * r - 12, 2 * r - 12)
        p.setPen(QPen(QColor("#3a3c42"), 4, Qt.SolidLine, Qt.RoundCap))
        p.drawArc(ring, 225 * 16, -270 * 16)
        p.setPen(QPen(QColor(C["accent_hover"] if self.hasFocus() else C["accent"]), 4, Qt.SolidLine, Qt.RoundCap))
        if frac > 0:
            p.drawArc(ring, 225 * 16, int(-270 * frac * 16))
        f = QFont(self.font()); f.setPointSize(13); f.setBold(True); p.setFont(f)
        p.setPen(QColor(C["text"]))
        p.drawText(QRectF(cx - r, cy - 12, 2 * r, 24), Qt.AlignCenter, self.text())
        f.setPointSize(10); f.setBold(False); p.setFont(f)
        p.setPen(QColor(C["muted"]))
        p.drawText(QRectF(0, cy + r + 6, self.width(), 22), Qt.AlignCenter, self.name)
        if self.exp_state:
            p.setPen(Qt.NoPen)
            p.setBrush(QColor(C["warn"]))
            p.drawRoundedRect(QRectF(self.width() - 34, 0, 34, 16), 6, 6)
            p.setPen(QColor("#1e1f22"))
            f.setPointSize(8); f.setBold(True); p.setFont(f)
            p.drawText(QRectF(self.width() - 34, 0, 34, 16), Qt.AlignCenter, "EXP")


class Switch(QAbstractButton):
    """A small on/off pill."""

    def __init__(self):
        super().__init__()
        self.setCheckable(True)
        self.setFixedSize(36, 18)
        self.setCursor(Qt.PointingHandCursor)

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        p.setPen(Qt.NoPen)
        p.setBrush(QColor(C["ok"] if self.isChecked() else "#5a5d66"))
        p.drawRoundedRect(self.rect(), 9, 9)
        p.setBrush(QColor("white"))
        x = self.width() - 16 if self.isChecked() else 2
        p.drawEllipse(QRectF(x, 2, 14, 14))


MIME = "application/x-gp100-block"


class Tile(QWidget):
    """One block of the signal chain: picture, name, bypass switch. Drag it to move it; right-click for more."""
    clicked = Signal()
    toggled = Signal(bool)
    contextRequested = Signal(object)     # global position

    W, H = 128, 92

    def __init__(self, family: str, name: str, enabled: bool, selected: bool, picture=None, position: int = 0, exp: bool = False):
        super().__init__()
        self.family, self.name, self.selected, self.picture, self.position, self.exp = family, name, selected, picture, position, exp
        self._press = None
        self.setFixedSize(self.W, self.H)
        self.setCursor(Qt.PointingHandCursor)
        self.setToolTip("Click to edit  ·  drag to move  ·  right-click for more")
        self.switch = Switch()
        self.switch.setParent(self)
        self.switch.move(self.width() - 44, 8)
        self.switch.setChecked(enabled)
        self.switch.toggled.connect(self.toggled)
        self.switch.toggled.connect(lambda _: self.update())

    def mousePressEvent(self, e):
        if e.button() == Qt.LeftButton:
            self._press = e.position().toPoint()

    def mouseMoveEvent(self, e):
        if self._press is None or not e.buttons() & Qt.LeftButton:
            return
        if (e.position().toPoint() - self._press).manhattanLength() < QApplication.startDragDistance():
            return
        self._press = None
        drag = QDrag(self)
        mime = QMimeData()
        mime.setData(MIME, str(self.position).encode())
        drag.setMimeData(mime)
        drag.setPixmap(self.grab().scaled(self.W // 2, self.H // 2, Qt.KeepAspectRatio, Qt.SmoothTransformation))
        drag.exec(Qt.MoveAction)

    def mouseReleaseEvent(self, e):
        if e.button() == Qt.LeftButton and self._press is not None:
            self._press = None
            self.clicked.emit()

    def contextMenuEvent(self, e):
        self.contextRequested.emit(e.globalPos())

    def sizeHint(self):
        return QSize(self.W, self.H)

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        on = self.switch.isChecked()
        p.setBrush(QColor(C["card"]))
        p.setPen(QPen(QColor(C["accent"] if self.selected else C["border"]), 2 if self.selected else 1))
        p.drawRoundedRect(QRectF(1, 1, self.width() - 2, self.height() - 2), 8, 8)
        if self.picture is not None:
            p.setOpacity(1.0 if on else 0.4)
            p.drawPixmap(10, 8, self.picture)
            p.setOpacity(1.0)
        f = QFont(self.font()); f.setPointSize(8); p.setFont(f)
        p.setPen(QColor(C["muted"]))
        p.drawText(QRectF(10, 62, 90, 12), Qt.AlignLeft | Qt.AlignVCenter, self.family.upper())
        f.setPointSize(11); f.setBold(True); p.setFont(f)
        p.setPen(QColor(C["text"] if on else C["muted"]))
        p.drawText(QRectF(10, 72, self.width() - 14, 18), Qt.AlignLeft | Qt.AlignVCenter, self.name)
        if self.exp:
            p.setPen(Qt.NoPen)
            p.setBrush(QColor(C["warn"]))
            p.drawRoundedRect(QRectF(self.width() - 44, 34, 34, 16), 6, 6)
            p.setPen(QColor("#1e1f22"))
            f.setPointSize(8); p.setFont(f)
            p.drawText(QRectF(self.width() - 44, 34, 34, 16), Qt.AlignCenter, "EXP")


class AddTile(QWidget):
    """The "+" at the end of the chain."""
    clicked = Signal()

    def __init__(self, enabled: bool = True):
        super().__init__()
        self.setFixedSize(72, Tile.H)
        self.setEnabled(enabled)
        self.setCursor(Qt.PointingHandCursor)
        self.setToolTip("Add an effect")

    def mousePressEvent(self, e):
        e.accept()                                  # without this Qt never delivers the release to this widget

    def mouseReleaseEvent(self, e):
        if e.button() == Qt.LeftButton and self.isEnabled() and self.rect().contains(e.position().toPoint()):
            self.clicked.emit()

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        col = QColor(C["accent"] if self.isEnabled() else C["border"])
        p.setBrush(Qt.NoBrush)
        p.setPen(QPen(col, 1, Qt.DashLine))
        p.drawRoundedRect(QRectF(1, 1, self.width() - 2, self.height() - 2), 8, 8)
        p.setPen(QPen(col, 3, Qt.SolidLine, Qt.RoundCap))
        cx, cy = self.width() / 2, self.height() / 2 - 6
        p.drawLine(int(cx - 9), int(cy), int(cx + 9), int(cy))
        p.drawLine(int(cx), int(cy - 9), int(cx), int(cy + 9))
        f = QFont(self.font()); f.setPointSize(9); p.setFont(f)
        p.drawText(QRectF(0, cy + 14, self.width(), 20), Qt.AlignCenter, "Add")


class ChainStrip(QWidget):
    """The tiles in a row. Accepts a dragged tile and reports where it was dropped."""
    moveRequested = Signal(int, int)      # from position, to position (final index)

    GAP = 10

    def __init__(self):
        super().__init__()
        self.row = QHBoxLayout(self)
        self.row.setContentsMargins(2, 2, 2, 2)
        self.row.setSpacing(self.GAP)
        self.tiles = []
        self._marker = None
        self.setAcceptDrops(True)

    def clear(self):
        self.tiles = []
        while self.row.count():
            w = self.row.takeAt(0).widget()
            if w:
                w.hide()
                w.deleteLater()

    def add(self, widget, is_tile=True):
        if is_tile:
            self.tiles.append(widget)
        self.row.addWidget(widget)

    def finish(self):
        self.row.addStretch(1)

    def _slot_at(self, x: float) -> int:
        """Insert slot (0..n) for a drop at x."""
        return sum(1 for t in self.tiles if t.geometry().center().x() < x)

    def _marker_x(self, slot: int) -> int:
        if not self.tiles:
            return 2
        if slot >= len(self.tiles):
            return self.tiles[-1].geometry().right() + self.GAP // 2
        return self.tiles[slot].geometry().left() - self.GAP // 2

    def dragEnterEvent(self, e):
        if e.mimeData().hasFormat(MIME):
            e.acceptProposedAction()

    def dragMoveEvent(self, e):
        if e.mimeData().hasFormat(MIME):
            self._marker = self._marker_x(self._slot_at(e.position().x()))
            self.update()
            e.acceptProposedAction()

    def dragLeaveEvent(self, e):
        self._marker = None
        self.update()

    def dropEvent(self, e):
        self._marker = None
        self.update()
        if not e.mimeData().hasFormat(MIME):
            return
        source = int(bytes(e.mimeData().data(MIME)).decode())
        slot = self._slot_at(e.position().x())
        target = slot if slot <= source else slot - 1
        e.acceptProposedAction()
        if target != source:
            self.moveRequested.emit(source, target)

    def paintEvent(self, _):
        if self._marker is not None:
            p = QPainter(self)
            p.setPen(QPen(QColor(C["accent"]), 3, Qt.SolidLine, Qt.RoundCap))
            p.drawLine(self._marker, 4, self._marker, self.height() - 4)


class KnobGrid(QWidget):
    """Knobs that wrap to the width they are given, so any number of parameters fits."""
    GAP = 10

    def __init__(self):
        super().__init__()
        self.knobs = []

    def clear(self):
        for k in self.knobs:
            k.hide()
            k.setParent(None)
            k.deleteLater()
        self.knobs = []
        self.setMinimumHeight(0)

    def add(self, knob):
        knob.setParent(self)
        knob.show()
        self.knobs.append(knob)
        self.relayout()

    def relayout(self):
        if not self.knobs:
            return
        w, h = self.knobs[0].width(), self.knobs[0].height()
        per_row = max(1, (self.width() + self.GAP) // (w + self.GAP))
        for n, k in enumerate(self.knobs):
            k.move((n % per_row) * (w + self.GAP), (n // per_row) * (h + self.GAP))
        rows = (len(self.knobs) + per_row - 1) // per_row
        self.setMinimumHeight(rows * (h + self.GAP))

    def resizeEvent(self, e):
        super().resizeEvent(e)
        self.relayout()
