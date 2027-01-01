"""Scenes (#60): shortcuts from a preset to others, on the pedal (tests/fake_og.py) and in a backup. The pedal's side of the same rules is in
firmware/opengp100/sources/tests/ui/test_scenes.c."""
import importlib
from pathlib import Path

import pytest

pytest.importorskip("PySide6")
from fake_og import FakeOg, make_record                                              # noqa: E402
from gp100mods.app import editor_page                                                # noqa: E402
from gp100mods.editor import model, scenes                                           # noqa: E402
from gp100mods.editor import protocol as P                                           # noqa: E402
from test_editor_gui import preset_menu, qapp, wait_for                              # noqa: E402,F401

TOOLS = Path(__file__).resolve().parents[1] / "firmware" / "opengp100" / "sources" / "tools"


# ---- the rules
def test_songs():
    songs = scenes.written(scenes.written([], (197, 1, 39)), (5, 39))
    assert songs == [(5, 39), (197, 1, 39)]
    assert scenes.song(songs, 1) == [197, 1, 39] and scenes.song(songs, 3) == [3]
    assert scenes.song(songs, 39) == [5, 39] and scenes.song(songs, 39, 197) == [197, 1, 39] and scenes.song(songs, 1, 5) == [197, 1, 39]
    assert scenes.song(scenes.written(songs, (39, 0)), 39) == [39, 0]       # its own goes first
    assert scenes.written(songs, (5,)) == [(197, 1, 39)]
    assert scenes.without(songs, 39) == [(5,), (197, 1)] and scenes.without(songs, 197) == [(197,)]
    assert scenes.moved([(4, 197)], [(0, 10), (196, 0)]) == [(4, 197)] and scenes.moved([(4, 197)], [(197, 0)]) == [(5, 0)]
    assert scenes.from_bytes(scenes.to_bytes((1, 197)) + scenes.to_bytes((3, 2, 0))) == [(1, 197), (3, 2, 0)]


# ---- the protocol
def client(protocol=17, marks=()):
    fake = FakeOg()
    fake.protocol, fake.scenes = protocol, list(marks)
    fake.stored += [bytes(model.RECORD_BYTES)] * (198 - len(fake.stored))
    return fake, P.Client(fake)


def test_read_and_write():
    fake, c = client()
    assert c.scenes() == []
    c.set_song([4, 197, 2])
    assert c.scenes() == [(4, 197, 2)]
    c.set_song([0, 197])
    assert c.scenes() == fake.scenes == [(0, 197), (4, 197, 2)]
    c.set_song([0])
    assert c.scenes() == [(4, 197, 2)]
    fake.scenes = [(i, 197 - i) for i in range(95)]                          # three replies
    assert c.scenes() == fake.scenes


def test_a_firmware_without_scenes():
    fake, c = client(16)
    assert c.scenes() is None
    assert P.READ_SCENES not in [a for a, _, _ in fake.calls]


# ---- the Editor
def song_page(qapp, names, marks=(), protocol=17):
    """A page on a fake pedal that holds these presets from slot 1 on."""
    fake = FakeOg()
    fake.protocol, fake.scenes = protocol, list(marks)
    muff = next(e for e in fake.cat.effects(1) if e.name == "EHX Big Muff '74")
    empty = make_record(model.EMPTY_NAME, [])                               # what the pedal gives for a slot that was never used
    fake.stored = [make_record(n, [(1, muff.id, True, {0: 40})]) if n else empty for n in names]
    fake.stored += [empty] * (198 - len(fake.stored))
    fake.record = bytearray(fake.stored[0])
    p = editor_page.EditorPage(connector=fake.connector)
    p.fake = fake
    p.show()
    assert wait_for(lambda: p.patch is not None and p.names and (p.scenes is not None) == (protocol >= 17), qapp)
    return p


@pytest.fixture
def make(qapp):                                                              # noqa: F811
    made = []

    def build(*args, **kwargs):
        made.append(song_page(qapp, *args, **kwargs))
        return made[-1]
    yield build
    for p in made:
        p.shutdown()
        p.close()


def stored_names(fake, count=6):
    return [bytes(r[2:14]).split(b"\0")[0].decode() for r in fake.stored[:count]]


def row_texts(page, count=4):
    return [page.preset_list.item(i).text() for i in range(count) if not page.preset_list.isRowHidden(i)]


def buttons(page):
    return [b.text() for b in page.scene_row.buttons if not b.isHidden()]


def test_a_song_is_shown(make, qapp):                                        # noqa: F811
    p = make(["Intro", "Other", "Solo", "Verse"], marks=[(0, 3, 2)])
    assert p.scene_row.isVisible() and buttons(p) == ["1  Intro", "2  Verse", "3  Solo"] and p.to_scenes_btn.isVisible()
    assert [t.split() for t in row_texts(p)] == [["01", "Intro", "+2"], ["02", "Other"], ["03", "Solo", "└", "01"], ["04", "Verse", "└", "01"]]
    p.scene_row.buttons[2].click()
    assert wait_for(lambda: p.position == 2 and p.patch.name == "Solo" and p.fake.position == 2, qapp)
    assert p.preset_list.currentRow() == 2 and p.slot_badge.text() == "P03"  # a normal preset
    p.preset_list.setCurrentRow(1)
    assert wait_for(lambda: p.position == 1 and not p.scene_row.isVisible(), qapp)
    assert not p.to_scenes_btn.isVisible()


def test_a_preset_in_two_songs(make, qapp):                                  # noqa: F811
    p = make(["A", "B", "Solo"], marks=[(0, 2), (1, 2)])
    p.preset_list.setCurrentRow(1)
    assert wait_for(lambda: p.position == 1, qapp)
    p.scene_row.buttons[1].click()
    assert wait_for(lambda: p.position == 2, qapp) and buttons(p) == ["1  B", "2  Solo"]      # the song it was chosen in
    p.preset_list.setCurrentRow(0)
    assert wait_for(lambda: p.position == 0, qapp)
    p.preset_list.setCurrentRow(2)
    assert wait_for(lambda: p.position == 2, qapp) and buttons(p) == ["1  A", "2  Solo"]


def test_an_older_firmware_offers_nothing(make):
    p = make(["Intro", "Verse"], protocol=16)
    assert p.scenes is None and not p.scene_row.isVisible()
    assert not [t for t in preset_menu(p, 0) if "scene" in t.lower()]


def choose(p, row, second, third="None", press=True):
    """The Scenes window for the preset in this row, with these texts in it."""
    preset_menu(p, row, "Scenes")
    for box, text in zip(p.scenes_window.boxes, (second, third)):
        box.setEditText(text)
    if press:
        p.scenes_window.ok.click()
    return p.scenes_window


COPY = "A new copy of this preset"


def test_choose_any_presets(make, qapp):                                     # noqa: F811
    p = make(["A", "B", "C", "D"])
    choose(p, 3, "02  B", "01  a")                                           # upper or lower case
    assert wait_for(lambda: p.scenes == p.fake.scenes == [(3, 1, 0)], qapp)
    assert stored_names(p.fake, 4) == ["A", "B", "C", "D"] and p.position == 0 and len(row_texts(p)) == 4
    choose(p, 2, "None", "01  A")                                            # A is in two songs now, and a gap does not count
    assert wait_for(lambda: p.scenes == [(2, 0), (3, 1, 0)], qapp)
    choose(p, 3, "None")
    assert wait_for(lambda: p.scenes == p.fake.scenes == [(2, 0)], qapp)
    assert P.MOVE_PRESET not in [a for a, _, _ in p.fake.calls]


def test_the_window_refuses_what_makes_no_sense(make, qapp):                 # noqa: F811
    p = make(["A", "B", "C"], marks=[(0, 2)])
    window = choose(p, 0, "03  C", "03  C", press=False)
    assert not window.ok.isEnabled() and "twice" in window.note.text()
    window.boxes[1].setFocus()
    assert wait_for(lambda: window.boxes[1].lineEdit().hasSelectedText(), qapp)
    window.boxes[1].lineEdit().insert("no such")                              # typing replaces what is there
    assert window.boxes[1].currentText() == "no such"
    assert not window.ok.isEnabled()
    window.boxes[1].setEditText("02  B")
    assert window.ok.isEnabled() and window.song() == [0, 2, 1]
    assert window.boxes[0].findText("01  A") < 0                             # not itself
    window.reject()
    preset_menu(p, 0, "Scenes")
    assert p.scenes_window.song() == [0, 2]                                  # opens with what there is
    p.scenes_window.reject()


def test_a_copy_as_a_scene_moves_nothing(make, qapp):                        # noqa: F811
    p = make(["Intro", "Other", "", "Last"])
    choose(p, 0, COPY, COPY)
    assert wait_for(lambda: p.fake.scenes == [(0, 197, 196)] and p.position == 197 and p.patch.name == "Intro 2", qapp)
    assert stored_names(p.fake, 4) == ["Intro", "Other", "Empty", "Last"] and len(p.patch.blocks) == 1
    assert wait_for(lambda: buttons(p) == ["1  Intro", "2  Intro 2", "3  Intro 3"], qapp) and "Scene added" in p.message.text()
    assert P.MOVE_PRESET not in [a for a, _, _ in p.fake.calls]


def test_no_copy_without_an_empty_slot(make, qapp):                          # noqa: F811
    p = make(["A"])
    p.fake.stored = [p.fake.stored[0]] * len(p.fake.stored)
    p._refresh_current()
    assert wait_for(lambda: p.names[100] == "A", qapp)
    window = choose(p, 0, COPY, press=False)
    assert not window.ok.isEnabled() and window.boxes[0].findText(COPY) < 0
    window.reject()


def test_deleting_takes_the_shortcuts_away(make, qapp, boxes):               # noqa: F811
    p = make(["A", "B", "C", "D"], marks=[(0, 2, 3), (1, 2), (2, 0)])
    boxes.click = "Delete"
    preset_menu(p, 2, "Delete")
    assert wait_for(lambda: p.fake.scenes == p.scenes == [(0, 3)], qapp)
    assert stored_names(p.fake, 4) == ["A", "B", "Empty", "D"] and p.position == 0


def test_dragging_a_song(make, qapp):                                        # noqa: F811
    p = make(["A", "B", "C", "D"], marks=[(0, 3)])
    p._move_presets([0], 2)
    assert wait_for(lambda: stored_names(p.fake, 4) == ["B", "C", "A", "D"] and p.fake.scenes == [(2, 3)], qapp)
    assert wait_for(lambda: p.scenes == [(2, 3)] and p.names[:4] == ["B", "C", "A", "D"], qapp)
    assert p.position == 2 and buttons(p) == ["1  A", "2  D"]                # the same preset plays on


def change(p, qapp, value=77):                                               # noqa: F811
    p.knobs[0]._user_set(value)
    assert wait_for(lambda: p.fake.modified, qapp)


def test_unsaved_changes_are_saved_first_or_nothing_happens(make, qapp, boxes):   # noqa: F811
    p = make(["A"])
    change(p, qapp)
    before = list(p.fake.stored)
    choose(p, 0, COPY)                                           # nobody presses Save: Cancel
    wait_for(lambda: False, qapp, 200)
    assert "not saved" in boxes.texts[0] and p.fake.stored == before and p.fake.scenes == []
    boxes.click = "Save"
    choose(p, 0, COPY)
    assert wait_for(lambda: p.fake.scenes == [(0, 197)] and p.position == 197, qapp)
    assert p.fake.stored[0] != before[0] and p.fake.stored[197][14:] == p.fake.stored[0][14:]


def chain(p, slot):
    return model.parse_record(p.fake.stored[slot], p.cat).blocks


def copy_to_others(p, qapp):                                                 # noqa: F811
    p.to_scenes_btn.click()
    assert wait_for(lambda: "Copied" in p.message.text(), qapp)


def test_copy_an_effect_to_the_other_scenes(make, qapp):                     # noqa: F811
    p = make(["A", "B", "C", "D"], marks=[(0, 1, 2)])
    amp, other_amp = p.cat.effects(2)[:2]
    muff = chain(p, 0)[0].effect
    p.fake.stored[1] = make_record("B", [(1, muff.id, False, {0: 5}), (2, other_amp.id, True, {0: 1})])    # has it, other knobs
    p.fake.stored[2] = make_record("C", [])                                                                # not there
    untouched = p.fake.stored[3]
    copy_to_others(p, qapp)
    want = chain(p, 0)[0].values
    assert [b.effect.name for b in chain(p, 1)] == [muff.name, other_amp.name] and chain(p, 1)[0].values == want and chain(p, 1)[0].enabled
    assert [b.effect.name for b in chain(p, 2)] == [muff.name] and chain(p, 2)[0].values == want
    assert p.fake.stored[3] == untouched and p.fake.position == p.position == 0 and "2 other scenes" in p.message.text()


def test_copying_an_amp_replaces_the_other_one(make, qapp):                  # noqa: F811
    p = make(["A", "B"], marks=[(0, 1)])
    amp, other = p.cat.effects(2)[:2]
    p.fake.stored[0] = make_record("A", [(2, amp.id, True, {0: 30})])
    p.fake.record = bytearray(p.fake.stored[0])
    p.fake.stored[1] = make_record("B", [(2, other.id, True, {0: 90})])
    p._refresh_current()
    assert wait_for(lambda: p.patch.blocks[0].family == 2, qapp)
    p.selected = 0
    copy_to_others(p, qapp)
    assert [b.effect.name for b in chain(p, 1)] == [amp.name] and chain(p, 1)[0].values == chain(p, 0)[0].values


def test_a_refused_copy_leaves_that_scene_as_it_was(make, qapp):             # noqa: F811
    p = make(["A", "B"], marks=[(0, 1)])
    p.fake.stored[1] = make_record("B", [])
    exchange = p.fake.exchange
    p.fake.exchange = lambda address, cls, raw: bytes([5]) if address == P.INSERT_BLOCK else exchange(address, cls, raw)
    before = p.fake.stored[1]
    p.to_scenes_btn.click()
    assert wait_for(lambda: p.fake.position == 0 and P.RECALL in [a for a, _, _ in p.fake.calls], qapp)
    wait_for(lambda: False, qapp, 300)
    assert p.fake.stored[1] == before and "Copied" not in p.message.text() and p.message.text()


# ---- footswitch mode Scene
def test_the_footswitch_mode(make, qapp):                                    # noqa: F811
    from gp100mods.app.pedal_page import PedalPage
    p = make(["A"])
    p._show_foot_mode(3)
    assert p.foot_btn.text().startswith("Footswitches: Switch scenes")
    pedal = PedalPage(None, p)
    pedal._enable()
    assert pedal.scene_mode.isEnabledTo(pedal.scene_mode.parentWidget())
    pedal.deleteLater()


def test_the_footswitch_mode_needs_the_firmware(make):
    p = make(["A"], protocol=16)
    from gp100mods.app.pedal_page import PedalPage
    pedal = PedalPage(None, p)
    pedal._enable()
    assert not pedal.scene_mode.isEnabledTo(pedal.scene_mode.parentWidget())
    pedal.deleteLater()


# ---- backup
@pytest.fixture
def codec(monkeypatch):
    monkeypatch.syspath_prepend(str(TOOLS))
    return importlib.import_module("user_data_v2")


@pytest.mark.parametrize("order", [list(range(198)), [1, 0, *range(2, 198)], [197, *range(197)]])
@pytest.mark.parametrize("songs", [[], [[0, 197]], [[1, 197, 0], [150, 197]]])
def test_a_backup_keeps_order_and_scenes(codec, order, songs):
    state, assets = codec.decode_image(b"\xff" * codec.IMAGE_BYTES)
    assert "preset_songs" not in state
    state["preset_order"] = order
    if songs:
        state["preset_songs"] = songs
    image = codec.encode_image(state, assets)
    again, _ = codec.decode_image(image)
    stored = again["preset_order"]                                           # 99 long while the others are where they were
    assert stored + list(range(len(stored), 198)) == order and again.get("preset_songs", []) == songs
    assert codec.encode_image(again, assets) == image
    if not songs:                                                           # no other format without scenes
        assert b"OGR3" not in image


@pytest.mark.parametrize("bad", [[[0, 198]], [[-1, 0]], [["1", 2]], [[True, 2]], 5, [[1]], [[1, 2, 3, 4]], [[1, 2], [1, 3]], [[1, 2, 2]], [1, 2]])
def test_a_backup_refuses_bad_scenes(codec, bad):
    state, assets = codec.decode_image(b"\xff" * codec.IMAGE_BYTES)
    state["preset_songs"] = bad
    with pytest.raises(Exception, match="invalid scenes"):
        codec.encode_image(state, assets)
