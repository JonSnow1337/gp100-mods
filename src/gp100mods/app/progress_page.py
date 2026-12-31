"""What was practised: time, results, what goes wrong most, and every session with a way to repeat it."""
from __future__ import annotations

import time
from collections import Counter
from datetime import date, timedelta

from PySide6.QtCore import QDate, QLocale, QPointF, QRectF, Qt, Signal
from PySide6.QtGui import QColor, QFont, QPainter, QPainterPath, QPen
from PySide6.QtWidgets import QHBoxLayout, QToolTip, QVBoxLayout, QWidget

from gp100mods.i18n import language, tr, trn

from .learn_widgets import bars_text, button, percent, scrolled
from .pieces import Panel, Ring, RowsPanel, quiet, section
from .theme import C, changed
from .widgets import NoWheelComboBox, app_settings, label

DAYS, SESSIONS_SHOWN, LOOKED_AT = 14, 30, 10
SLOWEST = 40                                    # BPM of an exercise


def day_of(entry) -> date:
    return date.fromtimestamp(entry["when"])


def day_text(d: date, long=False) -> str:
    return QLocale(language()).toString(QDate(d.year, d.month, d.day), "d MMMM" if long else "d MMM")


def duration(seconds: float) -> str:
    minutes = round(seconds / 60)
    return tr("{h} h {m} min", h=minutes // 60, m=minutes % 60) if minutes >= 60 else tr("{m} min", m=minutes)


def streak(history, today: date) -> int:
    """Days in a row up to today; a day that has only just begun does not end it."""
    days, at, n = {day_of(h) for h in history}, today, 0
    if at not in days:
        at -= timedelta(days=1)
    while at in days:
        n, at = n + 1, at - timedelta(days=1)
    return n


class Chart(QWidget):
    """What both charts share: the plot's place, the grid, and a tip for the mark under the mouse."""
    LEFT, BOTTOM, TOP = 38, 22, 10

    def __init__(self, name: str):
        super().__init__()
        self.points, self.top, self.at = [], 1.0, None          # points: (label under the axis or "", value, tip)
        self.setFixedHeight(170)
        self.setMouseTracking(True)
        self.setAccessibleName(name)

    def show_points(self, points, top: float):
        self.points, self.top, self.at = points, top, None
        self.setAccessibleDescription("; ".join(tip for _, _, tip in points[-10:]))
        self.update()

    def plot(self) -> QRectF:
        return QRectF(self.LEFT, self.TOP, self.width() - self.LEFT - 8, self.height() - self.TOP - self.BOTTOM)

    def x(self, i: int) -> float:
        r = self.plot()
        return r.left() + (i + .5) * r.width() / max(1, len(self.points))

    def y(self, value: float) -> float:
        r = self.plot()
        return r.bottom() - value / self.top * r.height()

    def mouseMoveEvent(self, e):
        r = self.plot()
        i = int((e.position().x() - r.left()) / r.width() * len(self.points)) if self.points else -1
        at = i if 0 <= i < len(self.points) and r.left() <= e.position().x() else None
        if at != self.at:
            self.at = at
            self.update()
        if at is None:
            QToolTip.hideText()
        else:
            QToolTip.showText(e.globalPosition().toPoint(), self.points[at][2], self)

    def leaveEvent(self, _):
        self.at = None
        self.update()

    def grid(self, p, ticks):
        r, font = self.plot(), QFont(self.font())
        font.setPixelSize(11)
        p.setFont(font)
        for value, text in ticks:
            p.setPen(QPen(QColor(C["border"]), 1))
            p.drawLine(QPointF(r.left(), self.y(value)), QPointF(r.right(), self.y(value)))
            p.setPen(QColor(C["muted"]))
            p.drawText(QRectF(0, self.y(value) - 8, self.LEFT - 8, 16), Qt.AlignRight | Qt.AlignVCenter, text)
        for i, (text, _, _) in enumerate(self.points):
            if text:
                p.drawText(QRectF(self.x(i) - 40, r.bottom() + 4, 80, 16), Qt.AlignCenter, text)


class DaysChart(Chart):
    """Minutes per day."""

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        self.grid(p, [(0, "0"), (self.top / 2, f"{self.top / 2:g}"), (self.top, f"{self.top:g}")])
        width, base = min(24.0, self.plot().width() / max(1, len(self.points)) - 2), self.y(0)
        for i, (_, value, _) in enumerate(self.points):
            if value <= 0:
                continue
            x, y = self.x(i) - width / 2, min(self.y(value), base - 3)
            radius, path = min(4.0, base - y), QPainterPath()
            path.moveTo(x, base)
            path.lineTo(x, y + radius)
            path.quadTo(x, y, x + radius, y)
            path.lineTo(x + width - radius, y)
            path.quadTo(x + width, y, x + width, y + radius)
            path.lineTo(x + width, base)
            p.fillPath(path, QColor(C["accent_hover"] if i == self.at else C["accent"]))


class ResultsChart(Chart):
    """The results of one exercise or song, one session after the other."""

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        self.grid(p, [(0, "0%"), (.5, "50%"), (1, "100%")])
        dots = [QPointF(self.x(i), self.y(v)) for i, (_, v, _) in enumerate(self.points)]
        if self.at is not None:
            p.setPen(QPen(QColor(C["muted"]), 1))
            p.drawLine(QPointF(dots[self.at].x(), self.plot().top()), QPointF(dots[self.at].x(), self.plot().bottom()))
        p.setPen(QPen(QColor(C["accent"]), 2, Qt.SolidLine, Qt.RoundCap, Qt.RoundJoin))
        p.drawPolyline(dots)
        p.setPen(QPen(QColor(C["card"]), 2))
        p.setBrush(QColor(C["accent"]))
        for i, d in enumerate(dots):
            if len(dots) <= 30 or i in (0, len(dots) - 1, self.at):
                p.drawEllipse(d, 5, 5)
        if dots:
            font = QFont(self.font())
            font.setPixelSize(12)
            font.setBold(True)
            p.setFont(font)
            p.setPen(QColor(C["text"]))
            below = dots[-1].y() < 36
            p.drawText(QRectF(dots[-1].x() - 60, dots[-1].y() + (8 if below else -24), 66, 16), Qt.AlignRight, percent(self.points[-1][1]))


class SessionRow(QWidget):
    repeat = Signal(object)

    def __init__(self, entry):
        super().__init__()
        row = QHBoxLayout(self)
        row.setContentsMargins(0, 7, 0, 7)
        row.setSpacing(14)
        row.addWidget(Ring(entry.get("overall"), 36))
        text = QVBoxLayout()
        text.setSpacing(1)
        text.addWidget(label(title_of(entry), role="strong"))
        details = [duration(entry.get("seconds", 0))] if entry.get("seconds", 0) >= 60 else []
        if entry.get("bpm"):
            details.append(f"{entry['bpm']} BPM")
        if entry.get("worst"):
            details.append(tr("hardest: {bars}", bars=bars_text(*entry["worst"])))
        if details:
            text.addWidget(label("  ·  ".join(details), role="small"))
        row.addLayout(text, 1)
        row.addWidget(label(f"{day_text(day_of(entry))}, {time.strftime('%H:%M', time.localtime(entry['when']))}", role="small", wrap=False))
        row.addWidget(quiet(tr("Again"), lambda: self.repeat.emit(entry)))


def advice() -> dict:
    """What to do about the kind of mistake that was made most: (what it is, what helps, the change of the tempo)."""
    return {"late": (tr("You are often a little late"), tr("Play the same thing slower until every note sits on the click."), -10),
            "early": (tr("You are often a little early"), tr("Slow down and wait for the click: it is faster to relax than to hurry."), -10),
            "missed": (tr("Some notes are missing"), tr("Slower, and louder: every note has to be heard, also the short ones."), -10),
            "a fret beside": (tr("Your fingers land a fret beside"), tr("Look at the shape on the neck first, then play it slowly without stopping."), -10),
            "wrong octave": (tr("Right note, wrong octave"), tr("Look at the tab again: the same note lies in several places on the neck."), 0),
            "wrong note": (tr("Some notes are other ones"), tr("Listen to it once with “Hear it”, then play it slowly."), -10),
            "chord incomplete": (tr("Your chords are not complete"), tr("Pick the strings of the chord one by one: each of them has to ring."), -10),
            "bend too low": (tr("Your bends stay too low"), tr("Bends and vibrato shows the pitch while you bend: push until the line reaches the target."), None),
            "bend too high": (tr("Your bends go too far"), tr("Bends and vibrato shows the pitch while you bend: stop when the line reaches the target."), None),
            "cut short": (tr("Your notes end too soon"), tr("Keep the finger down until the next note begins."), 0),
            "extra": (tr("There are notes nobody wrote"), tr("Rest the picking hand on the low strings, so that they stay quiet."), 0)}


def title_of(entry) -> str:
    return tr(entry.get("title", "")) if entry.get("kind") == "exercise" else entry.get("title", "")


class ProgressPage(QWidget):
    def __init__(self, studio):
        super().__init__()
        self.studio = studio
        inner = QWidget()
        v = QVBoxLayout(inner)
        v.setContentsMargins(0, 0, 0, 0)
        v.setSpacing(14)
        self.empty = Panel(hero=True, margins=(26, 22, 26, 22))
        self.empty.body.addWidget(label(tr("Nothing practised yet"), role="h2"))
        self.empty.body.addWidget(label(tr("After the first exercise or song that you play along to, you see here how often you practise, how your results "
                                           "change and what to work on."), muted=True))
        self.empty.body.addWidget(button(tr("Go to Practice"), lambda: self._go("PRACTICE_PAGE"), primary=True), 0, Qt.AlignLeft)
        v.addWidget(self.empty)
        self.full = QWidget()
        fv = QVBoxLayout(self.full)
        fv.setContentsMargins(0, 0, 0, 0)
        fv.setSpacing(14)
        head = QVBoxLayout()
        head.setSpacing(2)
        self.week, self.week_more = label("", role="huge"), label("", muted=True)
        head.addWidget(self.week)
        head.addWidget(self.week_more)
        fv.addLayout(head)
        pair = QHBoxLayout()
        pair.setSpacing(14)
        card = Panel(spacing=10)
        title = section(tr("Minutes per day"))
        title.setFixedHeight(32)
        card.body.addWidget(title)
        self.days = DaysChart(tr("Minutes per day"))
        card.body.addWidget(self.days)
        pair.addWidget(card, 1)
        card = Panel(spacing=10)
        self.which = NoWheelComboBox()
        self.which.setAccessibleName(tr("Exercise or song"))
        self.which.setStyleSheet("QComboBox { background: transparent; border-color: transparent; font-size: 15px; font-weight: 600; padding: 4px 0; }")
        self.which.setMinimumWidth(120)
        self.which.setFixedHeight(32)
        self.which.setSizeAdjustPolicy(NoWheelComboBox.AdjustToMinimumContentsLengthWithIcon)
        self.which.activated.connect(self._show_results)
        card.body.addWidget(self.which)
        self.results = ResultsChart(tr("Results"))
        card.body.addWidget(self.results)
        pair.addWidget(card, 1)
        fv.addLayout(pair)
        self.work = Panel(hero=True, margins=(24, 16, 24, 16))
        row = QHBoxLayout()
        row.setSpacing(18)
        texts = QVBoxLayout()
        texts.setSpacing(3)
        self.work_title, self.work_text = label("", role="h2"), label("", role="small")
        texts.addWidget(label(tr("Work on this"), role="small"))
        texts.addWidget(self.work_title)
        texts.addWidget(self.work_text)
        row.addLayout(texts, 1)
        self.work_btn = button("", self._work, primary=True)
        row.addWidget(self.work_btn, 0, Qt.AlignVCenter)
        self.work.body.addLayout(row)
        fv.addWidget(self.work)
        self.list = RowsPanel()
        fv.addWidget(self.list)
        v.addWidget(self.full)
        v.addStretch(1)
        out = QVBoxLayout(self)
        out.setContentsMargins(0, 0, 0, 0)
        out.addWidget(scrolled(inner))
        studio.historyChanged.connect(self.refresh)
        changed.signal.connect(self._recolor)
        self.refresh()

    def _recolor(self):                                # not connect(self.update): with the tests' watchers Qt would keep a closed widget
        self.update()

    def refresh(self):
        history, today = self.studio.history, date.today()
        self.empty.setVisible(not history)
        self.full.setVisible(bool(history))
        if not history:
            return
        monday = today - timedelta(days=today.weekday())
        week = [h for h in history if day_of(h) >= monday]
        before = [h for h in history if monday - timedelta(days=7) <= day_of(h) < monday]
        mean = lambda hs: (lambda r: sum(r) / len(r) if r else None)([h["overall"] for h in hs if h.get("overall") is not None])     # noqa: E731
        now, then = mean(week), mean(before)
        self.week.setText(tr("{time} this week", time=duration(sum(h.get("seconds", 0) for h in week))) if week else tr("Nothing practised this week yet"))
        more = []
        if now is not None:
            more.append(tr("{result} on average", result=percent(now)) + (", " + tr("last week {result}", result=percent(then)) if then is not None else ""))
        elif before:
            more.append(tr("last week {time}", time=duration(sum(h.get("seconds", 0) for h in before))))
        days_running = streak(history, today)
        if days_running > 1:
            more.append(trn(days_running, "{n} day in a row", "{n} days in a row"))
        self.week_more.setText("  ·  ".join(more))
        self.week_more.setVisible(bool(more))
        minutes = Counter()
        for h in history:
            minutes[day_of(h)] += h.get("seconds", 0) / 60
        days = [today - timedelta(days=DAYS - 1 - i) for i in range(DAYS)]
        most = max(minutes[d] for d in days)
        top = next(t for t in (10, 20, 30, 60, 90, 120, 180, 240, 480, 1440) if t >= most)
        self.days.show_points([(day_text(d) if i % 4 == 1 else "", minutes[d], f"{day_text(d, True)}: {duration(minutes[d] * 60)}") for i, d in enumerate(days)], top)
        names, now = {}, self.which.currentData()
        for h in reversed(history):
            if h.get("overall") is not None:
                names.setdefault(h["id"], title_of(h))
        self.which.clear()
        for id_, name in names.items():
            self.which.addItem(name, id_)
        self.which.setCurrentIndex(max(0, self.which.findData(now)))
        self._show_results()
        self._show_work(history[-LOOKED_AT:])
        self.list.clear()
        for h in reversed(history[-SESSIONS_SHOWN:]):
            row = SessionRow(h)
            row.repeat.connect(self._repeat)
            self.list.add(row)

    def _show_work(self, sessions):
        """The kind of mistake made most, and the last session that had it: there it is worked on."""
        wrong, known = Counter(), advice()
        for h in sessions:
            wrong.update({k: n for k, n in (h.get("mistakes") or {}).items() if k in known})
        self.work.setVisible(bool(wrong))
        if not wrong:
            return
        kind, n = wrong.most_common(1)[0]
        title, text, self.slower = known[kind]
        self.work_on = next(h for h in reversed(sessions) if (h.get("mistakes") or {}).get(kind))
        self.work_title.setText(title)
        self.work_text.setText(trn(n, "{n} time in your last sessions.", "{n} times in your last sessions.") + " " + text)
        self.work_btn.setText(tr("Practise bends") if self.slower is None else tr("Practise slower") if self.slower else tr("Practise again"))

    def _work(self):
        if self.slower is None:
            self._repeat({"kind": "exercise", "id": "bends"})
            return
        entry = self.work_on
        if self.slower and entry.get("kind") != "exercise":
            entry = {**entry, "speed": max(25, (entry.get("speed") or 100) + self.slower)}
        elif self.slower and entry.get("bpm"):                # the exercise opens with it
            app_settings().setValue(f"practice/bpm/{entry['id']}", max(SLOWEST, entry["bpm"] + self.slower))
        self._repeat(entry)

    def _show_results(self, *_):
        entries = [h for h in self.studio.history if h["id"] == self.which.currentData() and h.get("overall") is not None][-40:]
        ends = {0, len(entries) - 1}
        self.results.show_points([(day_text(day_of(h)) if i in ends else "", h["overall"],
                                   f"{day_text(day_of(h), True)}: {percent(h['overall'])}" + (f", {h['bpm']} BPM" if h.get("bpm") else ""))
                                  for i, h in enumerate(entries)], 1.0)

    def _go(self, page: str):
        from . import main
        self.studio.window.show_page(getattr(main, page))

    def _repeat(self, entry):
        self.studio.window.practise_again(entry)
