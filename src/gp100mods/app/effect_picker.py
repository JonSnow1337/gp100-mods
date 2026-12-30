"""The short way to another effect: a small list under the effect's name, with the same rows as the big window (add_effect_dialog.py). It has the
effect's own group; typing looks through all of them. One click changes the effect; "All effects" goes on to the big window."""
from __future__ import annotations

from PySide6.QtCore import QPoint, Qt, Signal
from PySide6.QtWidgets import QHBoxLayout, QVBoxLayout

from gp100mods.i18n import language, tr

from .effect_list import PLACE, EffectList
from .pieces import quiet
from .search_field import SearchField
from .widgets import Floating, app_settings, label

WIDTH, HEIGHT, LEAST = 400, 440, 240


class EffectPicker(Floating):
    chosen = Signal(int, int)                                  # family, algorithm
    all_wanted = Signal()

    def __init__(self, catalog, chain, current, parent):
        """`chain`: the other effects of the preset: with them it is known what still fits."""
        super().__init__(parent)
        self.setAttribute(Qt.WA_DeleteOnClose)
        self.cat, self.chain, self.current = catalog, list(chain), current
        self.used = catalog.chain_cost(self.chain)
        self.free = catalog.cpu_budget - self.used
        self.favorites = {tuple(map(int, k.split(":"))) for k in str(app_settings().value("effects/favorites", "")).split() if k.count(":") == 1}
        column = QVBoxLayout(self)
        column.setContentsMargins(10, 10, 10, 8)
        column.setSpacing(8)
        self.effects = EffectList()
        self.search = SearchField(tr("Search all effects"), "", self, self.effects)
        self.search.setMinimumHeight(24)
        self.search.textChanged.connect(self.fill)
        self.search.entered.connect(self._take)
        column.addWidget(self.search)
        column.addWidget(self.effects, 1)
        self.effects.itemClicked.connect(lambda _: self._take())
        self.effects.typed.connect(lambda text: (self.search.setFocus(), self.search.insert(text)))
        self.effects.starred.connect(lambda place: self._star(tuple(place)))
        row = QHBoxLayout()
        row.setContentsMargins(6, 0, 0, 0)
        self.count = label("", role="small", wrap=False)
        row.addWidget(self.count, 1)
        self.all_btn = quiet(tr("All effects") + "…", self._all, tr("The big window: every group, genres, and the story of each effect"))
        row.addWidget(self.all_btn)
        column.addLayout(row)
        self.fill()

    def _there(self, e) -> bool:
        """In the pedal, once, and no empty place for a cabinet of one's own."""
        return e == self.current or not (self.cat.missing(e) or self.cat.is_twin(e) or e.name.startswith("User ") and self.cat.label(e) == e.name)

    def fill(self, _=None):
        query = self.search.text().strip()
        if query:
            every = list({(e.family, e.index): e for _, members in self.cat.shelves() for e in members if self._there(e)}.values())
            shown = [hit.key for hit in self.cat.search(every, query).hits]
        else:
            shown = [e for e in next((m for t, m in self.cat.shelves() if self.current and t == self.cat.group(self.current)), ()) if self._there(e)]
            shown.sort(key=self.cat.popularity)
        need = {(e.family, e.index): self.cat.chain_cost([*self.chain, e]) - self.used for e in shown}
        fits = lambda e: need[e.family, e.index] <= self.free                                             # noqa: E731
        self.effects.clear()
        heavy = False
        for e in sorted(shown, key=lambda e: not fits(e)):                                                # what does not fit stands at the end
            if not fits(e) and not heavy:
                heavy = True
                self.effects.heading(tr("Does not fit: {free} % is free", free=max(0, self.cat.percent(self.free))))
            place = e.family, e.index
            sound = self.cat.story(e).get("sound")
            item = self.effects.entry(self.cat.label(e), place, sound[language()] if sound else e.gear or "", self.cat.percent(need[place]), fits(e), place in self.favorites,
                                      e == self.current)
            if e == self.current and not query or query and self.effects.currentItem() is None:           # Enter takes the best hit
                self.effects.setCurrentItem(item)
        self.count.setText(tr("Nothing found") if not shown else tr("{n} found", n=len(shown)) if query else f"{self.cat.group(self.current)}  ·  {len(shown)}"
                           if self.current else "")
        if self.effects.currentItem() is not None:
            self.effects.scrollToItem(self.effects.currentItem())

    def _star(self, place):
        self.favorites ^= {place}
        app_settings().setValue("effects/favorites", " ".join(f"{f}:{i}" for f, i in sorted(self.favorites)))
        self.fill()

    def _take(self):
        item = self.effects.currentItem()
        if item is not None and item.data(PLACE) is not None:
            place = item.data(PLACE)
            self.close()
            self.chosen.emit(*place)

    def _all(self):
        self.close()
        self.all_wanted.emit()

    def open_under(self, widget):
        """Below the name, as high as the window has room; it never grows out of the window."""
        window = widget.window()
        at, room = widget.mapTo(window, QPoint(0, widget.height() + 4)), window.height() - 12
        height = max(LEAST, min(HEIGHT, room - at.y()))
        y = min(at.y(), room - height)
        self.setFixedSize(WIDTH, height)
        self.move(window.mapToGlobal(QPoint(max(4, min(at.x(), window.width() - WIDTH - 8)), max(4, y))))
        self.show()
        if self.effects.currentItem() is not None:
            self.effects.scrollToItem(self.effects.currentItem(), EffectList.PositionAtCenter)
        self.search.setFocus()
