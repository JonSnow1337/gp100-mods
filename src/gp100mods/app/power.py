"""How much of the pedal's processing power effects use: the little bar under each effect in the Add screen, and the
"Pedal power" strip of the Editor (what the chain is expected to use, and what the pedal really measures)."""
from __future__ import annotations

from PySide6.QtCore import QRectF, Qt
from PySide6.QtGui import QColor, QFont, QPainter, QPixmap
from PySide6.QtWidgets import QFrame, QHBoxLayout, QLabel, QSizePolicy, QVBoxLayout, QWidget

from .look import help_button
from .theme import C, family_color

GUESS_HELP = ("Like toys in a box: every effect takes some room. At 100% the box is full and no more effects fit. "
              "This is a guess made before you play.")
MEASURED_HELP = ("This is how hard the pedal is really working. It is not the same as the box on the left, "
                 "so the numbers can be different.")
LEGEND = "The bar shows how much of the pedal's processing power an effect uses. At 100% the pedal is full."


def usage_color(percent: int) -> str:
    return C["ok"] if percent < 20 else C["warn"] if percent < 45 else C["accent"]


def usage_pixmap(base: QPixmap, percent: int, width: int = 104) -> QPixmap:
    """The effect's picture with a small bar and "uses X%" under it."""
    out = QPixmap(width, base.height() + 22)
    out.fill(Qt.transparent)
    p = QPainter(out)
    p.setRenderHint(QPainter.Antialiasing)
    p.drawPixmap((width - base.width()) // 2, 0, base)
    y = base.height() + 4
    p.setPen(Qt.NoPen)
    p.setBrush(QColor(C["input"]))
    p.drawRoundedRect(QRectF(14, y, width - 28, 6), 3, 3)
    p.setBrush(QColor(usage_color(percent)))
    p.drawRoundedRect(QRectF(14, y, max(6.0, (width - 28) * min(percent, 100) / 100), 6), 3, 3)
    font = QFont()
    font.setPointSize(8)
    p.setFont(font)
    p.setPen(QColor(C["muted"]))
    p.drawText(QRectF(0, y + 7, width, 14), Qt.AlignHCenter, f"uses {percent}%")
    p.end()
    return out


class SegmentBar(QWidget):
    """One bar for the whole chain: a coloured piece per effect, and a red mark where the pedal is full."""

    def __init__(self):
        super().__init__()
        self.segments, self.budget = [], 72           # [(label, cost, colour)]
        self.setFixedHeight(12)
        self.setSizePolicy(QSizePolicy.Expanding, QSizePolicy.Fixed)

    def set_segments(self, segments, budget):
        self.segments, self.budget = list(segments), max(1, budget)
        self.update()

    def paintEvent(self, _e):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        total = sum(c for _, c, _ in self.segments)
        scale = max(self.budget, total)                # over the limit: the bar still shows everything, the mark moves left
        w, h = self.width() - 2, self.height()
        p.setPen(Qt.NoPen)
        p.setBrush(QColor(C["input"]))
        p.drawRoundedRect(QRectF(0, 0, w, h), 4, 4)
        x = 0.0
        font = QFont()
        font.setPixelSize(9)
        p.setFont(font)
        for name, cost, colour in self.segments:
            sw = w * cost / scale
            if sw < 1:
                continue
            p.setBrush(QColor(colour))
            p.drawRoundedRect(QRectF(x, 0, max(2.0, sw - 2), h), 3, 3)
            if sw > 44:
                p.setPen(QColor(C["input"]))
                p.drawText(QRectF(x, 0, sw - 2, h), Qt.AlignCenter, name)
                p.setPen(Qt.NoPen)
            x += sw
        if total > self.budget:
            p.setBrush(QColor(C["danger"]))
            p.drawRect(QRectF(w * self.budget / scale - 1, -1, 2, h + 2))
        p.end()


class PowerCard(QFrame):
    """"Pedal power": the chain's expected share of the pedal's budget, and the load the pedal measures itself."""

    def __init__(self):
        super().__init__()
        self.setObjectName("card")
        lay = QHBoxLayout(self)
        lay.setContentsMargins(14, 8, 14, 8)
        lay.setSpacing(16)
        left = QVBoxLayout()
        left.setSpacing(5)
        top = QHBoxLayout()
        top.setSpacing(10)
        title = QLabel("PEDAL POWER")
        title.setObjectName("cardTitle")
        top.addWidget(title)
        self.used = QLabel("")
        top.addWidget(self.used)
        top.addWidget(help_button(GUESS_HELP))
        top.addStretch(1)
        left.addLayout(top)
        self.bar = SegmentBar()
        left.addWidget(self.bar)
        lay.addLayout(left, 1)
        right = QHBoxLayout()
        right.setSpacing(8)
        lines = QVBoxLayout()
        lines.setSpacing(2)
        self.now = QLabel("")
        self.peak = QLabel("")
        for lb in (self.now, self.peak):
            lb.setProperty("role", "small")
            lines.addWidget(lb)
        right.addLayout(lines)
        self.measured_help = help_button(MEASURED_HELP)
        right.addWidget(self.measured_help, 0, Qt.AlignVCenter)
        self.measured = QWidget()
        self.measured.setLayout(right)
        right.setContentsMargins(0, 0, 0, 0)
        lay.addWidget(self.measured, 0)
        self.measured.hide()                           # until the pedal has told us (older firmware never does)

    def set_chain(self, blocks, cat):
        """`blocks`: the patch's blocks (Block objects)."""
        segments = [(cat.label(b.effect) if b.effect else "?", b.effect.cost if b.effect else 0, family_color(b.family))
                    for b in blocks]
        cost = cat.chain_cost(b.effect for b in blocks)
        percent = cat.percent(cost)
        self.used.setText(f"{percent}% used  (full at 100%)")
        self.used.setStyleSheet(f"color:{C['danger']}" if percent > 100 else "")
        # a second NAM is refused by the pedal: show it as the whole budget, like the pedal's own count
        nam_seen = False
        fixed = []
        for (name, c, col), b in zip(segments, blocks):
            is_nam = b.effect is not None and b.family == 0 and b.effect.name == "NAM"
            fixed.append((name, cat.cpu_budget if is_nam and nam_seen else c, col))
            nam_seen |= is_nam
        self.bar.set_segments(fixed, cat.cpu_budget)

    def set_measured(self, info):
        """`info`: the pedal's diagnostics (percent of one audio block), or None."""
        if not info:
            self.measured.hide()
            return
        self.now.setText(f"Measured on the pedal: {info['cpu_last']:.0f}% busy now")
        self.peak.setText(f"Highest since reset: {info['cpu_peak']:.0f}%")
        self.measured.show()
