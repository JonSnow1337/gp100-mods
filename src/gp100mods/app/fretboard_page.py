"""The fretboard: the notes of a scale, a chord or an interval on the player's own instrument, its shapes, and what the pedal hears."""
from __future__ import annotations

from PySide6.QtCore import QTimer, Qt
from PySide6.QtWidgets import QGridLayout, QHBoxLayout, QVBoxLayout, QWidget

from gp100mods.i18n import tr
from gp100mods.music import exercises, synth
from gp100mods.music.fretboard import CAGED_SCALES, Shape, boxes, caged, caged_scale, grips, has_caged, triads
from gp100mods.music.theory import CHORDS, INTERVAL_NAMES, INTERVALS, SCALES, NoteSet, identify, note_name, pitch_class, triads_in

from .learn_widgets import Grip, Needle, RootBox, Segments, button, scrolled
from .look import Toggle, help_button
from .neck import DEGREES, INTERVALS as BY_INTERVAL, NOTES, NOTHING, Neck, interval_color, scale_marks
from .pieces import Panel, quiet, section, soft
from .theme import C, changed
from .widgets import NoWheelComboBox, app_settings, label

SCALE, CHORD, INTERVAL, ALL = "scale", "chord", "interval", "all"
EVERY_NOTE = NoteSet("all", "All notes", "", SCALES["chromatic"].intervals)
LIBRARY = {SCALE: SCALES, CHORD: CHORDS, INTERVAL: INTERVALS}
WHOLE = ""
GRIPS = 7                                   # of a chord, side by side


def swatches(notes: NoteSet, root: str) -> str:
    """The legend: every interval with its colour, its note and its name on hover."""
    return "&nbsp;&nbsp; ".join(
        f"<span style='color:{interval_color(i)}'>●</span> {'R' if i == '1' else i}&nbsp;<b>{n}</b>" for i, n in zip(notes.intervals, notes.notes(root)))


CAGED, PER_STRING = "caged", "3nps"                      # the two ways to cut a seven-note scale into positions


def system_box() -> Segments:
    """The choice between them."""
    box = Segments([(CAGED, "CAGED"), (PER_STRING, tr("3 notes per string"))])
    box.row.addSpacing(3)
    box.row.addWidget(help_button(
        tr("CAGED divides the neck into five areas. Each is named after the open chord whose shape lies in it: C, A, G, E or D. “E shape” means that the "
           "scale lies around a chord you grip like an open E (or Em), only higher up the neck. The letter names the shape, not the key: all five "
           "shapes hold the same scale.") + "<br><br>" +
        tr("“3 notes per string” divides the neck into seven positions with three notes on every string. The fingers stretch further, but the picking "
           "stays the same on every string.")))
    box.changed.connect(lambda v: app_settings().setValue("scales/system", v))
    show_system(box)
    return box


def show_system(box: Segments):
    box.set_value(app_settings().value("scales/system", CAGED, str))


def shapes_of(instrument, root: str, kind: str, notes: NoteSet, system: str = CAGED) -> list[tuple[str, Shape]]:
    """(what to call it, the shape): the positions that are worth learning for this scale or chord."""
    if kind == SCALE and system == CAGED and notes.id in CAGED_SCALES:
        found = [caged_scale(instrument, root, letter, notes.id) for letter in "EDCAG"]
        if any(found):
            return [(tr("{letter} shape", letter=s.name), s) for s in found if s]
    if kind == SCALE:
        return [(tr("Position {name}", name=s.name), s) for s in sorted(boxes(instrument, root, notes), key=lambda s: s.frets)]
    if kind == CHORD and notes.id in ("maj", "min"):
        found = [(tr("{letter} shape", letter=s.name), s) for s in caged(instrument, root, notes.id == "min")]
        if found:
            return found
    if kind == CHORD:
        top = len(instrument.strings) - 3
        return [(tr("Triad, fret {fret}", fret=s.frets[0]), s) for s in triads(instrument, root, notes) if s.name.startswith(f"{top}.")][:6]
    return []


class FretboardPage(QWidget):
    def __init__(self, studio):
        super().__init__()
        self.studio, s = studio, app_settings()
        inner = QWidget()
        v = QVBoxLayout(inner)
        v.setContentsMargins(0, 0, 0, 0)
        v.setSpacing(14)
        top = QHBoxLayout()
        top.setSpacing(6)
        self.root = RootBox(s.value("fretboard/root", "A", str))
        self.root.chosen.connect(self._changed)
        self.root.setFixedWidth(88)
        self.what = NoWheelComboBox()
        self.what.setAccessibleName(tr("Which one"))
        self.what.setSizeAdjustPolicy(NoWheelComboBox.AdjustToMinimumContentsLengthWithIcon)
        self.what.setMinimumWidth(190)
        self.what.setMaximumWidth(460)
        self.what.setMaxVisibleItems(12)
        self.what.activated.connect(self._changed)
        for box in (self.root, self.what):
            box.setStyleSheet("QComboBox { background: transparent; border-color: transparent; font-size: 26px; font-weight: 700; padding: 4px 6px; }")
        top.addWidget(self.root)
        top.addWidget(self.what, 1)
        top.addStretch(1)
        self.hear = soft(tr("Hear"), self._hear)
        self.practise = button(tr("Practise it"), self._practise, primary=True)
        top.addWidget(self.hear)
        top.addSpacing(4)
        top.addWidget(self.practise)
        v.addLayout(top)
        row = QHBoxLayout()
        row.setSpacing(16)
        self.kind = Segments([(SCALE, tr("Scale")), (CHORD, tr("Chord")), (INTERVAL, tr("Interval")), (ALL, tr("All notes"))],
                             s.value("fretboard/kind", SCALE, str))
        self.kind.changed.connect(self._kind_changed)
        row.addWidget(self.kind, 0, Qt.AlignVCenter)
        self.about = label("", role="small")                  # what it is, and the chords of a scale
        row.addWidget(self.about, 1)
        v.addLayout(row)

        card = Panel(margins=(22, 14, 22, 16), spacing=12)
        row = QHBoxLayout()
        self.legend = label("", wrap=True)
        self.legend.setTextFormat(Qt.RichText)
        row.addWidget(self.legend, 1)
        self.labels = Segments([(NOTES, tr("Notes")), (BY_INTERVAL, tr("Intervals")), (DEGREES, tr("Degrees")), (NOTHING, tr("Nothing"))],
                               s.value("fretboard/labels", NOTES, str))
        self.labels.changed.connect(self._changed)
        row.addWidget(self.labels)
        card.body.addLayout(row)
        self.neck = Neck(studio.instrument)
        self.neck.clicked.connect(self._clicked)
        card.body.addWidget(self.neck)
        self.shapes = Segments([])
        self.shapes.changed.connect(self._shape_chosen)
        card.body.addWidget(self.shapes, 0, Qt.AlignHCenter)
        self.system = system_box()
        self.system.changed.connect(self._changed)
        card.body.addWidget(self.system, 0, Qt.AlignHCenter)
        v.addWidget(card)

        self.grips_card = Panel()
        self.grips_card.body.addWidget(section(tr("Grips")))
        self.grips = QGridLayout()
        self.grips.setSpacing(8)
        self.grips.setColumnStretch(GRIPS, 1)
        self.grips_card.body.addLayout(self.grips)
        self.grip, self.cards = None, []                      # the one that was clicked; all of them
        v.addWidget(self.grips_card)

        pair = QHBoxLayout()
        pair.setSpacing(14)
        live = Panel()
        row = QHBoxLayout()
        row.addWidget(section(tr("Show what I play")), 1)
        self.listen_btn = Toggle()
        self.listen_btn.setAccessibleName(tr("Listen to the guitar"))
        self.listen_btn.clicked.connect(lambda _=False: self._toggle_listening())
        row.addWidget(self.listen_btn)
        live.body.addLayout(row)
        self.live_text = label("", role="small")
        live.body.addWidget(self.live_text)
        self.needle = Needle()
        live.body.addWidget(self.needle)
        live.body.addStretch(1)
        pair.addWidget(live, 1)
        mine = Panel()
        row = QHBoxLayout()
        row.addWidget(section(tr("Which chord is this?")), 1)
        self.strum = quiet(tr("Hear them"), lambda: studio.play(synth.strum(self._selected_pitches())))
        self.clear = quiet(tr("Clear"), self._clear)
        row.addWidget(self.strum)
        row.addWidget(self.clear)
        mine.body.addLayout(row)
        self.picked = label("")
        self.picked.setTextFormat(Qt.RichText)
        mine.body.addWidget(self.picked)
        mine.body.addStretch(1)
        pair.addWidget(mine, 1)
        v.addLayout(pair)
        v.addStretch(1)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.addWidget(scrolled(inner))

        self.last = None
        self.fade = QTimer(self)                      # a note stays visible for a moment after it has ended
        self.fade.setSingleShot(True)
        self.fade.setInterval(700)
        self.fade.timeout.connect(lambda: (self.neck.show_sounding({}), self.needle.show_heard(None)))
        studio.instrumentChanged.connect(self._instrument_changed)
        studio.heard.connect(self._heard)
        studio.listeningChanged.connect(self._show_listening)
        studio.showScale.connect(self.show_scale)
        changed.signal.connect(self._draw)
        self._fill(s.value("fretboard/what", "minor_pentatonic", str))
        self._changed()
        self._show_listening()
        self._show_picked()

    # ---- what is shown
    def _fill(self, current=""):
        self.what.clear()
        library = LIBRARY.get(self.kind.value(), {})
        group = None
        for id_, notes in library.items():
            if group is not None and notes.group != group:
                self.what.insertSeparator(self.what.count())
            group = notes.group
            self.what.addItem(tr(notes.name) + (f"  ({notes.symbol})" if notes.symbol else ""), id_)
        self.what.setCurrentIndex(max(0, self.what.findData(current)))
        self.what.setEnabled(bool(library))

    def notes(self) -> NoteSet:
        return LIBRARY.get(self.kind.value(), {}).get(self.what.currentData(), EVERY_NOTE)

    def show_scale(self, id_: str, root: str):
        kind = next((k for k, lib in LIBRARY.items() if id_ in lib), SCALE)
        self.kind.set_value(kind)
        self._fill(id_)
        self.root.set_root(root)
        self._changed()

    def _kind_changed(self, _):
        self._fill()
        self._changed()

    def _instrument_changed(self):
        self.neck.set_instrument(self.studio.instrument)
        self._changed()
        self._show_picked()

    def _changed(self, *_):
        s = app_settings()
        for key, value in (("root", self.root.root()), ("kind", self.kind.value()), ("what", self.what.currentData() or ""), ("labels", self.labels.value())):
            s.setValue(f"fretboard/{key}", value)
        found = shapes_of(self.studio.instrument, self.root.root(), self.kind.value(), self.notes(), self.system.value())
        self.system.setVisible(self.kind.value() == SCALE and self.notes().id in CAGED_SCALES and has_caged(self.studio.instrument))
        self.found = {str(i): shape for i, (_, shape) in enumerate(found, 1)}
        before = self.shapes.value()
        self.shapes.set_choices([(WHOLE, tr("Whole neck"))] + [(str(i), name) for i, (name, _) in enumerate(found, 1)] if found else [], before)
        self.shapes.setVisible(bool(found))
        self._show_about()
        self._show_grips()
        self._draw()

    def _show_about(self):
        notes, root, kind = self.notes(), self.root.root(), self.kind.value()
        if notes is EVERY_NOTE:
            self.about.setText("")
            return
        text = tr(notes.about) if notes.about else ", ".join(tr(INTERVAL_NAMES[i]).lower() for i in notes.intervals)
        chords = triads_in(notes, root) if kind == SCALE else []
        self.about.setText(text + ("<br>" + tr("Its chords: {chords}", chords=f"<b style='color:{C['text']}'>" + "&nbsp;&nbsp; ".join(chords) + "</b>") if chords else ""))

    def _show_grips(self):
        """Ways to hold the chord. A click shows where it lies and lets it sound, a second one shows the whole chord again."""
        for w in self.cards:
            self.grips.removeWidget(w)
            w.hide()
            w.deleteLater()
        self.grip, self.cards, root = None, [], self.root.root()
        found = grips(self.studio.instrument, root, self.notes()) if self.kind.value() == CHORD else []
        for i, shape in enumerate(found[:GRIPS]):
            w = Grip(self.studio.instrument, shape, pitch_class(root))
            w.clicked.connect(self._pick)
            self.grips.addWidget(w, 0, i)
            self.cards.append(w)
        self.grips_card.setVisible(bool(found))

    def _pick(self, shape):
        self.grip = None if self.grip is shape else shape
        for w in self.cards:
            w.set_current(w.shape is self.grip)
        self._draw()
        if self.grip:
            self.studio.play(synth.strum(self.studio.instrument.pitch(*p) for p in shape.places))

    def _draw(self):
        notes, root = self.notes(), self.root.root()
        self.neck.show_marks(scale_marks(self.studio.instrument, root, notes, self.labels.value(), notes is not EVERY_NOTE,
                                         self.grip or self.found.get(self.shapes.value())))
        self.legend.setText(swatches(notes, root) if notes is not EVERY_NOTE else "")
        self.exercise = self._exercise()
        self.practise.setVisible(self.exercise is not None)

    def _shape_chosen(self, _):
        if self.grip:
            self._pick(self.grip)                             # takes it back
        self._draw()

    def _exercise(self):
        """What "Practise it" opens: the chosen shape; for the whole neck the lowest one. None: there is no exercise for what is shown."""
        if self.kind.value() != SCALE:
            return None
        by_position = {e.position: e for e in exercises.of_scale(self.notes().id) if e.position}
        chosen = self.found.get(self.shapes.value())
        shapes = [chosen] if chosen else sorted(self.found.values(), key=lambda s: s.frets)
        return next((by_position[s.name] for s in shapes if s.name in by_position), None)

    def _practise(self):
        from .main import PRACTICE_PAGE
        self.studio.window.show_page(PRACTICE_PAGE)
        self.studio.practise.emit(self.exercise.id, self.root.root())

    def _hear(self):
        g, notes, shape = self.studio.instrument, self.notes(), self.grip or self.found.get(self.shapes.value())
        if shape:
            pitches = sorted({g.pitch(*p) for p in shape.places})
        else:
            low = next(p for p in range(max(g.strings[0], 40), 128) if p % 12 == pitch_class(self.root.root()))
            pitches = [low + k for k in notes.steps] + ([low + 12] if self.kind.value() == SCALE else [])
        if self.kind.value() == CHORD:
            self.studio.play(synth.strum(pitches))
            return
        step = .27
        if self.kind.value() == INTERVAL:                        # one by one, then together
            self.studio.play(synth.mix([(i * step, synth.pluck(p, .9), .5) for i, p in enumerate(pitches)] + [(len(pitches) * step + .2, synth.strum(pitches), 1.0)],
                                       len(pitches) * step + 2.4))
            return
        self.studio.play(synth.mix([(i * step, synth.pluck(p, .9), .5) for i, p in enumerate(pitches)], len(pitches) * step + 1))

    # ---- notes chosen by hand
    def _clicked(self, string, fret):
        place = (string, fret)
        if place in self.neck.selected:
            self.neck.selected.discard(place)
        else:                                          # one note per string, as on the guitar
            self.neck.selected = {p for p in self.neck.selected if p[0] != string} | {place}
            self.studio.play(synth.pluck(self.studio.instrument.pitch(*place), 1.2) * .6)
        self.neck.update()
        self._show_picked()

    def _selected_pitches(self) -> list:
        return sorted(self.studio.instrument.pitch(*p) for p in self.neck.selected)

    def _clear(self):
        self.neck.selected = set()
        self.neck.update()
        self._show_picked()

    def _show_picked(self):
        pitches = self._selected_pitches()
        self.strum.setVisible(bool(pitches))
        self.clear.setVisible(bool(pitches))
        if not pitches:
            hint = tr("Click places on the neck, one on a string. Here you see which chord they make.")
            self.picked.setText(f"<span style='color:{C['muted']}; font-size:12px'>{hint}</span>")
            return
        text = " ".join(note_name(p) for p in pitches)
        if len({p % 12 for p in pitches}) == 2 and len(pitches) == 2:
            distance = (pitches[1] - pitches[0]) % 12
            name = next((tr(INTERVAL_NAMES[i]) for i, n in INTERVALS.items() if n.steps[1] == distance), "")
            text += f"<br><b>{name}</b>"
        chords = identify(pitches)
        if chords:
            text += "<br><b>" + "</b>, <b>".join(f"{r}{c.symbol}" for r, c in chords[:3]) + "</b>"
        elif len(pitches) > 2:
            text += "<br>" + tr("Not a chord from the library")
        self.picked.setText(text)

    # ---- listening
    def _toggle_listening(self):
        if self in self.studio.owners:
            self.studio.release(self)
        else:
            self.studio.listen(self)
        self._show_listening()

    def _show_listening(self):
        on = self in self.studio.owners
        self.listen_btn.setChecked(on)
        self.needle.setVisible(on)
        if on:
            self.live_text.setText(tr("Play single notes. A note that lies in several places is ringed with a dashed line in all of them: the sound alone "
                                      "does not tell which one you played."))
        else:
            self.live_text.setText(self.studio.error or tr("Shows every single note you play on the neck. The pedal must be connected by USB."))
            self.fade.stop()
            self.neck.show_sounding({})
            self.needle.show_heard(None)

    def _heard(self, h):
        if self not in self.studio.owners or not self.isVisible() or not h.midi:
            return
        self.needle.show_heard(h)
        places = self.studio.instrument.places(h.note)
        self.neck.show_sounding({p: 1.0 if len(places) == 1 else .55 for p in places})
        self.fade.start()

    def showEvent(self, e):
        show_system(self.system)
        self._changed()
        super().showEvent(e)

    def hideEvent(self, e):
        self.studio.release(self)
        super().hideEvent(e)
