"""The Editor tab against a fake pedal (offscreen Qt)."""
import struct
import time

import pytest
from PySide6.QtWidgets import QApplication, QMessageBox

from fake_og import FakeOg, make_record
from gp100mods.app.editor_page import EditorPage
from gp100mods.editor import model


@pytest.fixture(scope="module")
def qapp():
    return QApplication.instance() or QApplication([])


def wait_for(cond, qapp, ms=4000):
    end = time.time() + ms / 1000
    while time.time() < end:
        qapp.processEvents()
        if cond():
            return True
        time.sleep(0.01)
    return False


@pytest.fixture
def page(qapp):
    fake = FakeOg()
    p = EditorPage(connector=fake.connector)
    p.fake = fake
    p.show()
    assert wait_for(lambda: p.patch is not None and p.names, qapp)
    yield p
    p.shutdown()
    p.close()


def value(fake, block_id, slot):
    return struct.unpack_from("<f", fake.record, model.BLOCK_START + model.BLOCK_SIZE * block_id + 8 + 4 * slot)[0]


def test_shows_preset_chain_and_firmware_names(page):
    assert page.patch.name == "WAH" and [b.effect.name for b in page.patch.blocks][0] == "Muff"
    assert page.title.text() == "Editor: WAH"
    assert list(page.knobs) == [0, 1, 2] and [k.name for k in page.knobs.values()] == ["Sustain", "Tone", "Volume"]
    assert page.names[0] == "WAH" and page.preset_list.count() == 99
    assert not page.save_btn.isEnabled()


def test_knob_change_reaches_pedal_once_merged(page, qapp):
    n = len(page.fake.calls)
    for v in (60, 61, 62, 63, 64):                      # a fast drag: only the newest value has to arrive
        page.knobs[0]._user_set(v)
    assert wait_for(lambda: value(page.fake, 0, 0) == 64.0, qapp)
    sent = [c for c in page.fake.calls[n:] if c[0] == 0x4F470020]
    assert 1 <= len(sent) <= 5
    assert page.modified and page.save_btn.isEnabled()


def test_typed_value_and_clamp(page, qapp):
    k = page.knobs[1]
    k.start_typing(); k._edit.setText("77"); k._edit.editingFinished.emit()
    assert wait_for(lambda: value(page.fake, 0, 1) == 77.0, qapp)
    k._user_set(500)                                     # the knob itself never goes outside the range
    assert k.value() == 99.0


def test_switch_and_effect_change(page, qapp):
    page.chain.tiles[0].switch.click()
    assert wait_for(lambda: page.fake.record[model.BLOCK_START + 1] & 1 == 0, qapp)
    other = next(i for i in range(page.effect_combo.count()) if page.effect_combo.itemText(i) == "Fuzz Face") \
        if any(page.effect_combo.itemText(i) == "Fuzz Face" for i in range(page.effect_combo.count())) else 0
    page.effect_combo.setCurrentIndex(other); page.effect_combo.activated.emit(other)
    assert wait_for(lambda: page.patch.blocks[0].effect.index == page.effect_combo.itemData(other), qapp)


def test_save_and_discard(page, qapp):
    page.knobs[0]._user_set(10)
    assert wait_for(lambda: page.fake.modified, qapp)
    page.discard_btn.click()
    assert wait_for(lambda: not page.modified and value(page.fake, 0, 0) == 99.0, qapp)
    assert page.knobs[0].value() == 99.0
    page.knobs[0]._user_set(12)
    assert wait_for(lambda: page.fake.modified, qapp)
    page.save_btn.click()
    assert wait_for(lambda: not page.modified and struct.unpack_from("<f", page.fake.stored[0], model.BLOCK_START + 8)[0] == 12.0, qapp)


def test_switching_presets_asks_first(page, qapp, monkeypatch):
    page.fake.stored[1] = make_record("Other", [(1, page.fake.cat.effects(1)[0].id, True, {})])
    page.knobs[0]._user_set(5)
    assert wait_for(lambda: page.modified, qapp)
    monkeypatch.setattr(QMessageBox, "exec", lambda self: QMessageBox.Cancel)
    page._preset_clicked(page.preset_list.item(1))
    qapp.processEvents()
    assert page.position == 0 and page.modified
    monkeypatch.setattr(QMessageBox, "exec", lambda self: QMessageBox.Discard)
    page._preset_clicked(page.preset_list.item(1))
    assert wait_for(lambda: page.patch.name == "Other" and not page.modified, qapp)


def test_old_firmware_and_stock_are_explained(qapp):
    def timeout():
        class Dead:
            def exchange(self, *a): raise TimeoutError()
        from gp100mods.editor.protocol import Client
        return Client(Dead()), lambda: None
    p = EditorPage(connector=timeout)
    p.show()
    assert wait_for(lambda: "0.3.4" in p.message.text(), qapp)
    assert not p.save_btn.isEnabled() and p.connect_btn.isVisible()
    p.shutdown()

    def stock():
        raise ConnectionError("The pedal runs Valeton's firmware. Live editing needs OpenGP100.")
    p2 = EditorPage(connector=stock)
    p2.show()
    assert wait_for(lambda: "Valeton" in p2.message.text(), qapp)
    p2.shutdown()


# ------------------------------------------------------------------ round 2: chain editing, expression, connecting
def names(page):
    return [b.effect.name for b in page.patch.blocks]


def test_tiles_have_pictures(page):
    assert all(t.picture is not None and not t.picture.isNull() for t in page.chain.tiles)


def test_add_remove_move_blocks(page, qapp):
    cat = page.cat
    page._insert_block(1, 3, cat.effects(3)[0].index)
    assert wait_for(lambda: len(page.patch.blocks) == 3, qapp)
    assert page.selected == 1 and page.modified
    order = names(page)
    page._move_block(1, 0)
    assert wait_for(lambda: names(page) != order, qapp)
    assert names(page)[0] == order[1] and page.selected == 0
    page.chain.moveRequested.emit(0, 2)                                   # what a drag and drop sends
    assert wait_for(lambda: names(page)[2] == order[1], qapp)
    page._remove_block(2)
    assert wait_for(lambda: len(page.patch.blocks) == 2, qapp)


def test_chain_full_is_explained(page, qapp):
    for _ in range(6):
        page._insert_block(0, 1, page.cat.effects(1)[0].index)
        wait_for(lambda: False, qapp, 80)
    assert wait_for(lambda: len(page.patch.blocks) == 8, qapp)
    page._insert_block(0, 1, page.cat.effects(1)[0].index)
    assert wait_for(lambda: "at most 8" in page.message.text(), qapp)


def test_cpu_limit_is_explained(page, qapp):
    page.fake.cpu_limit = 2
    page._insert_block(0, 1, page.cat.effects(1)[0].index)
    assert wait_for(lambda: "processing power" in page.message.text(), qapp)
    assert len(page.patch.blocks) == 2


def test_expression_link_heel_toe_and_clear(page, qapp):
    block = page.patch.blocks[0]
    param = block.effect.params[0]
    page._expression_toggled(block, param, True)
    assert wait_for(lambda: page.patch.expression is not None, qapp)
    assert page.patch.expression.parameter == param.index and page.exp_row.isVisibleTo(page)
    assert page.chain.tiles[0].exp
    page.exp_knobs[0]._user_set(param.min + 10)
    assert wait_for(lambda: page.fake.record[model.EXP_START + 4:model.EXP_START + 8] == struct.pack("<f", param.min + 10), qapp)
    page._expression_toggled(block, param, False)
    assert wait_for(lambda: page.patch.expression is None, qapp)
    assert not page.exp_row.isVisibleTo(page)


def test_empty_slot_can_be_started(page, qapp):
    page._recall.emit(5)                                                  # a slot that holds nothing
    assert wait_for(lambda: page.patch is None and page.position == 5, qapp)
    assert page.empty_btn.isVisibleTo(page)
    page.empty_btn.click()
    assert wait_for(lambda: page.patch is not None and page.patch.blocks == [], qapp)
    page._insert_block(0, 1, page.cat.effects(1)[0].index)
    assert wait_for(lambda: len(page.patch.blocks) == 1, qapp)


def test_old_firmware_gets_a_hint(qapp):
    fake = FakeOg(); fake.protocol = 1
    p = EditorPage(connector=fake.connector); p.show()
    try:
        assert wait_for(lambda: p.patch is not None, qapp)
        p._insert_block(0, 1, 0)
        assert "0.3.6" in p.message.text()
        assert not any(c[0] == 0x4F470031 for c in fake.calls)
    finally:
        p.shutdown(); p.close()


def test_keeps_looking_until_the_pedal_appears(qapp, monkeypatch):
    from gp100mods.app import editor_page, editor_worker
    monkeypatch.setattr(editor_page, "RETRY_MS", 60)
    fake, tries = FakeOg(), []

    def connector():
        tries.append(1)
        if len(tries) < 3:
            raise editor_worker.NotReady("No pedal found.")
        return fake.connector()
    p = EditorPage(connector=connector)
    p.retry_timer.setInterval(60)
    p.show()
    try:
        assert wait_for(lambda: p.patch is not None, qapp)
        assert len(tries) == 3 and p.connected_ok
    finally:
        p.shutdown(); p.close()


def test_a_real_problem_stops_the_retries(qapp):
    from gp100mods.app import editor_worker
    tries = []

    def connector():
        tries.append(1)
        raise editor_worker.Unavailable("The pedal runs Valeton's firmware.")
    p = EditorPage(connector=connector)
    p.retry_timer.setInterval(40)
    p.show()
    try:
        assert wait_for(lambda: "Valeton" in p.message.text(), qapp)
        wait_for(lambda: False, qapp, 300)
        assert len(tries) == 1
        p.connect_btn.click()
        assert wait_for(lambda: len(tries) == 2, qapp)
    finally:
        p.shutdown(); p.close()


def test_window_stays_responsive_while_connecting(qapp):
    fake, ticks = FakeOg(), []

    def slow():
        time.sleep(0.6)
        return fake.connector()
    p = EditorPage(connector=slow)
    p.show()
    try:
        end = time.time() + 0.5
        while time.time() < end:
            qapp.processEvents(); ticks.append(1); time.sleep(0.005)
        assert len(ticks) > 40            # the event loop kept running while the pedal was being opened
        assert wait_for(lambda: p.patch is not None, qapp)
    finally:
        p.shutdown(); p.close()


def test_plus_tile_click_opens_the_picker_and_adds(page, qapp, monkeypatch):
    from PySide6.QtCore import QPoint, Qt
    from PySide6.QtTest import QTest
    from PySide6.QtWidgets import QDialog
    from gp100mods.app import editor_page
    from gp100mods.app.editor_widgets import AddTile
    add = next(w for w in page.chain.findChildren(AddTile))
    seen = {}

    def fake_exec(self):
        seen["groups"] = [self.groups.item(i).text() for i in range(self.groups.count())]
        self.groups.setCurrentRow(1)
        self.effects.setCurrentRow(0)
        self._accept()
        return QDialog.Accepted
    monkeypatch.setattr(editor_page.AddEffectDialog, "exec", fake_exec)
    QTest.mouseClick(add, Qt.LeftButton, Qt.NoModifier, QPoint(30, 30))      # a real click, not a direct call
    assert wait_for(lambda: len(page.patch.blocks) == 3, qapp)
    assert len(seen["groups"]) >= 5 and "Distortion" in seen["groups"][1]


def test_expression_button_menu_links_a_knob(page, qapp):
    block = page.patch.blocks[0]
    page._expression_toggled(block, block.effect.params[1], True)
    assert wait_for(lambda: page.patch.expression and page.patch.expression.parameter == block.effect.params[1].index, qapp)
    assert page.exp_btn.isEnabled()


def test_rename_level_and_tempo(page, qapp):
    assert page.fields_row.isVisibleTo(page) and page.name_edit.text() == "WAH"
    page.name_edit.setText("My Tone")
    page.name_edit.textEdited.emit("My Tone")
    page.level_spin.setValue(70)
    assert wait_for(lambda: bytes(page.fake.record[2:9]) == b"My Tone", qapp)
    assert wait_for(lambda: struct.unpack_from("<HH", page.fake.record, 0x272) == (120, 70), qapp)
    assert page.modified and page.title.text() == "Editor: My Tone"
    page.tempo_spin.setValue(90)
    assert wait_for(lambda: struct.unpack_from("<HH", page.fake.record, 0x272)[0] == 90, qapp)
    assert wait_for(lambda: page.preset_list.item(0).text().endswith("My Tone"), qapp)


def test_empty_slot_can_be_started_and_named(page, qapp):
    page._recall.emit(5)
    assert wait_for(lambda: page.patch is None and page.position == 5, qapp)
    page.empty_btn.click()
    assert wait_for(lambda: page.patch is not None, qapp)
    page.name_edit.setText("Fresh")
    page.name_edit.textEdited.emit("Fresh")
    assert wait_for(lambda: bytes(page.fake.record[2:7]) == b"Fresh", qapp)


def test_older_pedal_cannot_rename(qapp):
    fake = FakeOg(); fake.protocol = 2
    p = EditorPage(connector=fake.connector); p.show()
    try:
        assert wait_for(lambda: p.patch is not None, qapp)
        assert not p.fields_row.isEnabled() and "0.3.6" in p.message.text()
    finally:
        p.shutdown(); p.close()


def test_hiding_the_tab_while_connecting_gives_the_port_back(qapp):
    fake, closed = FakeOg(), []

    def slow():
        time.sleep(0.5)
        client, _ = fake.connector()
        return client, lambda: closed.append(1)
    p = EditorPage(connector=slow)
    p.show()
    try:
        wait_for(lambda: p.trying, qapp, 1000)
        p.hide()                                           # the user switched to another tab while it was connecting
        assert wait_for(lambda: closed == [1], qapp)       # the connection that finished afterwards was closed again
        assert not p.connected_ok
    finally:
        p.shutdown(); p.close()
