"""The "Update pedal" tab: install over USB, back up and restore user data, go back to Valeton's firmware.

Everything that touches the pedal is done by OpenGP100's updater (see gp100mods/pedal)."""
from __future__ import annotations

import re
from datetime import datetime
from pathlib import Path

import threading

from PySide6.QtCore import QSettings, QThreadPool, QTimer, Qt, Signal
from PySide6.QtWidgets import (QCheckBox, QFileDialog, QHBoxLayout, QLineEdit, QMessageBox, QPlainTextEdit, QProgressBar,
                               QPushButton, QScrollArea, QVBoxLayout, QWidget)

from gp100mods import pedal

from .widgets import Card, label
from .workers import Job

PACKETS = re.compile(r"^(.*): (\d+)/(\d+) packets$")
BACKUP_FILTER = "OpenGP100 user-data backup (*.ogpbackup)"
MANUAL_RECOVERY = ("Unplug the power adapter (keep USB connected), then hold BOTH footswitches and the PARA knob while you "
                   "plug the power back in.")
# Errors from the updater that need to be told what to do about them in this app: (text in the error, what to do)
HINTS = (
    ("No backup response", "OpenGP100 0.3.2 and older cannot do this. For an update: put the pedal in recovery mode by hand. "
                           + MANUAL_RECOVERY + " Then install again."),
    ("could not export its device record", "Put the pedal in recovery mode by hand. " + MANUAL_RECOVERY
     + " Then install again."),
)


def explain(message: str) -> str:
    for text, hint in HINTS:
        if text in message:
            return f"{message}\n\n{hint}"
    return message


class UpdatePage(QWidget):
    busyChanged = Signal(bool)
    _polled = Signal(object)

    def __init__(self, settings: QSettings, get_parts, official_file):
        """official_file() -> path of the app's verified copy of the official V2.1 file."""
        super().__init__()
        self.settings, self.get_parts, self.official_file = settings, get_parts, official_file
        self.busy = False
        self.state, self.state_text = pedal.NONE, ""
        self._job_id = 0

        outer = QHBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.setSpacing(20)
        left = QWidget()
        lv = QVBoxLayout(left)
        lv.setContentsMargins(0, 0, 8, 0)
        lv.setSpacing(14)
        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setWidget(left)
        scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarAlwaysOff)
        outer.addWidget(scroll, 1)

        lv.addWidget(label("Update pedal", role="h1"))
        lv.addWidget(label("Install OpenGP100 over USB, back up your presets, or go back to Valeton's firmware. Close the "
                           "official GP-100 app and other MIDI software first.", muted=True))

        c = Card("Pedal")
        self.status = label("Looking for the pedal…", role="h2")
        c.body.addWidget(self.status)
        self.status_note = label("", role="small")
        c.body.addWidget(self.status_note)
        lv.addWidget(c)

        c = Card("Install OpenGP100")
        c.body.addWidget(label("Pick a file made on the OpenGP100 tab (version 0.3.3 or newer). Presets and settings on the "
                               "pedal are kept.", role="small"))
        row = QWidget()
        rl = QHBoxLayout(row)
        rl.setContentsMargins(0, 0, 0, 0)
        self.package = QLineEdit()
        self.package.setPlaceholderText("Firmware file (.bin)")
        self.package.textChanged.connect(self._update_buttons)
        self.browse_btn = QPushButton("Choose file…")
        self.browse_btn.clicked.connect(self.pick_package)
        rl.addWidget(self.package, 1)
        rl.addWidget(self.browse_btn)
        c.body.addWidget(row)
        self.erase = QCheckBox("Erase all user data after updating")
        c.body.addWidget(self.erase)
        c.body.addWidget(label("Running OpenGP100 0.3.2 or older? Put the pedal in recovery mode by hand first (see below).",
                               role="small"))
        self.install_btn = QPushButton("Install on pedal")
        self.install_btn.setProperty("primary", True)
        self.install_btn.clicked.connect(self.install)
        c.body.addWidget(self.install_btn)
        lv.addWidget(c)

        c = Card("Back up and restore")
        c.body.addWidget(label("Saved presets and their order, settings, genre names, user cabinets and amps, and the "
                               "expression calibration. Needs OpenGP100 0.3.3 or newer running on the pedal; save your preset "
                               "edits first.", role="small"))
        row = QWidget()
        rl = QHBoxLayout(row)
        rl.setContentsMargins(0, 0, 0, 0)
        self.backup_btn = QPushButton("Back up user data…")
        self.backup_btn.clicked.connect(self.backup)
        self.restore_btn = QPushButton("Restore user data…")
        self.restore_btn.clicked.connect(self.restore)
        rl.addWidget(self.backup_btn)
        rl.addWidget(self.restore_btn)
        rl.addStretch(1)
        c.body.addWidget(row)
        lv.addWidget(c)

        c = Card("Go back to Valeton firmware")
        c.body.addWidget(label("Installs the original V2.1 with its factory presets. ALL user data on the pedal is wiped; back "
                               "it up first. Needs OpenGP100 0.3.3 or newer running on the pedal.", role="small"))
        self.valeton_btn = QPushButton("Restore Valeton firmware…")
        self.valeton_btn.clicked.connect(self.restore_valeton)
        c.body.addWidget(self.valeton_btn, 0, Qt.AlignLeft)
        lv.addWidget(c)

        c = Card("If something goes wrong")
        c.body.addWidget(label("Keep the pedal powered and run the same action again; an interrupted transfer starts over. "
                               + MANUAL_RECOVERY + " Recovery mode accepts a new firmware file, from this tab or from the "
                               "official GP-100 app.", role="small"))
        lv.addWidget(c)
        lv.addStretch(1)

        right = QWidget()
        right.setFixedWidth(380)
        rv = QVBoxLayout(right)
        rv.setContentsMargins(0, 0, 0, 0)
        card = Card("Progress")
        self.step = label("Nothing running.", role="small")
        card.body.addWidget(self.step)
        self.progress = QProgressBar()
        self.progress.setRange(0, 100)
        self.progress.setTextVisible(False)
        card.body.addWidget(self.progress)
        self.log = QPlainTextEdit()
        self.log.setReadOnly(True)
        card.body.addWidget(self.log, 1)
        rv.addWidget(card, 1)
        outer.addWidget(right, 0)

        self._polling = False
        self._polled.connect(self._show_poll)
        self.timer = QTimer(self, interval=1500)
        self.timer.timeout.connect(self.poll)
        self._update_buttons()

    # ---- which pedal is connected (only while this tab is visible and idle)
    def showEvent(self, e):
        super().showEvent(e)
        last = self.settings.value("last_package", "")
        if not self.package.text() and last and Path(last).is_file():
            self.package.setText(last)
        self.poll()
        self.timer.start()

    def hideEvent(self, e):
        super().hideEvent(e)
        self.timer.stop()

    def poll(self):
        """Ask which pedal is connected, in a background thread (the question can take a second and must not freeze the window)."""
        if self.busy or self._polling:
            return
        self._polling = True

        def ask():
            try:
                result = pedal.status()
            except Exception as e:                            # noqa: BLE001 - e.g. the MIDI library is missing
                result = (pedal.OTHER, f"USB updating is not available: {e}")
            self._polled.emit(result)
        threading.Thread(target=ask, daemon=True).start()

    def _show_poll(self, result):
        self._polling = False
        if self.busy or not self.isVisible():
            return
        self.state, self.state_text = result
        self.status.setText(self.state_text)
        self.status_note.setText({
            pedal.OPENGP100: "Everything on this tab is available.",
            pedal.OPENGP100_OLD: "To install: put the pedal in recovery mode by hand. " + MANUAL_RECOVERY + " This card then "
                                 "shows recovery mode and Install on pedal becomes available. Backup, restore and going back to "
                                 "Valeton need 0.3.3 or newer on the pedal.",
            pedal.OPENGP100_NO_RECOVERY: "Back up and restore work. Install the newest firmware once with the pedal in recovery "
                                         "mode; after that the app can do it by itself. " + MANUAL_RECOVERY,
            pedal.STOCK: "You can install OpenGP100. Export your presets with the official GP-100 app first.",
            pedal.RECOVERY: "You can install OpenGP100. If the pedal stays in recovery after a power cycle, install a firmware to "
                            "leave it.",
        }.get(self.state, ""))
        self._update_buttons()

    def refresh(self):
        """The official file was added or changed."""
        self._update_buttons()

    def _update_buttons(self, *_):
        idle = not self.busy
        for w in (self.package, self.browse_btn, self.erase):
            w.setEnabled(idle)
        self.install_btn.setEnabled(idle and bool(self.package.text().strip())
                                    and self.state in (pedal.OPENGP100, pedal.STOCK, pedal.RECOVERY))
        user_data = idle and self.state in (pedal.OPENGP100, pedal.OPENGP100_NO_RECOVERY)
        self.backup_btn.setEnabled(user_data)
        self.restore_btn.setEnabled(user_data)
        # going back to Valeton needs the pedal's record and USB recovery
        self.valeton_btn.setEnabled(idle and self.state == pedal.OPENGP100 and self.get_parts() is not None)

    # ---- actions
    def _dir(self, key):
        return Path(self.settings.value(key, str(Path.home())))

    def set_package(self, path):
        self.package.setText(str(path))

    def pick_package(self):
        start = self.package.text().strip() or self.settings.value("out_dir", str(Path.home()))
        p, _ = QFileDialog.getOpenFileName(self, "OpenGP100 firmware file", start, "Firmware (*.bin);;All files (*)")
        if p:
            self.set_package(p)

    def _ask(self, title, text, default_yes=False) -> bool:
        buttons = QMessageBox.Yes | QMessageBox.No
        return QMessageBox.question(self, title, text, buttons,
                                    QMessageBox.Yes if default_yes else QMessageBox.No) == QMessageBox.Yes

    def install(self):
        u = pedal.updater()
        path = Path(self.package.text().strip()).expanduser()
        try:
            u.load_update(path)                           # refuse a wrong file before anything touches the pedal
        except (OSError, ValueError) as e:
            QMessageBox.warning(self, "This file cannot be installed", str(e))
            return
        erase = self.erase.isChecked()
        if not self._ask("Install on pedal", f"Install {path.name} on the pedal?\n\nKeep the power and USB connected until "
                         "it is done.", True):
            return
        if erase and not self._ask("Erase user data", "Delete all user presets, settings and expression calibration after "
                                   "the update?"):
            return

        self.run("Installing", lambda log: pedal.install(path, log, erase), "The new firmware is installed and running.")

    def backup(self):
        name = f"OpenGP100-{datetime.now():%Y-%m-%d}.ogpbackup"
        p, _ = QFileDialog.getSaveFileName(self, "Back up user data", str(self._dir("backup_dir") / name), BACKUP_FILTER)
        if not p:
            return
        self.settings.setValue("backup_dir", str(Path(p).parent))
        u = pedal.updater()
        self.run("Backing up", lambda log: u.backup_user_data(Path(p), None, log), f"Saved {Path(p).name}.")

    def restore(self):
        p, _ = QFileDialog.getOpenFileName(self, "Restore user data", str(self._dir("backup_dir")), BACKUP_FILTER)
        if not p or not self._ask("Restore user data", "Replace the pedal's user data with this backup? A copy of the current "
                                  "data is saved first."):
            return
        self.settings.setValue("backup_dir", str(Path(p).parent))
        u = pedal.updater()
        self.run("Restoring", lambda log: u.restore_user_data(Path(p), None, pedal.state_dir(), log),
                 "The user data is restored and verified.")

    def restore_valeton(self):
        u = pedal.updater()
        if not self._ask("Restore Valeton firmware", u.VALETON_ERASE_WARNING + "\n\nRestore the original Valeton V2.1 firmware?"):
            return
        official = self.official_file()
        self.run("Restoring Valeton firmware",
                 lambda log: u.restore_valeton_firmware(official, None, pedal.state_dir(), log),
                 "Valeton V2.1 is installed and running.")

    # ---- background work
    def run(self, title, work, success):
        """work(log) runs on a worker thread; log(text) lines show up on the right."""
        self._job_id += 1
        self.busy = True
        self.busyChanged.emit(True)
        self.log.clear()
        self.step.setText(f"{title}… Do not unplug the pedal.")
        self.progress.setRange(0, 0)                      # moving bar until the first packet count arrives
        self._update_buttons()
        job = Job(self._job_id, lambda progress: work(lambda message: progress(str(message), 0.0)))
        job.signals.progress.connect(lambda _i, message, _p: self._line(message))
        job.signals.done.connect(lambda _i, _r: self._finished(success, None))
        job.signals.failed.connect(lambda _i, message: self._finished(success, message))
        self._job = job
        QThreadPool.globalInstance().start(job)

    def _line(self, message):
        self.log.appendPlainText(message)
        m = PACKETS.match(message)
        if m:
            self.progress.setRange(0, 100)
            self.progress.setValue(int(100 * int(m[2]) / int(m[3])))
        else:
            self.progress.setRange(0, 0)

    def _finished(self, success, error):
        self.busy = False
        self.busyChanged.emit(False)
        self.progress.setRange(0, 100)
        self.progress.setValue(0 if error else 100)
        if error:
            text = explain(error)
            self.step.setText("Stopped.")
            self.log.appendPlainText(text)
        else:
            self.step.setText(success)
            self.log.appendPlainText(success)
        self.poll()
        self._update_buttons()
        if error:
            QMessageBox.warning(self, "Operation stopped", text)
        else:
            QMessageBox.information(self, "Done", success)
