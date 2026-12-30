"""The Editor's Riff, Spectrum and Power under the chain, its "⋯" menu, "New preset" and the switch beside an effect's name."""
import pytest

pytest.importorskip("PySide6")
from PySide6.QtCore import QPoint, Qt  # noqa: E402

from fake_og import make_record  # noqa: E402
from gp100mods.app import editor_page  # noqa: E402
from gp100mods.app.computer_sound import ComputerSound  # noqa: E402
from gp100mods.app.editor_page import EditorPage  # noqa: E402
from gp100mods.app.main import EDITOR_PAGE, MIN_SIZE  # noqa: E402
from gp100mods.editor import model  # noqa: E402
from test_editor_gui import page, page_with, qapp, wait_for  # noqa: E402,F401
from test_sound_bar import w  # noqa: E402,F401

MUFF = [(1, "EHX Big Muff '74", {})]


@pytest.fixture(autouse=True)
def with_sound(monkeypatch):
    monkeypatch.setattr(ComputerSound, "POSSIBLE", True)


@pytest.fixture
def new(qapp):                                                                  # noqa: F811
    p = page_with(qapp, MUFF, protocol=15)
    yield p
    p.shutdown()
    p.close()


def under_chain(p):
    return [p.riff_btn, p.spectrum_btn, p.power_line]


def menu_words(p, monkeypatch) -> list:
    seen = []
    monkeypatch.setattr(editor_page.Menu, "exec", lambda menu, *_: seen.extend(a.text() for a in menu.actions() if a.text()))
    p.more_btn.click()
    return seen


def test_riff_and_spectrum_stand_beside_power_and_are_not_in_the_menu(new, monkeypatch):
    buttons = under_chain(new)
    assert all(b.isVisible() for b in buttons)
    lefts = [b.mapTo(new, QPoint(0, 0)).x() for b in buttons]
    assert lefts == sorted(lefts) and len({b.mapTo(new, b.rect().center()).y() // 6 for b in buttons}) == 1
    words = menu_words(new, monkeypatch)
    assert "Save as…" in words and "Open a preset file…" in words and "Save this preset to a file…" in words and "Discard changes" in words
    assert not {"Riff", "Spectrum"} & set(words)


def test_no_riff_button_with_an_older_pedal_and_none_without_a_connection(page, qapp):   # noqa: F811
    assert page.protocol < editor_page.INPUT_PROTOCOL and page.riff_btn.isHidden() and page.spectrum_btn.isVisible()
    page.set_blocked(True)
    assert wait_for(lambda: not page.connected_ok, qapp)
    assert page.riff_btn.isHidden() and page.spectrum_btn.isHidden()


def test_no_buttons_where_the_computer_cannot_hear_the_pedal(monkeypatch, qapp):   # noqa: F811
    monkeypatch.setattr(ComputerSound, "POSSIBLE", False)
    p = page_with(qapp, MUFF, protocol=15)
    try:
        assert p.riff_btn.isHidden() and p.spectrum_btn.isHidden() and p.power_line.isVisible()
    finally:
        p.shutdown()
        p.close()


@pytest.mark.parametrize("size", [MIN_SIZE, (1280, 820)])
def test_riff_spectrum_and_power_open_together(w, size):                        # noqa: F811
    e = w.editor_page
    w.resize(MIN_SIZE) if size == MIN_SIZE else w.resize(*size)
    assert w.until(lambda: e.connected_ok)
    w.show_page(EDITOR_PAGE)
    assert w.until(lambda: e.spectrum_btn.isVisible() and e.patch is not None)
    e.protocol = editor_page.INPUT_PROTOCOL                                     # the window's fake pedal is older
    e.riff_btn.setEnabled(True)
    e._show_extras()
    e.power_line.setChecked(False)
    e.power_line.setChecked(True)
    w.until(lambda: False, .05)
    card = e.power.layout()
    assert e.power.isVisible() and card.direction() == card.Direction.LeftToRight and e.power.width() > 400     # alone: low and wide
    for b in (e.spectrum_btn, e.riff_btn):
        b.click()
    w.until(lambda: False, .2)
    assert all(x.isVisible() for x in (e.riff, e.spectrum, e.power)) and all(b.isChecked() for b in under_chain(e))
    assert card.direction() == card.Direction.TopToBottom                       # beside the frequencies: upright
    where = lambda x: x.mapTo(e, QPoint(0, 0))
    assert where(e.riff).y() < where(e.spectrum).y() and abs(where(e.spectrum).y() - where(e.power).y()) <= 2
    assert where(e.spectrum).x() + e.spectrum.width() <= where(e.power).x()
    for x in (e.riff, e.spectrum, e.power):
        assert x.width() >= x.minimumSizeHint().width(), x
    e.spectrum_btn.click()
    w.until(lambda: False, .05)
    assert e.riff.isVisible() and e.power.isVisible() and e.spectrum.isHidden() and card.direction() == card.Direction.LeftToRight
    e.riff_btn.click()
    e.power_line.setChecked(False)
    assert e.riff.isHidden() and e.power.isHidden()


def test_new_preset_with_every_slot_taken_says_so(qapp):                        # noqa: F811
    from fake_og import FakeOg
    fake = FakeOg()
    fake.stored = [make_record(f"P{i}", [(1, fake.cat.effects(1)[0].id, True, {})]) for i in range(len(fake.stored))]
    fake.record = bytearray(fake.stored[0])
    p = EditorPage(connector=fake.connector)
    p.resize(1200, 700)                                                         # narrower, the list is behind a button
    p.show()
    try:
        assert wait_for(lambda: p.patch is not None and p.names, qapp) and p.new_btn.isVisible()
        p.new_btn.click()
        assert wait_for(lambda: "All slots are used" in p.message.text(), qapp)
        assert p.position == 0 and p.patch.name == "P0"
    finally:
        p.shutdown()
        p.close()


def test_new_preset_goes_to_the_first_empty_slot(page, qapp):                   # noqa: F811
    page.fake.stored[1] = make_record("Empty", [])                              # as the pedal stores an unused slot
    page.resize(1200, 700)
    assert wait_for(lambda: page.new_btn.isVisible(), qapp)
    page.new_btn.click()
    assert wait_for(lambda: page.position == 1 and page.patch is not None and not page.patch.blocks, qapp)


def test_the_power_line_tells_the_share_and_opens_the_card(new, qapp):          # noqa: F811
    line = new.power_line
    line.setChecked(False)
    assert line.isVisible() and new.power.isHidden() and f"this preset: {new.power.percent_used}%" in line.toolTip()
    assert new.power.percent_used > 0 and "Click for the details" in line.toolTip() and line.accessibleName() == "Pedal power"
    before = new.power.percent_used
    new._insert_block(1, 3, new.cat.effects(3)[0].index)
    assert wait_for(lambda: len(new.patch.blocks) == 2 and new.power.percent_used > before, qapp)
    assert f"this preset: {new.power.percent_used}%" in line.toolTip()
    line.grab()                                                                 # it paints
    line.click()
    assert line.isChecked() and new.power.isVisible()
    line.click()
    assert new.power.isHidden()


def test_the_switch_beside_the_name_follows_the_pedals_footswitch(new, qapp):   # noqa: F811
    tile, switch = new.chain.tiles[0], new.on_switch
    assert switch.isVisible() and switch.isChecked() and switch.accessibleName() == "Effect on"
    flag = model.BLOCK_START + model.BLOCK_SIZE * new.patch.blocks[0].id + 1
    for on in (False, True):
        new.fake.record[flag] ^= 1
        assert wait_for(lambda: tile.switch.isChecked() == on == switch.isChecked(), qapp, 2000)
    switch.click()                                                              # and the other way round
    assert wait_for(lambda: not new.fake.record[flag] & 1, qapp) and not tile.switch.isChecked() and not switch.isChecked()
    assert switch.focusPolicy() == Qt.TabFocus
