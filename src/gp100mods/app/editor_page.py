"""The "Editor" tab: change the current patch on an OpenGP100 pedal while you play. Edits go to the pedal at once; they are
only stored in its memory when you press "Save to pedal" (or thrown away with "Discard changes")."""
from __future__ import annotations

from PySide6.QtCore import QThread, QTimer, Qt, Signal
from PySide6.QtWidgets import (QApplication, QComboBox, QDialog, QHBoxLayout, QLabel, QListWidget, QListWidgetItem, QMenu,
                               QMessageBox, QPushButton, QScrollArea, QSpinBox, QLineEdit, QVBoxLayout, QWidget)

from gp100mods.editor import model

from . import effect_icons
from .add_effect_dialog import AddEffectDialog
from .editor_widgets import AddTile, ChainStrip, Knob, KnobGrid, Tile
from .editor_worker import EditorWorker, real_connector
from .widgets import Card, label

SEND_INTERVAL_MS = 25          # knob changes are merged and sent at most this often
RETRY_MS = 1500                # while the pedal is not found, look again this often


class EditorPage(QWidget):
    _connect = Signal()
    _disconnect = Signal()
    _refresh = Signal()
    _setParams = Signal(object)
    _setEnabled = Signal(int, bool)
    _replace = Signal(int, int, int)
    _save = Signal()
    _recall = Signal(int)
    _insert = Signal(int, int, int)
    _remove = Signal(int)
    _move = Signal(int, int)
    _newPatch = Signal()
    _setExpression = Signal(object, bool)
    _setFields = Signal(str, int, int)

    def __init__(self, connector=real_connector):
        super().__init__()
        self.cat = model.catalog()
        self.patch = None
        self.position = 0
        self.modified = False
        self.connected_ok = False
        self.selected = 0
        self.names = []
        self.pending = {}
        self.knobs = {}                     # parameter index -> Knob (of the selected block)
        self.protocol = 0                   # what the pedal speaks (2 = chain + expression editing)
        self.trying = False                 # a connect attempt is running in the worker thread
        self.retry = True                   # keep looking for the pedal while this tab is shown
        self.pending_exp = None
        self.exp_knobs = ()

        # -- thread
        self.thread = QThread(self)
        self.worker = EditorWorker(connector)
        self.worker.moveToThread(self.thread)
        for sig, slot in ((self._connect, self.worker.connect_pedal), (self._disconnect, self.worker.disconnect_pedal),
                          (self._refresh, self.worker.refresh), (self._setParams, self.worker.set_params),
                          (self._setEnabled, self.worker.set_enabled), (self._replace, self.worker.replace_block),
                          (self._save, self.worker.save), (self._recall, self.worker.recall),
                          (self._insert, self.worker.insert_block), (self._remove, self.worker.remove_block),
                          (self._move, self.worker.move_block), (self._newPatch, self.worker.new_patch),
                          (self._setExpression, self.worker.set_expression), (self._setFields, self.worker.set_fields)):
            sig.connect(slot)
        w = self.worker
        w.connected.connect(self._on_connected)
        w.disconnected.connect(self._on_disconnected)
        w.searching.connect(self._on_searching)
        w.unavailable.connect(self._on_unavailable)
        w.patchLoaded.connect(self._on_patch)
        w.namesLoaded.connect(self._on_names)
        w.applied.connect(self._on_applied)
        w.failed.connect(lambda m: self._say(m, bad=True))
        w.saved.connect(lambda: self._say("Saved to the pedal."))
        self.thread.start()
        QApplication.instance().aboutToQuit.connect(self.shutdown)
        self.timer = QTimer(self)
        self.timer.setSingleShot(True)
        self.timer.setInterval(SEND_INTERVAL_MS)
        self.timer.timeout.connect(self._flush)
        self.retry_timer = QTimer(self)
        self.retry_timer.setInterval(RETRY_MS)
        self.retry_timer.timeout.connect(self._try_connect)

        # -- layout (mockup A)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.setSpacing(12)
        head = QHBoxLayout()
        self.title = label("Editor", role="h1", wrap=False)
        head.addWidget(self.title)
        head.addStretch(1)
        self.live = QLabel("")
        head.addWidget(self.live)
        self.connect_btn = QPushButton("Try now")
        self.connect_btn.clicked.connect(self._try_now)
        head.addWidget(self.connect_btn)
        outer.addLayout(head)
        self.message = label("", role="small")
        outer.addWidget(self.message)

        # preset name, level, tempo (firmware 0.3.6+)
        self.fields_row = QWidget()
        fr = QHBoxLayout(self.fields_row)
        fr.setContentsMargins(0, 0, 0, 0)
        fr.addWidget(QLabel("Preset name:"))
        self.name_edit = QLineEdit()
        self.name_edit.setMaxLength(11)
        self.name_edit.setFixedWidth(160)
        self.name_edit.setPlaceholderText("(no name)")
        self.name_edit.setToolTip("Up to 11 letters, digits and symbols")
        fr.addWidget(self.name_edit)
        fr.addSpacing(14)
        fr.addWidget(QLabel("Level:"))
        self.level_spin = QSpinBox()
        self.level_spin.setRange(0, 100)
        fr.addWidget(self.level_spin)
        fr.addSpacing(14)
        fr.addWidget(QLabel("Tempo:"))
        self.tempo_spin = QSpinBox()
        self.tempo_spin.setRange(40, 250)
        self.tempo_spin.setSuffix(" BPM")
        fr.addWidget(self.tempo_spin)
        fr.addStretch(1)
        self.fields_timer = QTimer(self)
        self.fields_timer.setSingleShot(True)
        self.fields_timer.setInterval(400)
        self.fields_timer.timeout.connect(self._send_fields)
        self.name_edit.textEdited.connect(lambda _: self.fields_timer.start())
        self.name_edit.editingFinished.connect(self._send_fields_now)
        self.level_spin.valueChanged.connect(lambda _: self.fields_timer.start())
        self.tempo_spin.valueChanged.connect(lambda _: self.fields_timer.start())
        self.fields_row.hide()
        outer.addWidget(self.fields_row)

        body = QHBoxLayout()
        body.setSpacing(16)
        presets = Card("Presets")
        self.preset_list = QListWidget()
        self.preset_list.setFixedWidth(190)
        self.preset_list.setStyleSheet("QListWidget::item { padding: 5px 6px; }")
        self.preset_list.itemClicked.connect(self._preset_clicked)
        presets.body.addWidget(self.preset_list)
        body.addWidget(presets)

        right = QVBoxLayout()
        right.setSpacing(12)
        self.chain = ChainStrip()
        self.chain.moveRequested.connect(self._move_block)
        chain_scroll = QScrollArea()
        chain_scroll.setWidgetResizable(True)
        chain_scroll.setFrameShape(QScrollArea.NoFrame)
        chain_scroll.setVerticalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        chain_scroll.setFixedHeight(Tile.H + 24)
        chain_scroll.setWidget(self.chain)
        right.addWidget(label("Signal chain: click an effect to edit it, its switch bypasses it, drag to reorder, "
                              "right-click for more.", role="small"))
        right.addWidget(chain_scroll)
        self.empty_btn = QPushButton("Start an empty OpenGP100 preset in this slot")
        self.empty_btn.setToolTip("Replaces the working copy of this slot (nothing is stored until you press Save to pedal)")
        self.empty_btn.clicked.connect(self._start_empty)
        self.empty_btn.hide()
        right.addWidget(self.empty_btn)
        self.panel = Card()
        top = QHBoxLayout()
        self.effect_title = label("", role="h2", wrap=False)
        top.addWidget(self.effect_title)
        top.addStretch(1)
        self.exp_btn = QPushButton("Expression pedal ▾")
        self.exp_btn.setToolTip("Let the expression pedal move one of this effect's knobs")
        self.exp_btn.clicked.connect(self._exp_menu)
        top.addWidget(self.exp_btn)
        top.addWidget(QLabel("Effect:"))
        self.effect_combo = QComboBox()
        self.effect_combo.setMinimumWidth(190)
        self.effect_combo.activated.connect(self._effect_chosen)
        top.addWidget(self.effect_combo)
        self.panel.body.addLayout(top)
        self.knob_grid = KnobGrid()
        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setFrameShape(QScrollArea.NoFrame)
        scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        scroll.setWidget(self.knob_grid)
        self.panel.body.addWidget(scroll, 1)
        self.exp_row = QWidget()
        er = QHBoxLayout(self.exp_row)
        er.setContentsMargins(0, 0, 0, 0)
        self.exp_text = label("", role="small")
        er.addWidget(self.exp_text, 1)
        self.exp_holder = QHBoxLayout()
        er.addLayout(self.exp_holder)
        self.exp_row.hide()
        self.panel.body.addWidget(self.exp_row)
        right.addWidget(self.panel, 1)
        body.addLayout(right, 1)
        outer.addLayout(body, 1)

        foot = QHBoxLayout()
        self.save_btn = QPushButton("Save to pedal")
        self.save_btn.setProperty("primary", True)
        self.save_btn.clicked.connect(self._save.emit)
        self.discard_btn = QPushButton("Discard changes")
        self.discard_btn.clicked.connect(lambda: self._recall.emit(self.position))
        self.refresh_btn = QPushButton("Refresh")
        self.refresh_btn.setToolTip("Read everything from the pedal again (use it after turning knobs on the pedal itself)")
        self.refresh_btn.clicked.connect(self._refresh.emit)
        foot.addWidget(self.save_btn)
        foot.addWidget(self.discard_btn)
        foot.addWidget(self.refresh_btn)
        foot.addStretch(1)
        self.state_label = QLabel("")
        foot.addWidget(self.state_label)
        outer.addLayout(foot)
        self._set_connected(False)

    # ---------------------------------------------------------------- connection
    def showEvent(self, e):
        super().showEvent(e)
        self.retry = True
        if not self.connected_ok:
            self._say("Looking for the pedal…")
            QTimer.singleShot(150, self._try_connect)       # let the window paint first
            self.retry_timer.start()

    def hideEvent(self, e):
        super().hideEvent(e)
        self.retry_timer.stop()
        self._disconnect.emit()              # always: a connect that is still running would otherwise keep the port after we hide
                                             # (the worker handles this after any running connect, in order)

    def _try_connect(self):
        if self.connected_ok or self.trying or not self.retry or not self.isVisible():
            return
        self.trying = True
        self._connect.emit()

    def _try_now(self):
        self.retry = True
        self._say("Looking for the pedal…")
        self.retry_timer.start()
        self._try_connect()

    def _on_searching(self, text):
        self.trying = False
        self._say(text or "Looking for the pedal…")

    def _on_unavailable(self, text):
        self.trying = False
        self.retry = False                   # a real problem: wait for "Try now"
        self.retry_timer.stop()
        self._say(text, bad=True)

    def shutdown(self):
        self.retry_timer.stop()
        if self.thread.isRunning():
            self._disconnect.emit()
            self.thread.quit()
            self.thread.wait(3000)

    def _set_connected(self, ok: bool):
        self.connected_ok = ok
        self.connect_btn.setVisible(not ok)
        for b in (self.save_btn, self.discard_btn, self.refresh_btn, self.preset_list, self.panel):
            b.setEnabled(ok)
        self.live.setText('<span style="color:#57c27d">● Live: changes play now</span>' if ok
                          else '<span style="color:#949ba4">● Not connected</span>')
        if not ok:
            self.state_label.setText("")

    def _on_connected(self, hello):
        self.trying = False
        if not self.isVisible():             # hidden while connecting: give the port back at once
            self._disconnect.emit()
            return
        self.protocol = hello["protocol"]
        self._set_connected(True)

        self._say("")

    def _on_disconnected(self, why):
        self.trying = False
        self._set_connected(False)
        self.pending.clear()
        if why:
            self._say(why, bad=True)
            self.retry = True                # lost the pedal (unplugged?): the timer looks for it again
            if self.isVisible():
                self.retry_timer.start()

    OLD_NOTE = ("This pedal runs OpenGP100 0.3.4: you can change knobs, but adding, moving and removing effects and the "
                "expression pedal need 0.3.5 or newer. Install the newest firmware on the Update pedal tab.")
    OLD_NOTE_2 = ("This pedal's firmware can edit knobs and effects, but renaming a preset and changing its level and tempo need "
                  "0.3.6 or newer. Install the newest firmware on the Update pedal tab.")

    def _say(self, text, bad=False):
        if not text and self.connected_ok and 0 < self.protocol < 3:
            text, bad = (self.OLD_NOTE if self.protocol < 2 else self.OLD_NOTE_2), True    # stays until the pedal is updated
        self.message.setText(text)
        self.message.setStyleSheet("color:#f0646a" if bad else "")

    # ---------------------------------------------------------------- data from the pedal
    def _on_names(self, names):
        self.names = names
        self._fill_presets()

    def _fill_presets(self):
        self.preset_list.blockSignals(True)
        self.preset_list.clear()
        for i, n in enumerate(self.names):
            name = (self.patch.name if self.patch and i == self.position else n) or "(empty)"
            item = QListWidgetItem(f"P{i + 1:02d}   {name}")
            item.setData(Qt.UserRole, i)
            self.preset_list.addItem(item)
        if 0 <= self.position < self.preset_list.count():
            self.preset_list.setCurrentRow(self.position)
        self.preset_list.blockSignals(False)

    def _on_patch(self, record, status):
        self.position, self.modified = status["position"], status["modified"]
        try:
            self.patch = model.parse_record(record, self.cat)
        except model.NotNative as e:
            self.patch = None
            self._say(f"{e} Pick another preset, or load an OpenGP100 preset into this slot first.", bad=True)
        except ValueError as e:
            self.patch = None
            self._say(f"Could not read this preset: {e}", bad=True)
        else:
            self._say("")
        self.pending.clear()
        if self.patch:
            self.selected = min(self.selected, max(0, len(self.patch.blocks) - 1))
        self._rebuild()
        self._update_state()
        if self.names:
            self._fill_presets()

    def _update_state(self):
        self.state_label.setText('<span style="color:#e0a93b">● Unsaved changes</span>' if self.modified
                                 else '<span style="color:#949ba4">Matches the pedal\'s saved preset</span>')
        self.save_btn.setEnabled(self.connected_ok and self.patch is not None and self.modified)
        self.discard_btn.setEnabled(self.connected_ok and self.modified)

    # ---------------------------------------------------------------- drawing the patch
    @property
    def can_chain(self) -> bool:
        return self.connected_ok and self.protocol >= 2

    def _rebuild(self):
        self.chain.clear()
        self.title.setText(f"Editor: {self.patch.name}" if self.patch else "Editor")
        self.empty_btn.setVisible(self.patch is None and self.connected_ok and self.protocol >= 2)
        self._show_fields()
        if self.patch is None:
            self._clear_knobs()
            self.effect_title.setText("")
            self.effect_combo.clear()
            self.panel.setEnabled(False)
            return
        self.panel.setEnabled(self.connected_ok)
        exp = self.patch.expression
        for i, b in enumerate(self.patch.blocks):
            family = self.cat.families[b.family] if b.family < len(self.cat.families) else "?"
            pic = effect_icons.pixmap(b.family, b.effect.index if b.effect else None, 2)
            tile = Tile(family, b.effect.name if b.effect else "Unknown", b.enabled, i == self.selected, pic, i,
                        exp=bool(exp and exp.block_id == b.id))
            tile.clicked.connect(lambda i=i: self._select(i))
            tile.toggled.connect(lambda on, b=b: self._toggle(b, on))
            tile.contextRequested.connect(lambda pos, i=i: self._tile_menu(i, pos))
            self.chain.add(tile)
        add = AddTile(self.can_chain and len(self.patch.blocks) < 8)
        add.clicked.connect(lambda: self._add_menu(len(self.patch.blocks), add.mapToGlobal(add.rect().bottomLeft())))
        self.chain.add(add, is_tile=False)
        self.chain.finish()
        self._show_block()

    def _show_fields(self):
        """Name / level / tempo boxes follow the pedal's copy (no signals: they only send what the user types)."""
        self.fields_row.setVisible(self.patch is not None)
        self.fields_row.setEnabled(self.connected_ok and self.protocol >= 3)
        if self.protocol and self.protocol < 3:
            self.name_edit.setToolTip("Renaming needs pedal firmware 0.3.6 or newer (Update pedal tab)")
        if self.patch is None:
            return
        for w, v in ((self.name_edit, self.patch.name), (self.level_spin, self.patch.level), (self.tempo_spin, self.patch.tempo)):
            w.blockSignals(True)
            if w is self.name_edit:
                if not w.hasFocus():
                    w.setText(v)
            else:
                w.setValue(v)
            w.blockSignals(False)

    def _send_fields_now(self):
        if self.fields_timer.isActive():
            self.fields_timer.stop()
            self._send_fields()

    def _send_fields(self):
        if not self.patch or self.protocol < 3:
            return
        name, level, tempo = self.name_edit.text().strip(), self.level_spin.value(), self.tempo_spin.value()
        if (name, level, tempo) == (self.patch.name, self.patch.level, self.patch.tempo):
            return
        self.patch.name, self.patch.level, self.patch.tempo = name, level, tempo
        self.modified = True
        self.title.setText(f"Editor: {name}")
        self._update_state()
        self._setFields.emit(name, level, tempo)

    def _clear_knobs(self):
        self.knobs = {}
        self.knob_grid.clear()
        while self.exp_holder.count():
            w = self.exp_holder.takeAt(0).widget()
            if w:
                w.hide()
                w.deleteLater()
        self.exp_row.hide()
        self.exp_knobs = ()

    def _show_block(self):
        self._clear_knobs()
        block = self.patch.blocks[self.selected] if self.patch and self.patch.blocks else None
        self.effect_combo.blockSignals(True)
        self.effect_combo.clear()
        if block is None:
            self.effect_title.setText("This preset has no effects yet: use the + button above")
            self.effect_combo.blockSignals(False)
            return
        fam = self.cat.families[block.family]
        self.effect_title.setText(block.effect.name if block.effect else "Unknown effect")
        effects = self.cat.effects(block.family)
        for e in effects:
            self.effect_combo.addItem(effect_icons.icon(block.family, e.index), e.name, e.index)
        if block.effect:
            self.effect_combo.setCurrentIndex(next(i for i, e in enumerate(effects) if e.index == block.effect.index))
        else:
            self.effect_combo.setCurrentIndex(-1)
            self.effect_combo.setPlaceholderText(f"Unknown {fam} effect")
        self.effect_combo.blockSignals(False)
        if block.effect is None:
            return
        exp = self.patch.expression
        for n, p in enumerate(block.effect.params):
            k = Knob(p.name, p.min, p.max, p.step, p.decimals, p.default)
            k.set_value(block.value(p))
            k.valueChanged.connect(lambda v, b=block, p=p: self._knob_changed(b, p, v))
            if self.can_chain:
                k.exp_state = bool(exp and exp.block_id == block.id and exp.parameter == p.index)
                k.expressionToggled.connect(lambda on, b=block, p=p: self._expression_toggled(b, p, on))
            self.knobs[p.index] = k
            self.knob_grid.add(k)
        if exp and exp.block_id == block.id:
            param = next((p for p in block.effect.params if p.index == exp.parameter), None)
            if param:
                self.exp_text.setText(f"Expression pedal moves {param.name} from the heel value to the toe value. "
                                      "A preset has one expression link: linking another knob moves it.")
                heel = Knob("Heel", param.min, param.max, param.step, param.decimals, param.min)
                toe = Knob("Toe", param.min, param.max, param.step, param.decimals, param.max)
                heel.set_value(exp.heel)
                toe.set_value(exp.toe)
                for kn in (heel, toe):
                    kn.valueChanged.connect(lambda _v, b=block, p=param: self._exp_range_changed(b, p))
                    self.exp_holder.addWidget(kn)
                self.exp_knobs = (heel, toe)
                self.exp_row.show()

    # ---------------------------------------------------------------- user actions
    def _select(self, i):
        if self.patch and i != self.selected:
            self.selected = i
            self._rebuild()

    def _knob_changed(self, block, param, value):
        block.values[param.slot] = value
        self.pending[(block.id, param.index)] = value       # newest value per knob wins
        self.modified = True
        self._update_state()
        if not self.timer.isActive():
            self.timer.start()

    def _flush(self):
        if self.pending_exp:
            link, self.pending_exp = self.pending_exp, None
            self._setExpression.emit(link, False)
        if self.pending:
            changes = [(b, i, v) for (b, i), v in self.pending.items()]
            self.pending.clear()
            self._setParams.emit(changes)

    def _on_applied(self, block_id, index, value):
        """The pedal clamps; show what it really applied, unless the user is already moving that knob again."""
        if (block_id, index) in self.pending or not self.patch:
            return
        block = self.patch.blocks[self.selected] if self.patch.blocks else None
        knob = self.knobs.get(index)
        if block and block.id == block_id and knob and abs(knob.value() - value) > 1e-6:
            knob.set_value(value)

    def _toggle(self, block, on):
        block.enabled = on
        self.modified = True
        self._update_state()
        self._setEnabled.emit(block.id, on)

    def _effect_chosen(self, row):
        block = self.patch.blocks[self.selected]
        algorithm = self.effect_combo.itemData(row)
        if block.effect and algorithm == block.effect.index:
            return
        self._replace.emit(self.selected, block.family, algorithm)

    def _confirm_discard(self) -> bool:
        if not self.modified:
            return True
        box = QMessageBox(QMessageBox.Question, "Unsaved changes",
                          "This preset has changes that are not saved on the pedal. Switching presets throws them away.",
                          QMessageBox.Discard | QMessageBox.Cancel, self)
        return box.exec() == QMessageBox.Discard

    def _preset_clicked(self, item):
        position = item.data(Qt.UserRole)
        if position == self.position:
            return
        if not self._confirm_discard():
            self.preset_list.setCurrentRow(self.position)
            return
        self.selected = 0
        self._recall.emit(position)

    # ---------------------------------------------------------------- chain editing
    def _need_chain(self) -> bool:
        if self.protocol < 2:
            self._say("This pedal's firmware (0.3.4) can only change knobs. Update it to 0.3.6 or newer on the Update pedal tab "
                      "to add, move and remove effects.", bad=True)
            return False
        return True

    def _add_menu(self, position, where=None):
        """Open the "Add effect" screen (group list + effect list) and insert the chosen effect at `position`."""
        if not self._need_chain():
            return
        dialog = AddEffectDialog(self.cat, self, f"It goes in position {position + 1} of {len(self.patch.blocks) + 1}.")
        if dialog.exec() == QDialog.Accepted and dialog.choice:
            self._insert_block(position, *dialog.choice)

    def _insert_block(self, position, family, algorithm):
        if not self._need_chain():
            return
        self.selected = position
        self._insert.emit(position, family, algorithm)

    def _tile_menu(self, i, pos):
        if not self.patch:
            return
        menu = QMenu(self)
        n = len(self.patch.blocks)
        menu.addAction("Move left", lambda: self._move_block(i, i - 1)).setEnabled(i > 0 and self.protocol >= 2)
        menu.addAction("Move right", lambda: self._move_block(i, i + 1)).setEnabled(i < n - 1 and self.protocol >= 2)
        menu.addSeparator()
        menu.addAction("Add effect before", lambda: self._add_menu(i, pos)).setEnabled(n < 8 and self.protocol >= 2)
        menu.addAction("Add effect after", lambda: self._add_menu(i + 1, pos)).setEnabled(n < 8 and self.protocol >= 2)
        menu.addSeparator()
        menu.addAction("Remove effect", lambda: self._remove_block(i)).setEnabled(self.protocol >= 2)
        menu.exec(pos)

    def _move_block(self, source, target):
        if self._need_chain() and self.patch and 0 <= target < len(self.patch.blocks):
            self._flush()
            self.selected = target if source == self.selected else self.selected
            self._move.emit(source, target)

    def _remove_block(self, i):
        if self._need_chain():
            self._flush()
            self.selected = max(0, min(self.selected, len(self.patch.blocks) - 2))
            self._remove.emit(i)

    def _start_empty(self):
        if self._need_chain():
            self.selected = 0
            self._newPatch.emit()

    def keyPressEvent(self, e):
        if e.key() == Qt.Key_Delete and self.patch and self.patch.blocks and self.protocol >= 2:
            self._remove_block(self.selected)
        else:
            super().keyPressEvent(e)

    # ---------------------------------------------------------------- expression pedal
    def _exp_menu(self):
        block = self.patch.blocks[self.selected] if self.patch and self.patch.blocks else None
        if block is None or block.effect is None or not self._need_chain():
            return
        exp = self.patch.expression
        menu = QMenu(self)
        menu.addAction("Pedal moves this knob:").setEnabled(False)
        for p in block.effect.params:
            act = menu.addAction(p.name)
            act.setCheckable(True)
            act.setChecked(bool(exp and exp.block_id == block.id and exp.parameter == p.index))
            act.triggered.connect(lambda checked, b=block, p=p: self._expression_toggled(b, p, checked))
        menu.addSeparator()
        menu.addAction("Remove the expression link", lambda: self._expression_toggled(block, block.effect.params[0], False)
                       ).setEnabled(exp is not None)
        menu.exec(self.exp_btn.mapToGlobal(self.exp_btn.rect().bottomLeft()))

    def _expression_toggled(self, block, param, on):
        if not self._need_chain():
            return
        self._flush()
        self._setExpression.emit((block.id, param.index, param.min, param.max) if on else None, True)

    def _exp_range_changed(self, block, param):
        heel, toe = self.exp_knobs
        self.patch.expression.heel, self.patch.expression.toe = heel.value(), toe.value()
        self.pending_exp = (block.id, param.index, heel.value(), toe.value())
        self.modified = True
        self._update_state()
        if not self.timer.isActive():
            self.timer.start()
