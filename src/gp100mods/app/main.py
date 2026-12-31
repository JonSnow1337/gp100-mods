"""OpenGP100 Studio: edit the pedal's presets, play along to tabs, practice, and build and install its firmware."""
from __future__ import annotations

import gc
import hashlib
import os
import struct
import sys
import tempfile
import time
from pathlib import Path

from PySide6.QtCore import QCoreApplication, QEvent, QLibraryInfo, QRect, QSize, QThreadPool, QTimer, QTranslator, Qt, QUrl
from PySide6.QtGui import QColor, QDesktopServices, QGuiApplication, QKeySequence, QPainter, QPixmap, QShortcut
from PySide6.QtWidgets import (QApplication, QButtonGroup, QFileDialog, QHBoxLayout, QMainWindow, QMessageBox, QPushButton, QSizePolicy,
                               QSpacerItem, QSplashScreen, QStackedWidget, QVBoxLayout, QWidget)

from gp100mods import __version__, pedal, update_check, update_file, valeton, video_support, web_engine
from gp100mods.bootanim.encode import IMAGE_EXT, VIDEO_EXT
from gp100mods.bundle import load_manifest
from gp100mods.i18n import language, tr
from gp100mods.music import audio
from gp100mods.music.exercises import BY_ID

from . import menu_order, scale, tab_view, theme, tips
from .dry_guitar import DryGuitar
from .errors import ErrorReporter
from .app_settings_page import HOME_ALWAYS
from .last_minutes import LastMinutes
from .learn_widgets import InstrumentBox
from .look import Dot, app_icon, help_button, nav_icon, update_icon
from .pieces import PartsMenu, SegmentBox
from .theme import C
from .pages import OpenGP100Page, StockPage
from .editor_page import SEEN, SOUND_BAR, EditorPage
from .sound_bar import SoundBar
from .whats_new import WhatsNew, news_waiting
from .sidebar_motion import Motion, NavButton, fade
from .studio import TAB_FILES, Studio
from .update_page import UpdatePage
from .widgets import Menu, Card, app_settings, label
from .workers import Job, collect_garbage_here

_ARGV: list = []
_window = None                 # the main window that run() or reopen() made
SHOW_STOCK_MODS = False        # the "Original firmware + mods" page (pages.StockPage) is hidden; True brings it back
STOCK_PAGE = 1
UPDATE_PAGE, EDITOR_PAGE = 2, 3
FRETBOARD_PAGE, THEORY_PAGE, PRACTICE_PAGE, TABS_PAGE, PROGRESS_PAGE, PEDAL_PAGE, SETTINGS_PAGE, FX_PAGE, HOME_PAGE, KIT_PAGE = range(4, 14)
PAGE_COUNT = 14            # the numbers are in people's settings: new ones go at the end
LEARN_PAGES = (PRACTICE_PAGE, FRETBOARD_PAGE, PROGRESS_PAGE)      # one entry of the menu; THEORY_PAGE is a part of the fretboard now
# The entries of the menu one can take out: a setting each, on by default. Their pages still open from Home and wherever else is a way to them.
FX_IN_MENU = "menu/effect_builder"       # the window that adds an effect opens the builder too
MENU_CHOICES = MOVABLE = ("menu/effects", "menu/tabs", "menu/learn", FX_IN_MENU)      # the pedal and the settings stay at the bottom
FIRMWARE_PAGES = (0, STOCK_PAGE, UPDATE_PAGE, KIT_PAGE)       # one entry of the menu; the drum kits are one of the things to choose for the firmware
# what stands under "Pedal": (key, page). A page with several parts shows the one with this key (PedalPage.show_part).
PEDAL_PARTS = (("sound", PEDAL_PAGE), ("switches", PEDAL_PAGE), ("tempo", PEDAL_PAGE), ("drums", PEDAL_PAGE), ("limiter", PEDAL_PAGE), ("reset", PEDAL_PAGE))
AUTO_NARROW = 1180             # a window narrower than this starts with the narrow menu, until the player says otherwise
BUILD_PAGES = (STOCK_PAGE, KIT_PAGE)  # pages that need Valeton's file and show the banner about it; the first page asks for it in its steps
START_SIZE, MIN_SIZE = QSize(1280, 820), QSize(1040, 600)
SIDEBAR_WIDTH, SIDEBAR_NARROW = 196, 94
WINDOW_FRAME = 40              # room for the title bar, which is not part of the window's own size


class StartPicture(QSplashScreen):
    """The name and what is being loaded, in the colours of the theme."""

    def __init__(self):
        ratio = QGuiApplication.primaryScreen().devicePixelRatio()
        pm = QPixmap(round(380 * ratio), round(150 * ratio))
        pm.setDevicePixelRatio(ratio)
        pm.fill(QColor(theme.C["card"]))
        p = QPainter(pm)
        p.setPen(QColor(theme.C["text"]))
        font = p.font()
        font.setPixelSize(26)
        font.setBold(True)
        p.setFont(font)
        p.drawText(QRect(28, 34, 330, 40), Qt.AlignLeft | Qt.AlignVCenter, "OpenGP100 Studio")
        p.fillRect(QRect(28, 82, 44, 3), QColor(theme.C["accent"]))
        p.end()
        super().__init__(pm)

    def say(self, text):
        self.showMessage("       " + text + "\n\n", Qt.AlignLeft | Qt.AlignBottom, QColor(theme.C["muted"]))
        QCoreApplication.processEvents()


def start_size(available: QSize) -> QSize:
    """The size to open with on a screen with this much room (a Full HD laptop at 150 % has about 1280x670)."""
    return QSize(available.width(), available.height() - WINDOW_FRAME).boundedTo(START_SIZE).expandedTo(MIN_SIZE)


class MainWindow(QMainWindow):
    def __init__(self, firmwares=None, valeton_dir=None, profile=valeton.V21):
        super().__init__()
        self.valeton_dir, self.profile = valeton_dir, profile
        self.setWindowTitle("OpenGP100 Studio")
        self.setAcceptDrops(True)
        self.settings = app_settings()
        self.firmwares = load_manifest() if firmwares is None else firmwares
        self.valeton_parts = valeton.load(self.valeton_dir, self.profile)

        root = QWidget()
        root.setObjectName("root")
        self.setCentralWidget(root)
        rows = QVBoxLayout(root)                              # the menu and the page, and the sound bar below both
        rows.setContentsMargins(0, 0, 0, 0)
        rows.setSpacing(0)
        outer = QHBoxLayout()
        outer.setSpacing(0)
        rows.addLayout(outer, 1)

        outer.addWidget(self._sidebar())

        # ---- content
        content = QWidget()
        cv = QVBoxLayout(content)
        cv.setContentsMargins(28, 20, 28, 18)
        cv.setSpacing(14)
        self.banner = Card()
        self.banner.set_warn(True)
        row = QHBoxLayout()
        row.setSpacing(12)
        texts = QVBoxLayout()
        texts.setSpacing(3)
        texts.addWidget(label(tr("Add the official Valeton firmware to start (only once)"), role="strong"))
        self.banner_text = label("", role="small")
        texts.addWidget(self.banner_text)
        row.addLayout(texts, 1)
        self.banner_help = help_button("")
        row.addWidget(self.banner_help)
        self.banner_btn = QPushButton(tr("Select file…"))
        self.banner_btn.setProperty("primary", True)
        self.banner_btn.clicked.connect(self.pick_valeton)
        row.addWidget(self.banner_btn)
        self.banner.body.addLayout(row)
        cv.addWidget(self._learn_bar())
        cv.addWidget(self._pedal_head())
        self.settings_head = label(tr("Settings"), role="h1", wrap=False)
        cv.addWidget(self.settings_head)
        cv.addWidget(self.banner)
        self.stack = QStackedWidget()
        self.og = OpenGP100Page(self.settings, lambda: self.valeton_parts, self.firmwares)
        self.stock = StockPage(self.settings, lambda: self.valeton_parts)
        self.update_page = UpdatePage(self.settings, lambda: self.valeton_parts,
                                      lambda: valeton.cache_file(self.valeton_dir, self.profile))
        self.update_page.busyChanged.connect(self._pedal_busy)
        self.og.official.right.clicked.connect(self.pick_valeton)
        self.og.generated.connect(self.update_page.set_package)
        self.og.installRequested.connect(self._install_file)
        self.og.updateRequested.connect(self._update_pedal)
        self.update_page.buildRequested.connect(lambda: self.show_page(0))
        self.stack.addWidget(self.og)
        self.stack.addWidget(self.stock)
        self.stack.addWidget(self.update_page)
        self.editor_page = EditorPage()
        self.editor_page.updateRequested.connect(lambda: self.show_page(0))
        self.editor_page.builderRequested.connect(lambda: self.show_page(FX_PAGE))
        self.stack.addWidget(self.editor_page)
        self.studio = Studio(self)
        self.studio.ear = DryGuitar(self.studio)
        self.learn_row.addWidget(InstrumentBox(self.studio))
        self.editor_page.spectrum.set_studio(self.studio)
        self.editor_page.riff.set_studio(self.studio)
        self.editor_page.beat.set_studio(self.studio)
        self.og.drum_kit.opened.connect(lambda: self.show_page(KIT_PAGE))
        self.editor_page.beat.parts_of_valeton = lambda: self.valeton_parts
        self.editor_page.beat.kit = self.og.drum_kit.sounds
        self.og.drum_kit.changed.connect(self.editor_page.beat.kit_changed)
        self.update_page.chosen_kit = self.og.drum_kit.kits.state
        self.last_minutes = LastMinutes(self.studio)
        self.editor_page.presetPlays.connect(self.last_minutes.preset_plays)
        self.editor_page.pedalState.connect(self.last_minutes.pedal_state)
        self.sound_bar = SoundBar(self.editor_page, self.studio, self.last_minutes)
        self.sound_bar.beat_panel.setParent(root)              # they lie over whichever page is shown
        self.sound_bar.volumes.setParent(root)
        self.icons += [(self.sound_bar.sound_btn, "sound"), (self.sound_bar.remember, "record")]
        self.studio.performs.connect(self.editor_page.beat.stop)
        self.guitar_timer = QTimer(self, interval=1000)        # the guitar on this computer, if it was on last time: once the pedal is there
        self.guitar_timer.timeout.connect(self._resume_guitar)
        self.guitar_timer.start()
        self.dry_busy = False                                 # an exercise is being marked and talks to the pedal by itself
        self.studio.ear.busy.connect(self._dry_guitar)
        self.made = {}                                      # page number -> page, for the pages that are built when they are first shown
        for _ in range(FRETBOARD_PAGE, PAGE_COUNT):
            self.stack.addWidget(QWidget())
        middle = QHBoxLayout()                              # a menu of parts beside the pages that have one
        middle.setSpacing(28)
        middle.addWidget(self._pedal_menu())
        middle.addWidget(self._settings_menu())
        middle.addWidget(self.stack, 1)
        cv.addLayout(middle, 1)
        outer.addWidget(content, 1)
        rows.addWidget(self.sound_bar)

        for i, b in enumerate(self.nav_buttons):
            if b is not None:
                b.clicked.connect(lambda _=False, i=i: self.show_page(i))
        self.learn_btn.clicked.connect(self.show_learning)
        self.pedal_nav.clicked.connect(lambda: self.show_part(self.pedal_part))
        self.firmware_btn.clicked.connect(lambda: self.show_page(0))
        self.editor_page.pedalState.connect(self._show_pedal_state)
        theme.changed.signal.connect(self._draw_icons)
        self._draw_icons()
        first = HOME_PAGE if self.settings.value(SEEN, False, type=bool) else 0          # no OpenGP100 was ever connected: installing it comes first
        self.show_page(HOME_PAGE if self.settings.value(HOME_ALWAYS, False, type=bool) else self.settings.value("page", first, int))
        self._refresh_valeton()
        theme.keyboard_focus(self)
        content.setFocus()                                  # else the first button would show the keyboard's border at the start
        self.setMinimumSize(MIN_SIZE)
        self.resize(start_size(self.screen().availableGeometry().size()))
        self.update_tag = ""
        self.set_collapsed(self.settings.value("sidebar/collapsed", self.width() < AUTO_NARROW, type=bool))
        QShortcut(QKeySequence("Ctrl+B"), self, activated=self.toggle_sidebar)
        if (saved := self.settings.value("window/geometry")) is not None:
            self.restoreGeometry(saved)                         # size, place and maximized, as it was closed
        self._check_for_update()

    def _sidebar(self) -> QWidget:
        """Playing and learning on top; what belongs to the machine (pedal, firmware, this app) apart from it at the bottom."""
        side = QWidget()
        side.setObjectName("sidebar")
        self.side = side
        sv = QVBoxLayout(side)
        sv.setContentsMargins(12, 12, 12, 10)
        sv.setSpacing(2)
        brand = label("OpenGP100", wrap=False)
        brand.setObjectName("brand")
        brand.setIndent(12)
        brand.setSizePolicy(QSizePolicy.Ignored, QSizePolicy.Preferred)      # it is cut while the bar closes, and does not hold it open
        row = QHBoxLayout()
        row.setSpacing(0)
        row.addWidget(brand, 1)
        self.collapse_btn = QPushButton()
        self.collapse_btn.setProperty("link", True)
        self.collapse_btn.setCursor(Qt.PointingHandCursor)
        self.collapse_btn.setStyleSheet("text-align: center;")
        self.collapse_btn.clicked.connect(self.toggle_sidebar)
        row.addWidget(self.collapse_btn)
        sv.addLayout(row)
        self.side_texts = [brand]                             # hidden while the bar is narrow
        self.nav = QButtonGroup(self)
        self.nav.setExclusive(True)
        self.motion = Motion(self, self._place_sidebar, lambda: self._sidebar_texts(not self.collapsed))
        self.nav_buttons, self.icons, self.side_buttons = [None] * PAGE_COUNT, [], []

        def add(page, text, icon, short=""):
            b = NavButton(text, short)
            self.nav.addButton(b)
            sv.addWidget(b)
            self.icons.append((b, icon))
            self.side_buttons.append(b)
            if page is not None:
                self.nav_buttons[page] = b
            return b

        sv.addSpacing(8)
        add(HOME_PAGE, tr("Home"), "home")
        effects = add(EDITOR_PAGE, tr("Effects"), "edit")
        tabs = add(TABS_PAGE, tr("Tabs"), "tabs")
        self.learn_btn = add(None, tr("Learn"), "practice")
        builder = add(FX_PAGE, tr("Effect builder"), "fx", tr("Builder"))
        sv.addStretch(1)
        self.menu_choices = dict(zip(MENU_CHOICES, (effects, tabs, self.learn_btn, builder)))
        for key, b in self.menu_choices.items():
            b.setVisible(self.settings.value(key, True, type=bool))
        self.firmware_btn = add(None, tr("Firmware"), "build")
        self.pedal_nav = add(None, tr("Pedal"), "pedal")
        add(SETTINGS_PAGE, tr("Settings"), "settings")
        self.menu_order = menu_order.clean(self.settings.value(menu_order.ORDER, ""), MOVABLE)
        self._place_menu()
        for b in self.side_buttons:
            b.beside = self.side_buttons                      # their names have one size
            b.setContextMenuPolicy(Qt.CustomContextMenu)
            b.customContextMenuRequested.connect(lambda at, b=b: self._menu_of(b, at))
        sv.addItem(QSpacerItem(0, 12, QSizePolicy.Minimum, QSizePolicy.Preferred))    # the version is no place to go to; gives way in a low window
        self.update_link = QPushButton(" ")             # shown only when GitHub has a newer release (see _check_for_update)
        self.update_link.setObjectName("updateLink")
        self.update_link.setIconSize(QSize(18, 18))
        self.update_link.setCursor(Qt.PointingHandCursor)
        self.update_link.setToolTip(tr("Open the latest release on GitHub"))
        self.update_link.clicked.connect(lambda: QDesktopServices.openUrl(QUrl(update_check.RELEASES_URL)))
        self.update_link.hide()
        sv.addWidget(self.update_link)
        return side

    def toggle_sidebar(self):
        self.set_collapsed(not self.collapsed, slowly=True)
        self.settings.setValue("sidebar/collapsed", self.collapsed)

    def set_collapsed(self, on, slowly=False):
        """The narrow left bar, with small names below bigger icons (Ctrl+B or the arrow at its top); remembered."""
        self.collapsed = bool(on)
        if not on:                                            # what comes back has to be there while the bar opens
            self._sidebar_texts(True)
        self.collapse_btn.setText("»" if on else "«")
        self.collapse_btn.setToolTip(tr("Widen this bar (Ctrl+B)") if on else tr("Narrow this bar (Ctrl+B)"))
        self._show_update()
        to = 0.0 if on else 1.0
        self.motion.go(to, self.side) if slowly else self.motion.jump(to)

    def _sidebar_texts(self, on):
        for w in self.side_texts:
            w.setVisible(on)

    def _place_sidebar(self, openness: float):
        """One step between the narrow bar (0) and the wide one (1)."""
        def between(narrow, wide):
            return round(narrow + (wide - narrow) * openness)
        self.side.setFixedWidth(between(SIDEBAR_NARROW, SIDEBAR_WIDTH))
        self.side.layout().setContentsMargins(between(6, 12), 12, between(6, 12), 10)
        self.side.layout().setSpacing(between(6, 2))
        self.collapse_btn.setFixedWidth(between(SIDEBAR_NARROW - 12, 20))
        for b in self.side_buttons:
            b.set_openness(openness)
        for w in self.side_texts:
            fade(w, openness)

    def _learn_bar(self) -> QWidget:
        """The pages for learning share one entry of the menu; here they are chosen."""
        self.learn_bar = QWidget()
        self.learn_row = QHBoxLayout(self.learn_bar)
        self.learn_row.setContentsMargins(0, 0, 0, 0)
        self.learn_row.setSpacing(10)
        box, group = SegmentBox(), QButtonGroup(self)
        for page, text in ((PRACTICE_PAGE, tr("Practice")), (FRETBOARD_PAGE, tr("Fretboard")), (PROGRESS_PAGE, tr("My progress"))):
            b = self.nav_buttons[page] = QPushButton(text)
            b.setCheckable(True)
            b.setProperty("seg", True)
            b.setCursor(Qt.PointingHandCursor)
            group.addButton(b)
            box.row.addWidget(b)
        self.learn_row.addWidget(box)
        self.learn_row.addStretch(1)
        page = self.settings.value("learn_page", PRACTICE_PAGE, int)
        self.learn_page = page if page in LEARN_PAGES else PRACTICE_PAGE
        return self.learn_bar

    def _pedal_head(self) -> QWidget:
        """Over the pedal's settings and its firmware: is it there, and with which version."""
        self.pedal_head = QWidget()
        row = QHBoxLayout(self.pedal_head)
        row.setContentsMargins(0, 0, 0, 0)
        row.setSpacing(8)
        self.pedal_title = label(tr("Pedal"), role="h1", wrap=False)
        row.addWidget(self.pedal_title)
        self.firmware_box, group = SegmentBox(), QButtonGroup(self)
        for page, text in ((0, tr("Build")), (UPDATE_PAGE, tr("Update pedal")), (STOCK_PAGE, tr("Original firmware + mods"))):
            b = self.nav_buttons[page] = QPushButton(text)
            b.setCheckable(True)
            b.setProperty("seg", True)
            b.setCursor(Qt.PointingHandCursor)
            group.addButton(b)
            self.firmware_box.row.addWidget(b)
        self.nav_buttons[STOCK_PAGE].setVisible(SHOW_STOCK_MODS)
        row.addSpacing(6)
        row.addWidget(self.firmware_box)
        row.addSpacing(4)
        self.pedal_dot = Dot(size=8)
        row.addWidget(self.pedal_dot)
        self.pedal_state = label("", role="small", wrap=False)
        row.addWidget(self.pedal_state)
        row.addStretch(1)
        return self.pedal_head

    def _pedal_menu(self) -> QWidget:
        self.pedal_menu = PartsMenu()
        for key, text in (("sound", tr("Sound and USB")), ("switches", tr("Footswitches")), ("tempo", tr("Tempo")), ("drums", tr("Drums and looper")),
                          ("limiter", tr("Limiter")), (None, ""), ("reset", tr("Reset"))):
            if key is None:
                self.pedal_menu.gap()
            else:
                self.pedal_menu.add(key, text)
        self.pedal_menu.chosen.connect(self.show_part)
        part = self.settings.value("pedal_part", "sound", str)
        self.pedal_part = part if part in dict(PEDAL_PARTS) else "sound"
        return self.pedal_menu

    def _settings_menu(self) -> QWidget:
        self.settings_menu = PartsMenu()
        self.settings_part = "general"
        for key, text in (("general", tr("General")), ("menu", tr("Menu")), ("practice", tr("Practice")), (None, ""), ("news", tr("What's new")),
                          ("report", tr("Report a problem")), ("about", tr("About"))):
            if key is None:
                self.settings_menu.gap()
            else:
                self.settings_menu.add(key, text)
        self.settings_menu.chosen.connect(self.show_settings)
        return self.settings_menu

    def show_settings(self, part: str = "general"):
        """A part of the settings; two of them are windows of their own."""
        if part in ("news", "report"):
            self.settings_menu.mark(self.settings_part)
            (self.show_whats_new if part == "news" else self.report_problem)()
            return
        self.settings_part = part
        self.show_page(SETTINGS_PAGE)

    def show_part(self, key: str):
        """One of PEDAL_PARTS."""
        self.pedal_part = key
        self.settings.setValue("pedal_part", key)
        self.show_page(dict(PEDAL_PARTS)[key])

    def _show_pedal_state(self, ok: bool = False, why: str = ""):
        color = C["ok"] if ok else C["muted"]
        self.pedal_dot.set_color(color)
        self.pedal_nav.set_dot(C["ok"] if ok else "")
        version = self.editor_page.firmware_version if ok else ""
        self.og.set_pedal(ok, version, why)
        self.firmware_btn.set_dot(C["accent"] if self.og.update_waits else "")
        self.pedal_state.setText(tr("Connected") + (f"  ·  OpenGP100 {version}" if version else "") if ok else why or tr("Not connected"))

    def _draw_icons(self):
        for button, icon in self.icons:
            button.setIcon(nav_icon(icon))
        self.update_link.setIcon(update_icon())

    def _make(self, page: int):
        """The pages for learning are built when they are first shown: the app starts fast, and without what only they need."""
        if page < FRETBOARD_PAGE or page == THEORY_PAGE or page in self.made:
            return
        if page == FRETBOARD_PAGE:
            from .fretboard_page import FretboardPage as Page
        elif page == PRACTICE_PAGE:
            from .practice_page import PracticePage as Page
        elif page == TABS_PAGE:
            from .tabs_page import TabsPage as Page
        elif page == PROGRESS_PAGE:
            from .progress_page import ProgressPage as Page
        elif page == PEDAL_PAGE:
            from .pedal_page import PedalPage

            def Page(studio):
                return PedalPage(studio, self.editor_page)
        elif page == HOME_PAGE:
            from .home_page import HomePage

            def Page(studio):
                return HomePage(studio, self.editor_page)
        elif page == FX_PAGE:
            from .fx_page import FxPage

            def Page(studio):
                page = FxPage(self.editor_page, studio=studio)
                page.leave.connect(lambda: self.show_page(EDITOR_PAGE))
                page.set_in_menu(not self.nav_buttons[FX_PAGE].isHidden())
                return page
        elif page == KIT_PAGE:
            from .drum_kit_page import DrumKitPage

            def Page(studio):
                page = DrumKitPage(studio, self.og.drum_kit, self.editor_page.beat)
                page.leave.connect(lambda: self.show_page(0))
                return page
        else:
            from .app_settings_page import AppSettingsPage as Page
        w = self.made[page] = Page(self.studio)
        if hasattr(w, "partChanged"):                           # another transport in the bar, or a page inside it that stands alone
            w.partChanged.connect(self._ask_page)
        old = self.stack.widget(page)
        self.stack.removeWidget(old)
        old.deleteLater()
        self.stack.insertWidget(page, w)
        theme.keyboard_focus(w)

    def prepare(self, say=lambda text: None):
        """Everything at the start, behind the start picture, so that no page builds itself before the player's eyes. The web engine must come
        before the window is shown in any case: Qt makes the whole window anew for it."""
        say(tr("Pages…"))
        for page in range(FRETBOARD_PAGE, PAGE_COUNT):
            self._make(page)
            QCoreApplication.processEvents()
        if tab_view.available():
            say(tr("Tabs and instruments…"))
            self.made[TABS_PAGE].prepare()
            self._wait_for(lambda: self.made[TABS_PAGE].player.view.sounds, 8)

    @staticmethod
    def _wait_for(done, seconds):
        until = time.monotonic() + seconds
        while not done() and time.monotonic() < until:
            QCoreApplication.processEvents()
            time.sleep(.005)                                  # waiting for events with Qt has no end when none come

    def _check_for_update(self):
        """One quiet background check; the button appears only if there is something newer."""
        job = Job(0, lambda _progress: update_check.latest_newer(__version__), self)
        job.signals.done.connect(self._update_found)
        job.start()

    def _update_found(self, _job_id, tag):
        if tag:
            self.update_tag = tag
            self._show_update()
            self.update_link.show()

    def _show_update(self):
        if self.update_tag:
            text = tr("{version} available", version=self.update_tag)
            self.update_link.setText("" if self.collapsed else " " + text)
            self.update_link.setToolTip(text + ". " + tr("Open the latest release on GitHub"))

    def report_problem(self, title=""):
        from .report_dialog import ReportDialog
        ReportDialog(self.editor_page, self, title).exec()

    def show_whats_new(self):
        WhatsNew(self).exec()

    def _pedal_busy(self, busy: bool):
        """While the pedal is being written nothing else may talk to it, and the Editor would explain its state wrongly."""
        self.og.official.right.setEnabled(not busy)
        editor = self.nav_buttons[EDITOR_PAGE]
        editor.setEnabled(not busy)
        editor.setToolTip(tr("Wait until the pedal update is finished") if busy else "")
        self.last_minutes.set_blocked(busy)
        self.editor_page.set_blocked(busy)
        for page in (TABS_PAGE, PRACTICE_PAGE, FRETBOARD_PAGE, FX_PAGE):       # they use the pedal's sound card
            self.nav_buttons[page].setEnabled(not busy)
        self.pedal_nav.setEnabled(not busy)                                       # ... or its settings
        self._share_pedal()

    def _dry_guitar(self, busy: bool):
        self.dry_busy = busy
        self._share_pedal()

    def _share_pedal(self):
        """The bar below every page has the tuner, the drums and MASTER, so the app stays connected. Only one part of it can have the pedal's port:
        the Update page and an exercise that is being marked open it themselves."""
        self.editor_page.want_connection(SOUND_BAR, self.stack.currentIndex() != UPDATE_PAGE and not self.dry_busy)

    def _install_file(self, path):
        self.update_page.set_package(path)
        self.show_page(UPDATE_PAGE)

    def resizeEvent(self, e):
        super().resizeEvent(e)
        if hasattr(self, "collapsed") and not self.settings.contains("sidebar/collapsed") and self.collapsed != (self.width() < AUTO_NARROW):
            self.set_collapsed(not self.collapsed)

    def _update_pedal(self, path):
        self.show_page(UPDATE_PAGE)
        self.update_page.install_when_ready(path)

    def show_page(self, i):
        hidden = i == STOCK_PAGE and not SHOW_STOCK_MODS     # also a page remembered from an older version
        i = i if 0 <= i < self.stack.count() and not hidden else 0
        i = FRETBOARD_PAGE if i == THEORY_PAGE else i
        self._make(i)
        self.stack.setCurrentIndex(i)
        self._share_pedal()
        self.sound_bar.beat_panel.hide()
        self.sound_bar.volumes.hide()
        self.learn_bar.setVisible(i in LEARN_PAGES)
        if i in LEARN_PAGES:
            self.learn_page = i
            self.settings.setValue("learn_page", i)
        firmware = i in FIRMWARE_PAGES
        self.pedal_head.setVisible(firmware or i == PEDAL_PAGE)
        self.pedal_title.setText(tr("Firmware") if firmware else tr("Pedal"))
        self.firmware_box.setVisible(firmware)
        for w in (self.pedal_dot, self.pedal_state):
            w.setVisible(i != UPDATE_PAGE)                               # that page has the port and says itself what it found
        self.pedal_menu.setVisible(i == PEDAL_PAGE)
        self.pedal_menu.mark(self.pedal_part)
        self.settings_head.setVisible(i == SETTINGS_PAGE)
        self.settings_menu.setVisible(i == SETTINGS_PAGE)
        self.settings_menu.mark(self.settings_part)
        if i in (PEDAL_PAGE, SETTINGS_PAGE):
            self.made[i].show_part(self.pedal_part if i == PEDAL_PAGE else self.settings_part)
        self._ask_page()
        self.banner.setVisible(self.valeton_parts is None and i in BUILD_PAGES)
        self._mark_menu(i)
        self.settings.setValue("page", i)

    def _ask_page(self):
        """What the page shown now puts into the bar (`transport`), and whether it is one song or exercise that needs no choice above it (`alone`)."""
        page = self.stack.currentWidget()
        self.sound_bar.set_page(page.transport() if hasattr(page, "transport") else None)
        self.learn_bar.setVisible(self.stack.currentIndex() in LEARN_PAGES and not (hasattr(page, "alone") and page.alone()))

    def _mark_menu(self, i):
        """Lights the menu's entry of page `i`, Home's if that entry was taken out. A page that shares an entry is marked above it too."""
        entry = self.learn_btn if i in LEARN_PAGES else self.firmware_btn if i in FIRMWARE_PAGES else self.pedal_nav if i == PEDAL_PAGE else self.nav_buttons[i]
        (self.nav_buttons[HOME_PAGE] if entry.isHidden() else entry).setChecked(True)
        if i in LEARN_PAGES or i in FIRMWARE_PAGES:
            self.nav_buttons[0 if i == KIT_PAGE else i].setChecked(True)

    # ---- where other pages send the player
    def show_effects(self):
        self.show_page(EDITOR_PAGE)

    def show_tabs(self):
        self.show_page(TABS_PAGE)

    def show_learning(self):
        self.show_page(self.learn_page)

    def show_progress(self):
        self.show_page(PROGRESS_PAGE)

    def show_builder(self):
        self.show_page(FX_PAGE)

    def show_pedal(self):
        self.show_part("sound")

    def install_page(self) -> int:
        """Where the way to OpenGP100 on the pedal goes on: a file has to be made before it can be installed."""
        made = self.settings.value("last_package", "", str)
        return UPDATE_PAGE if made and Path(made).is_file() else 0

    def back_up(self):
        self.show_page(UPDATE_PAGE)
        self.update_page.backup()

    def open_effect(self, entry):
        self.made[FX_PAGE].open_entry(entry)

    def practise_again(self, entry: dict):
        """A line of the history: the same exercise, or the same part of the same song."""
        if entry.get("kind") == "exercise" and entry["id"] in BY_ID:
            self.show_page(PRACTICE_PAGE)
            self.studio.practise.emit(entry["id"], entry.get("root", ""))
        else:
            self.show_page(TABS_PAGE)
            self.made[TABS_PAGE].open_again(entry)

    def show_in_menu(self, key: str, on: bool):
        """One of MENU_CHOICES put into the menu or taken out."""
        self.settings.setValue(key, on)
        self.menu_choices[key].setVisible(on)
        if key == FX_IN_MENU and FX_PAGE in self.made:
            self.made[FX_PAGE].set_in_menu(on)
        if SETTINGS_PAGE in self.made:                                  # taken out in the menu itself
            self.made[SETTINGS_PAGE].menu_boxes[key].setChecked(on)
        self._mark_menu(self.stack.currentIndex())

    def set_menu_order(self, order: list):
        """The movable pages of the menu, from the top."""
        self.menu_order = menu_order.clean(order, MOVABLE)
        self.settings.setValue(menu_order.ORDER, ",".join(self.menu_order))
        self._place_menu()

    def reset_menu(self):
        """Every page in the menu, in the order the app comes with."""
        self.set_menu_order(list(MOVABLE))
        self.settings.remove(menu_order.ORDER)
        for key in MENU_CHOICES:
            self.show_in_menu(key, True)
        if SETTINGS_PAGE in self.made:
            self.made[SETTINGS_PAGE].menu_rows.set_order(self.menu_order)

    def _place_menu(self):
        lay = self.side.layout()
        buttons = [self.nav_buttons[HOME_PAGE], *(self.menu_choices[key] for key in self.menu_order)]
        first = lay.indexOf(buttons[0])
        for i, b in enumerate(buttons[1:], first + 1):
            lay.removeWidget(b)
            lay.insertWidget(i, b)
        for above, below in zip(buttons, [*buttons[1:], self.firmware_btn]):
            QWidget.setTabOrder(above, below)                           # the Tab key goes down the menu as it is seen

    def _menu_of(self, button, at):
        """The right button on a place of the menu."""
        menu = self.nav_menu = Menu(self)
        for key, entry in self.menu_choices.items():
            if entry is button:
                menu.addAction(tr("Hide “{name}”", name=button.text()), lambda key=key: self.show_in_menu(key, False))
        menu.addAction(tr("Customize menu…"), self.customize_menu)
        menu.popup(button.mapToGlobal(at))

    def customize_menu(self):
        self.show_settings("menu")

    # ---- the user's own official Valeton firmware
    def _refresh_valeton(self):
        ok = self.valeton_parts is not None
        self.banner.setVisible(not ok and self.stack.currentIndex() in BUILD_PAGES)
        self.og.official.say(self.profile.name if ok else tr("GP-100 Firmware V2.1 from Valeton's website. Needed only once"), ok, tr("Change…") if ok else tr("Select file…"))
        if not ok:
            self.banner_text.setText(tr("You need the official GP-100 Firmware V2.1 update file from Valeton's website. It "
                                        "stays on this computer."))
            self.banner_help.setToolTip(
                "<div style='width:300px'>" + tr(
                    "To protect your pedal, this app only builds on top of the unmodified official update file "
                    "(GP-100 Firmware V2.1 from Valeton's website). Other versions or modified files are refused. Valeton's files are "
                    "never included in this app.") + "</div>")
        self.og.refresh()
        if self.stack.currentIndex() == KIT_PAGE:
            self.stack.currentWidget().load()
        self.stock.refresh()
        self.update_page.refresh()

    def pick_valeton(self):
        p, _ = QFileDialog.getOpenFileName(self, tr("Official {name}", name=self.profile.name), self.settings.value("valeton_dir", ""),
                                           tr("Firmware") + " (*.bin);;" + tr("All files") + " (*)")
        if p:
            self.set_valeton(p)

    def set_valeton(self, path):
        try:
            self.valeton_parts = valeton.import_official(path, self.valeton_dir, self.profile)
        except valeton.NotOfficialError as e:
            QMessageBox.warning(self, tr("Wrong firmware file"), str(e))
            return
        except OSError as e:
            QMessageBox.warning(self, tr("Could not read the file"), str(e))
            return
        self.settings.setValue("valeton_dir", str(Path(path).parent))
        self._refresh_valeton()

    # ---- drag and drop: what a file is for depends on its kind and on the visible page
    @staticmethod
    def _dropped(e) -> list:
        """The files and folders of this computer that are being dragged (a link from a browser is not one)."""
        return [Path(u.toLocalFile()) for u in e.mimeData().urls() if u.isLocalFile() and Path(u.toLocalFile()).exists()]

    def dragEnterEvent(self, e):
        if self._dropped(e) and not self.update_page.busy:
            e.acceptProposedAction()

    def dropEvent(self, e):
        paths = self._dropped(e)
        if paths and not self.update_page.busy:
            self.drop_files(paths)

    def drop_files(self, paths):
        page, first = self.stack.currentWidget(), paths[0]
        kind = first.suffix.lower()
        songs = [p for p in paths if p.suffix.lower() in TAB_FILES]
        if songs:                                             # a song belongs to one page only, whichever is open
            self.show_page(TABS_PAGE)
            self.made[TABS_PAGE].add_files(songs)
            return
        if page is self.editor_page:
            if not page.drop_file(first):
                self._not_here(first, tr("The Editor takes presets (.ogpreset, .prst), NAM captures (.nam) and cabinet IRs (.wav)."))
        elif kind == ".bin":
            self._drop_bin(first)
        elif page is self.update_page:
            self._not_here(first, tr("Update pedal takes firmware files (.bin). To put back a backup, click Restore…"))
        elif kind == ".prst" and page is self.og:
            page.add_preset_files([str(p) for p in paths if p.suffix.lower() == ".prst"])
        elif first.is_dir() or kind in IMAGE_EXT | VIDEO_EXT:
            page.media.set_media(str(first))
        else:
            self._not_here(first, tr("This page takes presets (.prst), a GIF, video or image for the boot animation, and the official "
                                     "firmware file (.bin)."))

    def _not_here(self, path, text):
        QMessageBox.information(self, tr("This file cannot be used here"), f"{path.name}\n\n{text}")

    def _drop_bin(self, path):
        """The official file and the ones made here have the same ending and the same size: look inside."""
        try:
            data = path.read_bytes()
        except OSError as e:
            QMessageBox.warning(self, tr("Could not read the file"), str(e))
            return
        if hashlib.sha256(data).hexdigest() == self.profile.sha256:
            self.set_valeton(str(path))
            return
        try:
            ours = bool(update_file.split_schema(update_file.section0_of(data))[1])
        except (ValueError, KeyError, IndexError, TypeError, struct.error):          # not a firmware file at all
            ours = False
        if self.stack.currentWidget() is self.update_page and (ours or self.valeton_parts is not None):
            self.update_page.set_package(path)
        elif ours:
            self._not_here(path, tr("This is a finished OpenGP100 firmware. Drop it on the Update pedal page to install it."))
        else:
            self.set_valeton(str(path))                       # explains itself when it is not the official file

    def _resume_guitar(self):
        if not self.editor_page.blocked and self.studio.place.resume():          # blocked: the pedal is being updated
            self.guitar_timer.stop()

    def closeEvent(self, e):
        if self.update_page.busy:                             # closing now would interrupt writing to the pedal
            QMessageBox.warning(self, tr("The pedal is being updated"), tr("Wait until the operation is finished before closing."))
            e.ignore()
            return
        if not self._may_lose_edits():
            e.ignore()
            return
        self.last_minutes.close()
        self.settings.setValue("window/geometry", self.saveGeometry())
        self.studio.close()
        self.og.media.cancel()                                # nobody waits for these results any more
        self.stock.media.cancel()
        super().closeEvent(e)

    def close_tabs(self):
        """The web engine crashes the program at its end if its page is still there."""
        player = getattr(self.made.get(TABS_PAGE), "player", None)
        if player is not None:
            player.view.close_page()
            QCoreApplication.sendPostedEvents(None, QEvent.DeferredDelete)

    def _may_lose_edits(self) -> bool:
        """Ask about preset changes that are not saved. "Save" closes the window later, once the pedal has said that it saved them."""
        page = self.editor_page
        if not page.unsaved():
            return True
        box = QMessageBox(QMessageBox.Question, tr("Unsaved changes"),
                          tr("Preset {slot} has changes that are not saved on the pedal. They are lost when you change "
                             "the preset or switch the pedal off.", slot=page.slot_badge.text()),
                          QMessageBox.Save | QMessageBox.Discard | QMessageBox.Cancel, self)
        box.button(QMessageBox.Discard).setText(tr("Close without saving"))
        answer = box.exec()
        if answer == QMessageBox.Save:
            page.save_and(self.close)
        return answer == QMessageBox.Discard


def reopen(between=lambda: None) -> bool:
    """Close the window and open a new one while the program goes on: as after a new start, but much faster. For the lab, which starts every test
    like that. between() runs while there is no window (the lab empties the settings then). False = the player stayed (unsaved changes).
    The theme and the language stay. Call it from the main event loop, with no dialog open."""
    global _window
    app, old, reporter = QApplication.instance(), _window, _window.reporter
    ends = app.quitOnLastWindowClosed()
    app.setQuitOnLastWindowClosed(False)
    try:
        if not old.close():
            return False
        QThreadPool.globalInstance().waitForDone()
        old.editor_page.shutdown()                     # what the end of the application does otherwise
        old.close_tabs()
        old.deleteLater()
        _window = None
        del old
        QCoreApplication.sendPostedEvents(None, QEvent.DeferredDelete)
        gc.collect()
        between()
        w = _window = MainWindow()
        w.reporter = reporter
        reporter.report_problem = w.report_problem
        w.prepare()
        w.show()
    finally:
        app.setQuitOnLastWindowClosed(ends)
    return True


def run(argv=None):
    global _ARGV, _window
    argv = list(argv or sys.argv)
    selftest = "--selftest" in argv
    _ARGV = [a for a in argv if a != "--selftest"]        # Qt keeps pointers into argv: it must outlive the app
    QCoreApplication.setAttribute(Qt.AA_ShareOpenGLContexts)     # the Tabs page's web engine needs it before the application exists
    tabs_check = selftest and bool(os.environ.get("GP100_SELFTEST_TABS"))
    if tabs_check and web_engine.packaged():           # the real download, as the button on the Tabs page does it (in a copy of the app)
        web_engine.install()
        video_support.install()
    tab_view.prepare()
    scaled = not selftest and scale.before()
    app = QApplication(_ARGV)
    collect_garbage_here(app)
    if scaled:
        scale.after(app)
    translator = QTranslator(app)                      # Qt's own buttons: Cancel, Save, Yes
    if language() != "en" and translator.load(f"qtbase_{language()}", QLibraryInfo.path(QLibraryInfo.TranslationsPath)):
        app.installTranslator(translator)
    reporter = ErrorReporter()
    if not selftest:                                   # the self-test has nobody to click a message away: it must just fail
        reporter.install()
    pictures = tempfile.TemporaryDirectory(prefix="gp100mods-theme-")      # the style's small icons, needed until the app ends
    theme.apply(app, Path(pictures.name), app_settings().value("theme", theme.DEFAULT_THEME, str))
    tips.Tips(app)
    app.setDesktopFileName("GP100FirmwareBuilder")   # Wayland matches the icon through the .desktop file of this name
    app.setWindowIcon(app_icon())                      # every window and dialog inherits it
    splash = None
    if not selftest:
        splash = StartPicture()
        splash.show()
        app.processEvents()
    news = not selftest and news_waiting(app_settings())         # asked before the window writes its own settings
    w = _window = MainWindow()
    w.reporter = reporter
    reporter.report_problem = w.report_problem
    if not selftest:
        w.prepare(splash.say)
    w.show()
    if splash:
        splash.finish(w)
    if news:
        QTimer.singleShot(500, w, w.show_whats_new)
    if selftest:                                       # used by the packaging CI: window builds, encoder imports, exit 0
        import imageio_ffmpeg
        if video_support.available():                  # the packages come without it; the check with the downloads has it
            video_support.prepare()
            print(f"video support ok: ffmpeg {imageio_ffmpeg.get_ffmpeg_version()}")
        pedal.updater()                                # the USB updater (and its MIDI library) must be packaged
        if sys.platform == "darwin":
            import rtmidi                              # noqa: F401
        for fw in w.firmwares:                         # every bundled firmware must be present and match its checksum
            fw.load()
        if sys.platform == "win32" and web_engine.packaged() and not (web_engine.folder() / "PySide6/resources/icudtl.dat").is_file():
            print("icudtl.dat MISSING: the app would crash with downloaded tab support")
            return 5
        print(f"selftest ok: {len(w.firmwares)} bundled firmware(s): " + ", ".join(f.id for f in w.firmwares))
        if not w.firmwares and os.environ.get("GP100_REQUIRE_FIRMWARE"):
            return 3
        from ..fxbuilder import audition
        print(f"audition: engine {'ok' if audition.available() else 'MISSING'}, sound output {'ok' if audition.audio_output_available() else 'MISSING'}")
        if os.environ.get("GP100_REQUIRE_AUDITION") and not (audition.available() and audition.audio_output_available()):
            return 4                                   # the packaging builds must ship the effect builder's audition
        if tabs_check:                                 # the engine must start and load the instruments
            w.prepare()
            player = w.made[TABS_PAGE].player if tab_view.available() else None
            if player:
                w._wait_for(lambda: player.view.sounds, 90)
            if not (player and player.view.sounds):
                print(f"tab support FAILED: {tab_view.PROBLEM or 'the instruments did not load'}")
                return 6
            print("tab support ok")
        QTimer.singleShot(300, app.quit)
    code = app.exec()
    # Tear down in Qt's order: window (and its movies/timers) first, the QApplication last.
    QThreadPool.globalInstance().waitForDone()
    w, _window = _window, None                         # reopen() may have made another one
    w.close()
    w.close_tabs()
    w.deleteLater()
    app.processEvents()
    audio.settle()                                     # what played a moment ago fades out
    del w
    reporter.remove()
    pictures.cleanup()
    return code


if __name__ == "__main__":
    sys.exit(run())
