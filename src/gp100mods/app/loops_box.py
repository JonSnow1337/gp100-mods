"""Saved loops in the Looper window: the loop that is in the looper goes to this computer with one click, also while it plays. Below are the loops
in the pedal's storage: get them (and then make room there), send some, put one into the looper, delete."""
from __future__ import annotations

import time
from pathlib import Path

from PySide6.QtCore import Qt, QTimer, QUrl
from PySide6.QtGui import QDesktopServices
from PySide6.QtWidgets import QAbstractItemView, QFileDialog, QHBoxLayout, QListWidget, QListWidgetItem, QMessageBox, QProgressBar, QVBoxLayout, QWidget

from gp100mods import loops
from gp100mods.editor import loop_store
from gp100mods.editor.protocol import LOOP_IDLE, LOOP_OVERDUB, LOOP_RECORD
from gp100mods.i18n import tr, trn

from .last_minutes import recordings_folder
from .learn_widgets import button
from .widgets import app_settings, label

LOOK_MS = 1500                     # a loop saved by hand on the pedal shows up so soon
FOLDER = "loops/dir"


def folder() -> Path:
    return Path(app_settings().value(FOLDER, "", str) or recordings_folder())


def seconds(frames: int) -> str:
    return tr("{seconds} s", seconds=f"{frames / loops.RATE:.1f}")


class LoopsBox(QWidget):
    def __init__(self, page, say):
        super().__init__()
        self.page, self.say = page, say
        self.entries, self.room_left, self.busy, self.looper = [], None, "", None
        lay = QVBoxLayout(self)
        lay.setContentsMargins(0, 0, 0, 0)
        lay.setSpacing(8)
        row = QHBoxLayout()
        row.setSpacing(8)
        self.get_current = button(tr("Save on this computer"), self._get_current, primary=True,
                                  tip=tr("Saves the loop that is in the looper now as a WAV file on this computer. It may play meanwhile"))
        self.keep_current = button(tr("Save on the pedal"), lambda: self._start("save"),
                                   tip=tr("Stores the loop in the pedal, as SAVE on its Looper screen does. The pedal is silent for some seconds"))
        row.addWidget(self.get_current, 1)
        row.addWidget(self.keep_current, 1)
        lay.addLayout(row)
        self.room = label("", role="small", wrap=False)
        row = QHBoxLayout()
        row.addWidget(label(tr("Saved on the pedal"), role="h2", wrap=False), 1)
        row.addWidget(self.room)
        lay.addLayout(row)
        self.list = QListWidget()
        self.list.setSelectionMode(QAbstractItemView.ExtendedSelection)
        self.list.setFixedHeight(150)
        self.list.itemSelectionChanged.connect(self.refresh)
        lay.addWidget(self.list)
        self.empty = label(tr("No saved loops. On the pedal: SAVE on the Looper screen."), role="small")
        lay.addWidget(self.empty)
        row = QHBoxLayout()
        row.setSpacing(8)
        self.get = button("", self._get, tip=tr("Saves the chosen loops, or all of them, as WAV files on this computer"))
        self.send = button(tr("Send…"), self._send, tip=tr("Stores WAV files from this computer on the pedal"))
        self.load = button(tr("Put into the looper"), self._load, tip=tr("In place of the loop that is there now"))
        self.delete = button(tr("Delete"), self._delete)
        for b in (self.get, self.send, self.load, self.delete):
            row.addWidget(b, 1)
        lay.addLayout(row)
        row = QHBoxLayout()
        self.where = button("", self._open_folder, link=True, tip=tr("Opens the folder for loops"))
        self.change = button(tr("Change folder…"), self._change_folder, link=True)
        row.addWidget(self.where)
        row.addStretch(1)
        row.addWidget(self.change)
        lay.addLayout(row)
        self.progress = QWidget()
        row = QHBoxLayout(self.progress)
        row.setContentsMargins(0, 0, 0, 0)
        self.stage, self.bar = label("", role="small", wrap=False), QProgressBar()
        self.bar.setTextVisible(False)
        self.cancel = button(tr("Cancel"), self._cancel)
        row.addWidget(self.stage)
        row.addWidget(self.bar, 1)
        row.addWidget(self.cancel)
        self.progress.hide()
        lay.addWidget(self.progress)
        for b in (self.get_current, self.keep_current, self.get, self.send, self.load, self.delete, self.cancel, self.where, self.change):
            b.setAutoDefault(False)
        w = page.worker
        self._signals = ((w.loopsLoaded, self._loaded), (w.loopsStage, self._stage), (w.loopsDone, self._done), (w.disconnected, self._lost),
                         (w.connected, self._look))
        for signal, slot in self._signals:
            signal.connect(slot)
        self.timer = QTimer(self)
        self.timer.setInterval(LOOK_MS)
        self.timer.timeout.connect(self._look)
        self.timer.start()
        self._show_folder()
        self._look()
        self.refresh()

    def close_box(self):
        self.timer.stop()
        if self.busy:
            self._cancel()
        for signal, slot in self._signals:
            try:
                signal.disconnect(slot)
            except (RuntimeError, TypeError):
                pass

    # ---- what can be done now
    def show_looper(self, state):
        """Client.looper(), None = no connection."""
        if state != self.looper:
            self.looper = state
            self.refresh()

    def chosen(self) -> list:
        return [i.data(Qt.UserRole) for i in self.list.selectedItems()]

    def refresh(self):
        here = self.page.connected_ok and not self.busy
        kind = self.looper["state"] if self.looper else LOOP_IDLE
        done = kind not in (LOOP_IDLE, LOOP_RECORD, LOOP_OVERDUB)
        chosen = self.chosen()
        self.get_current.setEnabled(here and done)
        stored = done and self.looper["stored"]
        self.keep_current.setEnabled(here and done and not stored)
        self.keep_current.setText(tr("Saved on the pedal") if stored else tr("Save on the pedal"))
        self.get.setText(tr("Get chosen") if chosen else tr("Get all"))
        self.get.setEnabled(here and bool(self.entries))
        self.send.setEnabled(here)
        self.load.setEnabled(here and len(chosen) == 1 and chosen[0].info.usable)
        self.delete.setEnabled(here and bool(chosen))
        self.list.setVisible(bool(self.entries))
        self.empty.setVisible(not self.entries)
        self.progress.setVisible(bool(self.busy))

    def _show_folder(self):
        self.where.setText(str(folder()))

    def _open_folder(self):
        folder().mkdir(parents=True, exist_ok=True)
        QDesktopServices.openUrl(QUrl.fromLocalFile(str(folder())))

    def _change_folder(self):
        path = QFileDialog.getExistingDirectory(self, tr("Folder for loops"), str(folder()))
        if path:
            app_settings().setValue(FOLDER, path)
            self._show_folder()

    # ---- jobs
    def _start(self, kind, *what):
        if self.busy or not self.page.connected_ok:
            return
        self.busy = kind
        self.say("")
        self._stage("", 0, 0)
        self.refresh()
        self.page._loops.emit(kind, what)

    def _look(self, *_):
        if not self.busy and self.page.connected_ok:
            self.page._loops.emit("look", ())

    def _cancel(self):
        self.page.worker.cancel_loops = True

    def _get_current(self):
        self._start("current", str(folder()), time.strftime(tr("Loop") + " %Y-%m-%d %H.%M"))

    def _get(self):
        self._start("get", str(folder()), self.chosen() or list(self.entries))

    def _send(self):
        s = app_settings()
        paths, _ = QFileDialog.getOpenFileNames(self, tr("Send loops to the pedal"), s.value("loops/send_dir", "", str) or str(folder()), tr("Sound files") + " (*.wav *.WAV)")
        if paths:
            s.setValue("loops/send_dir", str(Path(paths[0]).parent))
            self._start("send", paths)

    def _load(self):
        chosen = self.chosen()
        if len(chosen) != 1:
            return
        if self.looper and self.looper["length"] and not self._sure(
                tr("Replace the loop in the looper?"), tr("The loop that is there now is gone then, unless you saved it."), tr("Replace")):
            return
        self._start("load", chosen[0].id)

    def _delete(self):
        chosen = self.chosen()
        if chosen and self._sure(trn(len(chosen), "Delete {n} loop from the pedal?", "Delete {n} loops from the pedal?"),
                                 tr("They cannot be brought back."), tr("Delete")):
            self._start("delete", [e.id for e in chosen])

    def _sure(self, question, about, yes) -> bool:
        box = QMessageBox(QMessageBox.Question, tr("Looper"), question, QMessageBox.NoButton, self)
        box.setInformativeText(about)
        do = box.addButton(yes, QMessageBox.DestructiveRole)
        box.setDefaultButton(box.addButton(tr("Keep"), QMessageBox.RejectRole))
        box.exec()
        return box.clickedButton() is do

    # ---- from the worker
    def _stage(self, text, done, total):
        self.stage.setText(text)
        self.bar.setRange(0, total)
        self.bar.setValue(done)

    def _loaded(self, state, entries):
        kept = {e.id for e in self.chosen()}
        self.entries = [e for e in reversed(entries) if e.type == loop_store.TYPE_LOOP]
        self.list.clear()
        for e in self.entries:
            place = tr("before the effects") if e.info.position == loops.BEFORE else tr("after the effects")
            parts = [e.name, seconds(e.info.frames), place] + ([tr("{bpm} BPM", bpm=e.info.tempo)] if e.info.tempo else [])
            item = QListWidgetItem("   ·   ".join(parts))
            item.setData(Qt.UserRole, e)
            self.list.addItem(item)
            item.setSelected(e.id in kept)
        self.room.setText(tr("Room for {stereo} s, or {mono} s recorded before the effects", stereo=loop_store.room(state, 2) // loops.RATE,
                             mono=loop_store.room(state, 1) // loops.RATE))
        self.refresh()

    def _done(self, kind, result):
        """result: {"problem": "" or a text, "files": paths, "ids": ids of the loops that are in them}"""
        self.busy = ""
        self.refresh()
        problem, files, ids = result["problem"], result["files"], result["ids"]
        if kind in ("current", "get") and files:
            said = tr("Saved: {file}", file=Path(files[0]).name) if len(files) == 1 else trn(len(files), "{n} loop saved.", "{n} loops saved.")
            self.say(f"{said} {problem}".strip())
        else:
            self.say(problem or {"save": tr("Saved on the pedal."), "send": tr("The pedal has it now."), "load": tr("It is in the looper now: press Play."),
                                 "delete": tr("Deleted.")}.get(kind, ""))
        if kind == "get" and ids and self._sure(
                trn(len(ids), "{n} loop is on this computer now. Delete it from the pedal?", "{n} loops are on this computer now. Delete them from the pedal?"),
                tr("That makes room for new ones."), tr("Delete from the pedal")):
            self._start("delete", ids)
        else:
            self._look()

    def _lost(self, _why=""):
        self.busy, self.entries = "", []
        self.list.clear()
        self.room.setText("")
        self.refresh()
