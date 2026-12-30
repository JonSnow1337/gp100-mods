"""The short list under the effect's name, and the looks all lists and menus share."""
import pytest

pytest.importorskip("PySide6")
from PySide6.QtCore import Qt  # noqa: E402
from PySide6.QtTest import QTest  # noqa: E402

from gp100mods.app.effect_list import NOW, PLACE  # noqa: E402
from test_editor_gui import page_with, qapp, wait_for  # noqa: E402,F401


@pytest.fixture
def page(qapp):                                                          # noqa: F811
    p = page_with(qapp, [(1, "Klon Centaur", {})], size=(1200, 760))
    yield p
    p.shutdown()
    p.close()


def entries(picker):
    return [picker.effects.item(i) for i in range(picker.effects.count()) if picker.effects.item(i).data(PLACE)]


def test_a_click_on_the_name_opens_the_effects_own_group_and_one_click_changes_it(page, qapp):     # noqa: F811
    page.effect_combo.showPopup()
    picker = page.picker
    listed = entries(picker)
    assert picker.isVisible() and picker.height() <= page.window().height()
    assert [i.text() for i in listed if i.data(NOW)] == ["Klon Centaur"] == [picker.effects.currentItem().text()]
    assert {i.data(PLACE)[0] for i in listed} <= {0, 1} and len(listed) > 10
    other = next(i for i in listed if i.text() == "ProCo RAT")
    picker.effects.scrollToItem(other)
    QTest.mouseClick(picker.effects.viewport(), Qt.LeftButton, pos=picker.effects.visualItemRect(other).center())
    assert wait_for(lambda: page.patch.blocks[0].effect.name == "ProCo RAT", qapp)


def test_typing_looks_through_all_groups_and_enter_takes_the_best(page, qapp):                       # noqa: F811
    page.effect_combo.showPopup()
    picker = page.picker
    QTest.keyClicks(picker.search, "phase 90")
    assert picker.effects.currentItem().text() == "MXR Phase 90"
    QTest.keyClick(picker.search, Qt.Key_Return)
    assert wait_for(lambda: page.patch.blocks[0].effect.name == "MXR Phase 90", qapp)


def test_nothing_found_changes_nothing(page):
    page.effect_combo.showPopup()
    page.picker.search.setText("qqqqqqqq")
    if not entries(page.picker):
        QTest.keyClick(page.picker.search, Qt.Key_Return)
    assert page.patch.blocks[0].effect.name == "Klon Centaur"
    page.picker.close()


def test_all_effects_opens_the_big_window(page, monkeypatch):
    opened = []
    monkeypatch.setattr(type(page), "_browse_effects", lambda self: opened.append(1))
    page.effect_combo.showPopup()
    page.picker.all_btn.click()
    assert opened == [1]


def test_a_box_never_opens_a_list_as_high_as_the_window(qapp):                                       # noqa: F811
    from gp100mods.app.widgets import NoWheelComboBox
    box = NoWheelComboBox()
    box.setStyleSheet("font-size: 30px")
    box.addItems([f"Entry {i}" for i in range(60)])
    box.show()
    box.showPopup()
    assert box.view().sizeHintForRow(0) == 32 and box.view().window().height() <= 32 * box.ROWS + 20
    box.hidePopup()
    box.close()
