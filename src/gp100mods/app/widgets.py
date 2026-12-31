"""Small reusable pieces: cards, the pedal-screen preview, form rows."""
from __future__ import annotations

import unicodedata
from pathlib import Path

from PySide6.QtCore import QBuffer, QEvent, QIODevice, QRectF, QRegularExpression, QSettings, QSize, Qt
from PySide6.QtGui import QColor, QFont, QFontMetrics, QMovie, QPainter, QRegularExpressionValidator
from PySide6.QtWidgets import (QBoxLayout, QMenu, QWidgetAction, QComboBox, QDoubleSpinBox, QFileDialog, QFrame, QHBoxLayout, QInputDialog, QLabel, QLineEdit, QMessageBox,
                               QPushButton, QRadioButton, QSizePolicy, QSlider, QStyle, QStyledItemDelegate, QStyleOptionButton, QStyleOptionComboBox, QStylePainter, QToolTip, QVBoxLayout,
                               QWidget)

from gp100mods.bootanim import format as F
from gp100mods.i18n import tr, trn

from .theme import C


def label(text="", role=None, muted=False, wrap=True) -> QLabel:
    lb = QLabel(text)
    lb.setWordWrap(wrap)
    if role:
        lb.setProperty("role", role)
    if muted:
        lb.setProperty("muted", True)
    return lb


PAGE_WIDTH = 1180          # the build pages stop growing here and sit in the middle of a wider window


def centred(widget, width=PAGE_WIDTH) -> QHBoxLayout:
    """A row that lets `widget` fill up to `width` and keeps it in the middle of anything wider."""
    widget.setMaximumWidth(width)
    row = QHBoxLayout()
    row.setContentsMargins(0, 0, 0, 0)
    row.addStretch(1)
    row.addWidget(widget, 1000)
    row.addStretch(1)
    return row


class TwoPartRow(QWidget):
    """Two groups of controls in one row; the second goes on a line of its own while the window is too narrow for all of both."""

    def __init__(self, first, second, spacing=6):
        super().__init__()
        self.parts = []
        self.box = QBoxLayout(QBoxLayout.LeftToRight, self)
        self.box.setContentsMargins(0, 0, 0, 0)
        self.box.setSpacing(spacing)
        for n, widgets in enumerate((first, second)):
            part = QWidget()
            row = QHBoxLayout(part)
            row.setContentsMargins(0, 0, 0, 0)
            row.setSpacing(spacing)
            if n:
                row.addStretch(1)
            for w in widgets:
                row.addWidget(w)
            if not n:
                row.addStretch(1)
            self.parts.append(part)
            self.box.addWidget(part, 1 - n)

    def _arrange(self):
        needed = sum(p.sizeHint().width() for p in self.parts) + self.box.spacing()
        way = QBoxLayout.LeftToRight if needed <= self.width() else QBoxLayout.TopToBottom
        if way != self.box.direction():
            self.box.setDirection(way)

    def resizeEvent(self, e):
        super().resizeEvent(e)
        self._arrange()

    def event(self, e):
        if e.type() == QEvent.LayoutRequest:                 # a text got longer or shorter, or a button came or went
            self._arrange()
        return super().event(e)


class ElideButton(QPushButton):
    """A button that shortens its own text ("Expression pe... ▾") when its row runs out of room, instead of pushing things off
    the window. text() stays whole; while it is shortened, hovering shows all of it."""
    SHORTEST = 56

    def __init__(self, text=""):
        super().__init__(text)
        self.setSizePolicy(QSizePolicy.Preferred, QSizePolicy.Fixed)        # QPushButton's own never gets narrower than its text

    def minimumSizeHint(self):
        full = super().minimumSizeHint()
        return QSize(min(full.width(), self.SHORTEST), full.height())

    def shown(self) -> str:
        """The text as it is drawn now."""
        option = QStyleOptionButton()
        self.initStyleOption(option)
        room = self.style().subElementRect(QStyle.SE_PushButtonContents, option, self).width()
        text, metrics = self.text(), self.fontMetrics()
        if not text or metrics.size(Qt.TextShowMnemonic, text).width() <= room:
            return text
        arrow = " ▾" if text.endswith(" ▾") else ""                   # it still says that it opens a menu
        return metrics.elidedText(text.removesuffix(arrow), Qt.ElideRight, max(0, room - metrics.horizontalAdvance(arrow))) + arrow

    def paintEvent(self, e):
        option = QStyleOptionButton()
        self.initStyleOption(option)
        option.text = self.shown()
        QStylePainter(self).drawControl(QStyle.CE_PushButton, option)

    def event(self, e):
        if e.type() == QEvent.ToolTip and self.shown() != self.text():
            whole = self.text().removesuffix(" ▾").replace("&&", "&")
            QToolTip.showText(e.globalPos(), whole + ("\n" + self.toolTip() if self.toolTip() else ""), self)
            return True
        return super().event(e)


class Card(QFrame):
    """A rounded panel with an optional small-caps title; add content with .body (a QVBoxLayout)."""

    def __init__(self, title: str | None = None):
        super().__init__()
        self.setObjectName("card")
        outer = QVBoxLayout(self)
        outer.setContentsMargins(18, 16, 18, 18)
        outer.setSpacing(10)
        self.title = None
        if title:
            self.title = QLabel(title)
            self.title.setObjectName("cardTitle")
            outer.addWidget(self.title)
        self.body = QVBoxLayout()
        self.body.setSpacing(10)
        outer.addLayout(self.body)

    def make_part(self):
        """The content in a widget of its own (`part`), which can be greyed while the title stays readable."""
        outer, self.part = self.layout(), QWidget()
        outer.removeItem(self.body)
        self.body.setContentsMargins(0, 0, 0, 0)
        self.part.setLayout(self.body)
        outer.addWidget(self.part)

    def make_foldable(self, key: str, open_: bool = True):
        """A click on the title hides or shows the content (`part`). Remembered in the app's settings under `key`; `open_` = until then."""
        name, outer = self.title.text(), self.layout()
        self.part = QWidget()
        outer.removeItem(self.body)
        self.body.setContentsMargins(0, 0, 0, 0)
        self.part.setLayout(self.body)
        self.title.hide()
        self.fold = QPushButton()
        self.fold.setProperty("fold", True)
        self.fold.setProperty("card", True)
        self.fold.setCursor(Qt.PointingHandCursor)
        outer.addWidget(self.fold)
        outer.addWidget(self.part)

        def show(on):
            self.part.setVisible(on)
            self.fold.setText(("▾   " if on else "▸   ") + name)

        def clicked():
            on = self.part.isHidden()
            show(on)
            app_settings().setValue(key, on)
        self.fold.clicked.connect(clicked)
        show(app_settings().value(key, open_, type=bool))

    def set_warn(self, on: bool):
        self.setProperty("warn", on)
        self.style().unpolish(self)
        self.style().polish(self)


def option(button, about: str) -> QVBoxLayout:
    """A radio button or a check box with its description right below its text."""
    column = QVBoxLayout()
    column.setSpacing(4)
    column.addWidget(button)
    text = label(about, role="small")
    text.setIndent(26 if isinstance(button, QRadioButton) else 30)       # the box and its gap, see theme.py
    column.addWidget(text)
    return column


class Menu(QMenu):
    """A menu with round corners, and with headings that look like one and not like an entry that is switched off."""

    def __init__(self, *args):
        super().__init__(*args)
        self.setWindowFlags(self.windowFlags() | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint)
        self.setAttribute(Qt.WA_TranslucentBackground)

    def addMenu(self, what):
        if isinstance(what, str):
            menu = Menu(what, self)
            super().addMenu(menu)
            return menu
        return super().addMenu(what)

    def heading(self, text: str):
        words = QLabel(text)
        words.setProperty("role", "menuHead")
        act = QWidgetAction(self)
        act.setDefaultWidget(words)
        act.setText(text)
        act.setEnabled(False)
        self.addAction(act)
        return act


class Floating(QFrame):
    """A panel that floats over the window and closes with a click elsewhere. It paints itself: a window without a frame gets nothing from the style sheet."""

    def __init__(self, parent):
        super().__init__(parent, Qt.Popup | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint)
        self.setAttribute(Qt.WA_TranslucentBackground)

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        p.setPen(QColor(C["edge_hover"]))
        p.setBrush(QColor(C["raised"]))
        p.drawRoundedRect(QRectF(self.rect()).adjusted(.5, .5, -.5, -.5), 14, 14)


class _Lines(QStyledItemDelegate):
    """The lines of a box to choose from: the usual letters, whatever size the box has."""
    LINE, RULE = 32, 9

    @staticmethod
    def _rule(index) -> bool:
        return index.data(Qt.AccessibleDescriptionRole) == "separator"

    def initStyleOption(self, option, index):
        super().initStyleOption(option, index)
        font = QFont(option.font)
        font.setPixelSize(13)
        font.setWeight(QFont.Medium)
        option.font, option.fontMetrics = font, QFontMetrics(font)

    def sizeHint(self, option, index):
        size = super().sizeHint(option, index)
        return QSize(size.width() + 12, self.RULE if self._rule(index) else self.LINE)

    def paint(self, p, option, index):
        if self._rule(index):
            p.fillRect(option.rect.adjusted(8, 4, -8, -4), QColor(C["border"]))
        else:
            super().paint(p, option, index)


class _NoWheel:
    def wheelEvent(self, e):
        e.ignore()                        # scrolling the page must not change a value on the way past


class NoWheelComboBox(_NoWheel, QComboBox):
    """Its list opens below it with at most ROWS lines, in the usual letters however large the box itself is, and at least as wide as its longest line."""
    ROWS = 10

    def __init__(self, *args):
        super().__init__(*args)
        self.setMaxVisibleItems(self.ROWS)
        self.setItemDelegate(_Lines(self))

    def showPopup(self):
        view = self.view()
        view.setTextElideMode(Qt.ElideNone)
        view.setMinimumWidth(max(self.width(), view.sizeHintForColumn(0) + 28))
        super().showPopup()


class ElideComboBox(NoWheelComboBox):
    """The chosen entry ends in "..." when the closed box is too narrow for it."""

    def shown(self) -> str:
        option = QStyleOptionComboBox()
        self.initStyleOption(option)
        room = self.style().subControlRect(QStyle.CC_ComboBox, option, QStyle.SC_ComboBoxEditField, self).width()
        if not self.itemIcon(self.currentIndex()).isNull():
            room -= self.iconSize().width() + 4
        return self.fontMetrics().elidedText(self.currentText(), Qt.ElideRight, max(0, room))

    def paintEvent(self, e):
        option = QStyleOptionComboBox()
        self.initStyleOption(option)
        option.currentText = self.shown()
        painter = QStylePainter(self)
        painter.drawComplexControl(QStyle.CC_ComboBox, option)
        painter.drawControl(QStyle.CE_ComboBoxLabel, option)


class NoWheelDoubleSpinBox(_NoWheel, QDoubleSpinBox):
    pass


class NoWheelSlider(_NoWheel, QSlider):
    pass


def form_row(text: str, widget: QWidget, width: int = 120) -> QWidget:
    row = QWidget()
    lay = QHBoxLayout(row)
    lay.setContentsMargins(0, 0, 0, 0)
    lay.setSpacing(12)
    lb = QLabel(text)
    lb.setProperty("muted", True)
    lb.setFixedWidth(width)
    lay.addWidget(lb)
    lay.addWidget(widget, 1)
    return row


PEDAL_TEXT = QRegularExpression("[ -~]*")            # what the pedal can store and show: printable ASCII
PEDAL_TEXT_HINT = tr("The pedal can show only Latin letters, digits and signs.")


def pedal_text(text: str) -> str:
    """`text` with what the pedal cannot show left out ("Café" becomes "Cafe")."""
    plain = unicodedata.normalize("NFKD", text)
    return " ".join("".join(c for c in plain if " " <= c <= "~").split())


def pedal_name_box(text: str = "", length: int = 11) -> QLineEdit:
    """A text box that takes only what the pedal can store. `inputRejected` tells when something was refused."""
    box = QLineEdit(text)
    box.setMaxLength(length)
    box.setValidator(QRegularExpressionValidator(PEDAL_TEXT, box))
    return box


def ask_pedal_name(parent, title: str, question: str, text: str, length: int) -> str | None:
    """Ask for a name until the pedal can show it (None = cancelled)."""
    note = ""
    while True:
        text, ok = QInputDialog.getText(parent, title, question + note, text=text)
        if not ok:
            return None
        text = text.strip()
        if text and len(text) <= length and PEDAL_TEXT.match(text).capturedLength() == len(text):
            return text
        note = "\n" + (trn(length, "Give it a name (1 to {n} characters).", "Give it a name (1 to {n} characters).")
                       if not text or len(text) > length else PEDAL_TEXT_HINT)


def ask_save_path(parent, title: str, start: str, file_filter: str, ending: str) -> str:
    """The name to save under ("" = cancelled). Linux file dialogs give the name as it was typed: a missing ending is added here, and
    then this app has to ask about replacing a file, because the dialog asked about the name without it."""
    while True:
        path, _ = QFileDialog.getSaveFileName(parent, title, start, file_filter)
        if not path or path.lower().endswith(ending):
            return path
        path += ending
        if not Path(path).exists() or QMessageBox.question(
                parent, tr("Replace file"), tr("{file} already exists. Replace it?", file=Path(path).name),
                QMessageBox.Yes | QMessageBox.No, QMessageBox.No) == QMessageBox.Yes:
            return path
        start = path


def app_settings() -> QSettings:
    """The app's settings (Windows: the registry). The format is named explicitly so the tests can switch to files: the registry
    cannot be redirected to a test folder."""
    return QSettings(QSettings.defaultFormat(), QSettings.UserScope, "gp100-mods", "firmware-builder")


class PreviewScreen(QLabel):
    """The animation inside a dark bezel, like the pedal's display."""

    def __init__(self, scale=2.0, bezel=14):
        super().__init__()
        self.size_ = QSize(round(F.WIDTH * scale), round(F.HEIGHT * scale))
        self.setFixedSize(self.size_ + QSize(2 * bezel, 2 * bezel))
        self.setAlignment(Qt.AlignCenter)
        self.setStyleSheet("background:#050607; border:2px solid #2f3440; border-radius:14px; color:#5b6272;")
        self.movie = None
        self.show_text(tr("No animation"))

    def show_text(self, text):
        self._stop()
        self.setText(text)

    def _stop(self):
        if self.movie:
            self.movie.stop()
            self.movie.deleteLater()
            self.movie = None

    def play(self, gif_bytes: bytes):
        self._stop()
        self.movie = QMovie(self)
        data = QBuffer(self.movie)                  # from memory: a temp file stays locked on Windows while the movie has it open
        data.setData(gif_bytes)
        data.open(QIODevice.ReadOnly)
        self.movie.setDevice(data)
        self.movie.setScaledSize(self.size_)
        self.setMovie(self.movie)
        self.movie.start()
