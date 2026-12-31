"""The "Update pedal" tab: install over USB, back up and restore user data, go back to Valeton's firmware.

Everything that touches the pedal is done by OpenGP100's updater (see gp100mods/pedal)."""
from __future__ import annotations

import json
import re
from datetime import datetime
from pathlib import Path

import threading

from PySide6.QtCore import QDate, QLocale, QRectF, QSettings, QTimer, Qt, Signal
from PySide6.QtGui import QColor, QPainter
from PySide6.QtWidgets import (QCheckBox, QFileDialog, QFrame, QHBoxLayout, QLineEdit, QMessageBox, QPlainTextEdit, QProgressBar,
                               QPushButton, QVBoxLayout, QWidget)
from shiboken6 import isValid

from gp100mods import pedal, update_file
from gp100mods.i18n import language, tr
from gp100mods.pedal import portable

from .look import Dot, FoldCard, Step, ToggleRow
from .learn_widgets import scrolled
from .pieces import Panel, SettingRow, quiet, section, soft, two_columns
from .theme import C
from .widgets import ask_save_path, label
from .workers import Job, tr_foreign

LAST_BACKUP = "last_backup"               # setting: the day
PACKETS = re.compile(r"^(.*): (\d+)/(\d+) packets$")
ERROR_NUMBER = re.compile(r"^\[Errno \d+\] ")
BACKUP_FILTER = tr("OpenGP100 user-data backup") + " (*.ogpbackup)"
MANUAL_RECOVERY = tr("Unplug the power adapter (keep USB connected), then hold BOTH footswitches and the PARA knob while you "
                     "plug the power back in.")
UNSAVED = tr("The pedal has preset changes that are not saved. Open the Effects page and click Save or Discard, then try again.")
# Errors from the updater that say it in words that do not fit this app: (text in the error, what to say instead)
REPLACED = (
    ("Save or discard preset edits", UNSAVED),
    ("Save or discard edits", tr("The pedal is busy, or it has preset changes that are not saved. Open the Effects page and click Save or "
                                 "Discard, then try again.")),
    ("Pedal disconnected", tr("The pedal was disconnected. Check the USB cable and the power, then try again. A pedal in recovery mode "
                              "keeps waiting for the install.")),
)
# Errors from the updater that need to be told what to do about them in this app: (text in the error, what to do)
HINTS = (
    ("No backup response", tr("OpenGP100 0.3.2 and older cannot do this. For an update: put the pedal in recovery mode by hand. "
                              "{how} Then install again.", how=MANUAL_RECOVERY)),
    ("could not export its device record", tr("Put the pedal in recovery mode by hand. {how} Then install again.", how=MANUAL_RECOVERY)),
)
# What the updater says with something of its own in it. It speaks English only; its other texts are looked up as they are.
FROM_UPDATER = (
    "Application: {done}/{total} packets", "Factory cabinets: {done}/{total} packets", "Factory presets: {done}/{total} packets",
    "GP-100 at {port} ({product}, USB {pid})", "Saved user data to {path}", "Saved current user data to {path}",
    "Saved user-data migration backup to {path}", "recovery rejected command {number}", "unrecognized firmware product {product}",
    "Choose the original Valeton v2.1 package {file}.", "Restore readback differs. The original data is saved in {path}.",
    "User-data schema {number} is unsupported by this updater.", "Backup entry {name} exceeds its size limit.",
    "unexpected v2.1 section {number} layout",
)


# What the updater writes in its log when a part of the work begins: (start of the line, what to call it)
PREPARE = ("", tr("preparing"))
INSTALL_STAGES = (PREPARE, ("Waiting for Valeton recovery", tr("restarting the pedal")), ("Application:", tr("sending the firmware")),
                  ("Factory cabinets:", tr("sending the cabinets")), ("Device record restored", tr("starting the new firmware")))
VALETON_STAGES = (PREPARE, ("Restarting the pedal into Valeton recovery", tr("restarting the pedal")),
                  ("Application:", tr("sending the firmware")), ("Factory cabinets:", tr("sending the cabinets")),
                  ("Factory presets:", tr("sending the presets")), ("Device record restored", tr("starting Valeton's firmware")))


def explain(message: str) -> str:
    message = ERROR_NUMBER.sub("", message)
    for text, better in REPLACED:
        if text in message or tr(text) in message:
            return better
    for text, hint in HINTS:
        if text in message:
            return f"{tr_foreign(message, FROM_UPDATER)}\n\n{hint}"
    return tr_foreign(message, FROM_UPDATER)


class StageLine(QWidget):
    """The parts of a long work as pieces of a line: done, running, still to come."""

    def __init__(self):
        super().__init__()
        self.now, self.count = 0, 0
        self.setFixedHeight(6)
        self.hide()

    def show_stage(self, now: int, count: int):
        self.now, self.count = now, count
        self.setVisible(count > 1)
        self.update()

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        p.setPen(Qt.NoPen)
        width = (self.width() - 6 * (self.count - 1)) / max(1, self.count)
        for i in range(self.count):
            p.setBrush(QColor(C["ok" if i < self.now else "accent" if i == self.now else "track"]))
            p.drawRoundedRect(QRectF(i * (width + 6), 0, width, self.height()), 3, 3)


class VersionFlow(QWidget):
    """From the version on the pedal to the one in the file."""

    def __init__(self):
        super().__init__()
        row = QHBoxLayout(self)
        row.setContentsMargins(0, 0, 0, 0)
        row.setSpacing(12)
        self.values = []
        for i, title in enumerate((tr("On the pedal"), tr("In this file"))):
            if i:
                row.addWidget(label("→", role="h2", wrap=False))
            box = QFrame()
            box.setObjectName("expBox")
            inside = QVBoxLayout(box)
            inside.setContentsMargins(16, 10, 16, 10)
            inside.setSpacing(1)
            value = label("", role="h2", wrap=False)
            inside.addWidget(label(title, role="small", wrap=False))
            inside.addWidget(value)
            self.values.append(value)
            row.addWidget(box, 1)
        self.show_versions(None, None)

    def show_versions(self, mine, new):
        for box, version in zip(self.values, (mine, new)):
            box.setText(version or "–")
        self.values[1].setStyleSheet(f"color:{C['ok']}" if new and mine != new else "")


class UpdatePage(QWidget):
    busyChanged = Signal(bool)
    buildRequested = Signal()                                # there is no file yet: to the page that makes one
    _polled = Signal(object)

    def __init__(self, settings: QSettings, get_parts, official_file):
        """official_file() -> path of the app's verified copy of the official V2.1 file."""
        super().__init__()
        self.settings, self.get_parts, self.official_file = settings, get_parts, official_file
        self.chosen_kit = lambda: None                       # drum_mix.Kits.state of the Build page
        self.busy = False
        self.state, self.state_text = pedal.NONE, ""
        self.asked = self.backing_up = False                 # asked: the install starts by itself as soon as the pedal is seen
        self._job_id = 0
        self.pedal_version = self.file_version = None        # of the firmware, None = not known

        outer = QVBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        left = QWidget()
        lv = QVBoxLayout(left)
        lv.setContentsMargins(0, 0, 0, 0)
        lv.setSpacing(4)
        self.scroll = scrolled(left)

        # ---- which pedal is there
        lv.addWidget(label(tr("Your pedal"), muted=True, wrap=False))
        row = QHBoxLayout()
        row.setSpacing(10)
        self.dot = Dot(size=14)
        row.addWidget(self.dot, 0, Qt.AlignVCenter)
        self.status = label(tr("Looking for the pedal…"), role="h1")
        row.addWidget(self.status, 1)
        lv.addLayout(row)
        self.status_note = label("", role="small")
        lv.addWidget(self.status_note)
        lv.addSpacing(14)

        # ---- what is running
        self.progress_card = Panel(hero=True, margins=(24, 20, 24, 18), spacing=10)
        self.step = label(tr("Nothing running."), role="h2")
        self.stage_line = StageLine()
        self.stage = label("", role="small")
        self.progress = QProgressBar()
        self.progress.setRange(0, 100)
        self.progress.setTextVisible(False)
        self.log = QPlainTextEdit()
        self.log.setReadOnly(True)
        self.log.setFixedHeight(150)
        self.details = quiet("", lambda: self.show_log(self.log.isHidden()))
        for w in (self.step, self.stage_line, self.stage, self.progress):
            self.progress_card.body.addWidget(w)
        self.progress_card.body.addWidget(self.details, 0, Qt.AlignLeft)
        self.progress_card.body.addWidget(self.log)
        self.show_log(False)
        self.progress_card.hide()
        lv.addWidget(self.progress_card)
        self.under_progress = QWidget()                       # the gap below it, there and gone with it
        self.under_progress.setFixedHeight(10)
        self.under_progress.hide()
        lv.addWidget(self.under_progress)

        # ---- installing
        c = self.install_panel = Panel(hero=True, margins=(24, 20, 24, 20), spacing=16)
        c.body.addWidget(section(tr("Install the firmware")))
        self.flow = VersionFlow()
        c.body.addWidget(self.flow)
        self.step_connect = Step(1, tr("Connect the pedal by USB"))
        c.body.addWidget(self.step_connect)
        self.step_recovery = Step(2, tr("Put the pedal in recovery mode"))       # only for a pedal that cannot do it by itself
        self.step_recovery.body.addWidget(label(tr("{how} This page then shows recovery mode.", how=MANUAL_RECOVERY), role="small"))
        self.step_recovery.hide()
        c.body.addWidget(self.step_recovery)
        self.step_file = Step(2, tr("The firmware file"))
        self.package = QLineEdit()                            # keeps the path; what one sees is its name
        self.package.hide()
        self.package.textChanged.connect(self._read_file_version)
        self.package.textChanged.connect(self._update_buttons)
        self.browse_btn = soft(tr("Choose file…"), self.pick_package)
        self.build_btn = soft(tr("Build one"), self.buildRequested.emit)
        self.file_row = SettingRow(" ", " ", self.browse_btn)
        self.file_row.layout().setContentsMargins(0, 0, 0, 0)
        self.file_row.layout().insertWidget(1, self.build_btn)
        self.step_file.body.addWidget(self.file_row)
        self.version_note = label("", role="small")           # the same as the two boxes above, in words
        self.version_note.hide()
        self.kit_note = label("", role="small")
        self.kit_note.setStyleSheet(f"color:{C['warn']}")
        self.kit_note.hide()
        for w in (self.version_note, self.kit_note):
            self.step_file.body.addWidget(w)
        c.body.addWidget(self.step_file)
        self.step_install = Step(3, tr("Install"))
        self.step_install.body.addWidget(label(tr("Presets and settings on the pedal are kept."), role="small"))
        self.erase = ToggleRow(tr("Erase all user data after updating"), "")
        self.install_btn = QPushButton(tr("Install on pedal"))
        self.install_btn.setProperty("primary", True)
        self.install_btn.setMinimumSize(190, 44)
        self.install_btn.clicked.connect(self.install)
        self.step_install.body.addWidget(self.erase)
        self.step_install.body.addWidget(self.install_btn, 0, Qt.AlignLeft)
        c.body.addWidget(self.step_install)
        lv.addWidget(c)
        lv.addStretch(1)

        # ---- beside it: what one does now and then
        valeton = Panel(spacing=6)
        valeton.body.addWidget(section(tr("Go back to Valeton")))
        valeton.body.addWidget(label(tr("Installs Valeton V2.1. Replaces OpenGP100 and wipes ALL user data. Back it up first."), role="small"))
        self.valeton_note = label(tr("Needs the official Valeton file: add it on Firmware → Build."), role="small")
        valeton.body.addWidget(self.valeton_note)
        self.valeton_btn = soft(tr("Restore Valeton…"), self.restore_valeton)
        valeton.body.addSpacing(4)
        valeton.body.addWidget(self.valeton_btn, 0, Qt.AlignLeft)
        trouble = FoldCard(tr("If something goes wrong"),
                           tr("Keep the pedal powered and run the same action again; an interrupted transfer starts over. "
                              "{how} Recovery mode accepts a new firmware file, from this page or from the "
                              "official GP-100 app.", how=MANUAL_RECOVERY))
        outer.addWidget(two_columns(self.scroll, self._backup_panel(), valeton, trouble))
        self._show_file()

        self._polling = False
        self._polled.connect(self._show_poll)
        self.timer = QTimer(self, interval=1500)
        self.timer.timeout.connect(self.poll)
        self._update_buttons()

    def _backup_panel(self) -> QWidget:
        panel = Panel(spacing=4)
        panel.body.addWidget(section(tr("Backup")))
        panel.body.addSpacing(4)
        panel.body.addWidget(label(tr("Last backup"), role="small", wrap=False))
        self.last_backup = label("", role="h2", wrap=False)
        panel.body.addWidget(self.last_backup)
        panel.body.addWidget(label(tr("Presets, settings, user cabinets and amps. Needs 0.3.3 or newer; save preset edits first."), role="small"))
        self.backup_btn, self.restore_btn = soft(tr("Back up…"), self.backup), soft(tr("Restore…"), self.restore)
        row = QHBoxLayout()
        row.setSpacing(10)
        row.addWidget(self.backup_btn, 1)
        row.addWidget(self.restore_btn, 1)
        panel.body.addSpacing(6)
        panel.body.addLayout(row)
        self._show_last_backup()
        return panel

    def show_log(self, on: bool):
        self.log.setVisible(on)
        self.details.setText(("▾  " if on else "▸  ") + tr("Details"))

    def _show_file(self):
        text = self.package.text().strip()
        path = Path(text)
        self.file_row.title.setText(path.name if text else tr("No file yet"))
        self.file_row.title.setToolTip(text)
        self.file_row.say(str(path.parent) if text else tr("Build one, or choose a file you have (.bin, 0.3.3 or newer)"))
        self.build_btn.setVisible(not text)
        self.browse_btn.setText(tr("Another file…") if text else tr("Choose file…"))

    def _show_last_backup(self):
        day = QDate.fromString(self.settings.value(LAST_BACKUP, "", str), Qt.ISODate)
        self.last_backup.setText(QLocale(language()).toString(day, "d MMMM yyyy") if day.isValid() else tr("None yet"))

    # ---- which pedal is connected (only while this tab is visible and idle)
    def showEvent(self, e):
        super().showEvent(e)
        last = self.settings.value("last_package", "")
        if not self.package.text() and last and Path(last).is_file():
            self.package.setText(last)
        self._show_kit()
        self.poll()
        self.timer.start()

    def hideEvent(self, e):
        super().hideEvent(e)
        self.timer.stop()
        self.asked = False

    def poll(self):
        """Ask which pedal is connected, in a background thread (the question can take a second and must not freeze the window)."""
        if self.busy or self._polling:
            return
        self._polling = True

        def ask():
            try:
                result = pedal.status()
                version = pedal.version() if result[0] == pedal.OPENGP100 else None
            except Exception as e:                            # noqa: BLE001 - e.g. the MIDI library is missing
                result, version = (pedal.OTHER, tr("USB updating is not available: {error}", error=e)), None
            result = *result, version
            try:
                self._polled.emit(result)
            except RuntimeError:                              # the window was closed meanwhile
                if isValid(self):
                    raise
        threading.Thread(target=ask, daemon=True).start()

    def _show_poll(self, result):
        self._polling = False
        if self.busy or not self.isVisible():
            return
        self.state, self.state_text, self.pedal_version = result
        self._show_versions()
        self.status.setText(tr("No pedal found") if self.state == pedal.NONE else self.state_text)
        self.status_note.setText({
            pedal.NONE: tr("Connect the GP-100 by USB and switch it on. This page notices it by itself."),
            pedal.OPENGP100: tr("Everything on this page is available."),
            pedal.OPENGP100_OLD: tr("To install, put the pedal in recovery mode by hand (step 2). Backup, restore and going back to "
                                    "Valeton need 0.3.3 or newer on the pedal."),
            pedal.OPENGP100_NO_RECOVERY: tr("Back up and restore work. Install the newest firmware once with the pedal in recovery "
                                            "mode (step 2); after that the app can do it by itself."),
            pedal.STOCK: tr("You can install OpenGP100. Your pedal must have Valeton V2.1. Check it on the pedal, and update it with "
                            "the official app first if it is older."),
            pedal.RECOVERY: tr("You can install OpenGP100. If the pedal stays in recovery after a power cycle, install a firmware to "
                               "leave it."),
        }.get(self.state, ""))
        self._update_buttons()
        if self.asked and self.install_btn.isEnabled():
            self.asked = False
            QTimer.singleShot(0, self, self.install)

    def _read_file_version(self):
        self.file_version = None
        try:
            self.file_version = update_file.inspect(Path(self.package.text().strip()).expanduser()).version
        except (OSError, ValueError):                        # half a name while it is typed, or no file at all
            pass
        self._show_versions()
        self._show_kit()
        self._show_file()

    def _show_kit(self):
        """A file made here keeps its drum kit: say so if another one was chosen since."""
        try:
            path, name, made_of = json.loads(self.settings.value("last_package_kit", "", str) or "[]")
        except (ValueError, TypeError):                      # none was made, or by an older version
            path = None
        now = self.chosen_kit() if path and path == self.package.text().strip() else None
        other = now is not None and now[1] != made_of
        if other:
            self.kit_note.setText(tr("This file has the drum kit {old}. To install {new}, generate the firmware again.", old=name, new=now[0])
                                  if name != now[0] else tr("The drum kit {kit} was changed after this file was made. To install the changes, generate the "
                                                            "firmware again.", kit=name))
        self.kit_note.setVisible(other)

    def _show_versions(self):
        """What is on the pedal and what the file would put there."""
        mine, new = self.pedal_version, self.file_version
        self.version_note.setText(tr("Pedal: {pedal}, this file: {file}", pedal=mine, file=new) if mine and new else
                                  tr("Pedal: {pedal}", pedal=mine) if mine else tr("This file: {file}", file=new) if new else "")
        self.version_note.setVisible(bool(mine or new) and not (mine and new))      # both: the boxes say it
        self.flow.show_versions(mine, new)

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
        on = self.state in (pedal.OPENGP100, pedal.STOCK, pedal.RECOVERY)
        chosen = bool(self.package.text().strip())
        by_hand = self.state in (pedal.OPENGP100_OLD, pedal.OPENGP100_NO_RECOVERY)
        self.dot.set_color(C["ok"] if on else C["warn"] if self.state != pedal.NONE else C["muted"])
        self.step_connect.number.set_state("done" if on or by_hand else "now")
        self.step_recovery.setVisible(by_hand)
        self.step_recovery.number.set_state("now")
        for n, step in enumerate((self.step_file, self.step_install), 3 if by_hand else 2):
            step.number.set_number(n)
        self.step_file.number.set_state("done" if chosen else "now" if on else "todo")
        self.step_install.number.set_state("now" if on and chosen else "todo")
        self.valeton_note.setVisible(self.get_parts() is None)
        # going back to Valeton needs the pedal's record and USB recovery
        self.valeton_btn.setEnabled(idle and self.state == pedal.OPENGP100 and self.get_parts() is not None)

    # ---- actions
    def _dir(self, key):
        return Path(self.settings.value(key, str(Path.home())))

    def set_package(self, path):
        self.package.setText(str(path))

    def install_when_ready(self, path):
        """From the Firmware page's button: the player wants it installed, so only the pedal may be missing."""
        self.set_package(path)
        self.asked = True
        self.poll()

    def pick_package(self):
        start = self.package.text().strip() or self.settings.value("out_dir", str(Path.home()))
        p, _ = QFileDialog.getOpenFileName(self, tr("OpenGP100 firmware file"), start,
                                           tr("Firmware") + " (*.bin);;" + tr("All files") + " (*)")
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
            QMessageBox.warning(self, tr("This file cannot be installed"), tr_foreign(str(e), FROM_UPDATER))
            return
        erase = self.erase.isChecked()
        go, want_backup = self._ask_install(path)
        if not go:
            return
        if erase and not self._ask(tr("Erase user data"), tr("Delete all user presets, settings and expression calibration after "
                                      "the update?")):
            return
        backup = None
        if want_backup:
            backup = self._backup_path()
            if not backup:
                return
            self.backing_up = True
        self._install(path, erase, backup)

    def _ask_install(self, path) -> tuple:
        """-> (install it, make a backup first)"""
        text = tr("Install {file} on the pedal?", file=path.name) + "\n\n"
        if self.state == pedal.STOCK:
            text += tr("Export your presets with the official GP-100 app first. They cannot be read from here.") + "\n\n"
        box = QMessageBox(QMessageBox.Question, tr("Install on pedal"),
                          text + tr("Keep the power and USB connected until it is done."), QMessageBox.Yes | QMessageBox.No, self)
        box.setDefaultButton(QMessageBox.Yes)
        backup = QCheckBox(tr("Back up my presets and settings first"), box)      # keep it: the box does not, and would crash without it
        if self.state == pedal.OPENGP100:
            backup.setChecked(True)
            box.setCheckBox(backup)
        else:
            backup.hide()
        go = box.exec() == QMessageBox.Yes
        return go, go and backup.isChecked()

    def _install(self, path, erase, backup=None, replace=False):
        u = pedal.updater()

        def work(log):
            if backup:
                u.backup_user_data(Path(backup), None, log)
            try:
                pedal.install(path, log, erase, replace=replace)
            except pedal.InterruptedInstall as e:
                return e                              # nothing was written: ask, then try again

        def interrupted(_error):
            if self._ask(tr("Interrupted install"), tr("The last install was interrupted, and it was another file. Install this file "
                         "instead?") + f"\n\n{path.name}", True):
                self._install(path, erase, replace=True)
        done = tr("The new firmware is installed and running.")
        self.run(tr("Installing. This takes about a minute."), work,
                 tr("{done} The backup is {file}.", done=done, file=Path(backup).name) if backup else done,
                 INSTALL_STAGES, interrupted)

    def _backup_path(self) -> str:
        name = f"OpenGP100-{datetime.now():%Y-%m-%d}.ogpbackup"
        p = ask_save_path(self, tr("Back up user data"), str(self._dir("backup_dir") / name), BACKUP_FILTER, ".ogpbackup")
        if p:
            self.settings.setValue("backup_dir", str(Path(p).parent))
        return p

    def backup(self):
        p = self._backup_path()
        if not p:
            return
        u = pedal.updater()
        self.backing_up = True
        self.run(tr("Backing up."), lambda log: u.backup_user_data(Path(p), None, log), tr("Saved {file}.", file=Path(p).name))

    def restore(self):
        p, _ = QFileDialog.getOpenFileName(self, tr("Restore user data"), str(self._dir("backup_dir")),
                                           BACKUP_FILTER + ";;" + tr("All files") + " (*)")
        if not p or not self._ask(tr("Restore user data"), tr("Replace the pedal's user data with this backup? A copy of the current "
                                     "data is saved first.")):
            return
        self.settings.setValue("backup_dir", str(Path(p).parent))
        u = pedal.updater()
        self.run(tr("Restoring."), lambda log: u.restore_user_data(Path(p), None, pedal.state_dir(), log),
                 tr("The user data is restored and verified."))

    def restore_valeton(self):
        u = pedal.updater()
        if not self._ask(tr("Restore Valeton firmware"), tr(u.VALETON_ERASE_WARNING) + "\n\n"
                         + tr("Restore the original Valeton V2.1 firmware?")):
            return
        official = self.official_file()
        self.run(tr("Restoring Valeton firmware."),
                 lambda log: u.restore_valeton_firmware(official, None, pedal.state_dir(), log),
                 tr("Valeton V2.1 is installed and running."), VALETON_STAGES)

    # ---- background work
    def run(self, title, work, success, stages=(), otherwise=None):
        """work(log) runs on a worker thread and has the pedal for itself until it ends; log(text) lines show up on the page.
        `stages`: see INSTALL_STAGES. If work returns something, otherwise(result) follows instead of the `success` message."""
        def alone(progress):
            with portable.hold_port():                    # the updater opens the port several times: nobody gets in between
                return work(lambda message: progress(str(message), 0.0))
        self._job_id += 1
        self.busy = True
        self._running = success, otherwise
        self.stages, self.stage_now = stages, 0
        self._show_stage()
        self.progress_card.show()
        self.under_progress.show()
        self.show_log(False)
        self.install_panel.hide()                          # only what is running matters now
        self.busyChanged.emit(True)
        self.log.clear()
        self.step.setText(tr("{action} Do not unplug the pedal or its power.", action=title))
        self.progress.setRange(0, 0)                      # moving bar until the first packet count arrives
        self._update_buttons()
        QTimer.singleShot(50, self, self._show_progress)        # once the card has its place on the page
        job = Job(self._job_id, alone, self)
        job.signals.progress.connect(self._line)
        job.signals.done.connect(self._done)
        job.signals.failed.connect(self._failed)
        self._job = job
        job.start()

    def _show_progress(self):
        self.scroll.ensureWidgetVisible(self.progress_card)

    def _show_stage(self, percent=None):
        self.stage.setVisible(bool(self.stages))
        self.stage_line.show_stage(self.stage_now, len(self.stages))
        if self.stages:
            now = {"step": self.stage_now + 1, "count": len(self.stages), "what": self.stages[self.stage_now][1]}
            self.stage.setText(tr("Step {step} of {count}: {what}", **now) if percent is None else
                               tr("Step {step} of {count}: {what}, {percent} %", percent=percent, **now))

    def _line(self, _job_id, message, _progress=0.0):
        self.log.appendPlainText(tr_foreign(message, FROM_UPDATER))
        self.stage_now = next((i for i, (start, _name) in enumerate(self.stages) if start and message.startswith(start)), self.stage_now)
        m = PACKETS.match(message)
        percent = int(100 * int(m[2]) / int(m[3])) if m else None
        self.progress.setRange(0, 100 if m else 0)
        if m:
            self.progress.setValue(percent)
        self._show_stage(percent)

    def _done(self, _job_id, result):
        success, otherwise = self._running
        if result is None or otherwise is None:
            self._finished(success, None)
            return
        self._idle()
        self.step.setText(tr("Not started."))
        self.poll()
        otherwise(result)

    def _failed(self, _job_id, message):
        self._finished("", message)

    def _idle(self, worked=False):
        self.busy = False
        self.install_panel.show()
        self.busyChanged.emit(False)
        self.stage.hide()
        self.stage_line.show_stage(len(self.stages) if worked else self.stage_now, len(self.stages))
        self.progress.setRange(0, 100)
        self.progress.setValue(100 if worked else 0)
        self._update_buttons()

    def _finished(self, success, error):
        self._idle(worked=not error)
        if self.backing_up and not error:
            self.settings.setValue(LAST_BACKUP, QDate.currentDate().toString(Qt.ISODate))
            self._show_last_backup()
        self.backing_up = False
        if error:
            text = explain(error)
            self.step.setText(tr("Stopped."))
            self.log.appendPlainText(text)
            self.show_log(True)
        else:
            self.step.setText(success)
            self.log.appendPlainText(success)
        self.poll()
        if error:
            QMessageBox.warning(self, tr("Operation stopped"), text)
        else:
            QMessageBox.information(self, tr("Done"), success)
