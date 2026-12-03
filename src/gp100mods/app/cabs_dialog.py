"""Cab IRs: the user's own cabinet impulse responses (.wav files) stored in the pedal's 20 user cab slots."""
from __future__ import annotations

from pathlib import Path

from PySide6.QtCore import Qt
from PySide6.QtWidgets import (QDialog, QFileDialog, QHBoxLayout, QInputDialog, QLabel, QListWidget, QListWidgetItem,
                               QMessageBox, QProgressBar, QPushButton, QVBoxLayout)

from gp100mods.cab.convert import cab_name_from_file

SLOTS = 20


class CabsDialog(QDialog):
    """Lists the pedal's user cab slots; Upload converts a .wav here (no extra tools) and sends it to the chosen slot."""

    def __init__(self, page, parent=None):
        super().__init__(parent or page)
        self.page = page
        self.setWindowTitle("Cab IRs")
        self.setMinimumWidth(480)
        lay = QVBoxLayout(self)
        intro = QLabel("Load your own cabinet impulse responses (.wav) onto the pedal, then pick them by name in a Cabinet effect "
                       "(they are User 01 to User 20 on the pedal's own list).\nAny sample rate works; only the first 23 ms are used.")
        intro.setWordWrap(True)
        lay.addWidget(intro)
        self.list = QListWidget()
        self.list.setMinimumHeight(400)           # all twenty slots visible
        self.list.itemDoubleClicked.connect(lambda _i: self._add())
        lay.addWidget(self.list)
        self.status = QLabel("")
        self.status.setWordWrap(True)
        lay.addWidget(self.status)
        self.bar = QProgressBar()
        self.bar.setTextVisible(False)
        self.bar.hide()
        lay.addWidget(self.bar)
        row = QHBoxLayout()
        self.add_btn = QPushButton("Upload .wav file…")
        self.add_btn.setProperty("primary", True)
        self.add_btn.clicked.connect(self._add)
        self.rename_btn = QPushButton("Rename")
        self.rename_btn.clicked.connect(self._rename)
        close = QPushButton("Close")
        close.clicked.connect(self.accept)
        row.addWidget(self.add_btn)
        row.addWidget(self.rename_btn)
        row.addStretch(1)
        row.addWidget(close)
        lay.addLayout(row)
        self.slots = [None] * SLOTS
        self.busy = False
        self.had_error = False
        self._fill()
        w = page.worker
        w.cabsLoaded.connect(self._loaded)
        w.captureStage.connect(self._stage)
        w.captureFinished.connect(self._finished)
        w.failed.connect(self._failed)
        self.finished.connect(self._disconnect_signals)
        self.status.setText("Reading the pedal...")
        page._loadCabs.emit()

    def _disconnect_signals(self, _result=0):
        w = self.page.worker
        for sig, slot in ((w.cabsLoaded, self._loaded), (w.captureStage, self._stage),
                          (w.captureFinished, self._finished), (w.failed, self._failed)):
            try:
                sig.disconnect(slot)
            except (RuntimeError, TypeError):
                pass

    def _fill(self):
        row = self.list.currentRow()
        self.list.clear()
        for i, info in enumerate(self.slots):
            item = QListWidgetItem(f"{i + 1:2d}    {info['name']}" if info else f"{i + 1:2d}    (empty)")
            if not info:
                item.setForeground(Qt.gray)
            self.list.addItem(item)
        if 0 <= row < SLOTS:
            self.list.setCurrentRow(row)
        self._enable()

    def _enable(self):
        has = self.list.currentRow() >= 0
        self.add_btn.setEnabled(not self.busy)
        self.rename_btn.setEnabled(not self.busy and has and self.slots[self.list.currentRow()] is not None)
        self.list.setEnabled(not self.busy)

    def _loaded(self, slots):
        self.slots = list(slots)
        self._fill()
        if not self.busy:
            self.status.setText("")

    def _stage(self, text, sent, total):
        self.busy = True
        self.status.setText(text)
        self.bar.show()
        self.bar.setRange(0, total if total else 0)       # 0, 0 = busy bar
        if total:
            self.bar.setValue(sent)
        self._enable()

    def _finished(self):
        self.busy = False
        self.bar.hide()
        if not self.had_error:
            self.status.setText("Done.")
        self._enable()

    def _failed(self, text):
        self.had_error = True
        self.busy = False
        self.bar.hide()
        self.status.setText(text)
        self.status.setStyleSheet("color:#ff6b6b")
        self._enable()

    def _start(self):
        self.status.setStyleSheet("")
        self.had_error = False
        self.busy = True
        self._enable()

    def _ask_name(self, title, text):
        name, ok = QInputDialog.getText(self, title, "Name shown on the pedal and in the app (up to 16 letters):", text=text)
        return cab_name_from_file(name) if ok else None

    def _add(self):
        if self.busy:
            return
        path, _ = QFileDialog.getOpenFileName(self, "Choose an impulse response", "", "WAV files (*.wav);;All files (*)")
        if not path:
            return
        row = self.list.currentRow()
        if row < 0:
            row = next((i for i, s in enumerate(self.slots) if s is None), 0)
        name = self._ask_name("Cab name", cab_name_from_file(Path(path).stem))
        if name is None:
            return
        if self.slots[row] is not None:
            ask = QMessageBox(QMessageBox.Question, "Replace cab IR",
                              f"Slot {row + 1} holds “{self.slots[row]['name']}”. Replace it?",
                              QMessageBox.Yes | QMessageBox.Cancel, self)
            if ask.exec() != QMessageBox.Yes:
                return
        self._start()
        self.page._addCab.emit(row, path, name)

    def _rename(self):
        row = self.list.currentRow()
        if row < 0 or self.slots[row] is None or self.busy:
            return
        name = self._ask_name("Rename cab", self.slots[row]["name"])
        if not name:
            return
        self._start()
        self.status.setText("Renaming...")
        self.page._renameCab.emit(row, name)
