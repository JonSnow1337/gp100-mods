"""Scenes (#60): presets of one song one below the other, on the pedal (tests/fake_og.py) and in a backup. The pedal's side of the same rules is in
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
    assert scenes.song({1, 2}, 0) == scenes.song({1, 2}, 2) == [0, 1, 2] and scenes.song({1, 2}, 3) == [3]
    assert scenes.song({0}, 0) == [0]                                       # nothing above the first
    six = set(range(1, 7))
    assert [scenes.song(six, i) for i in (2, 3, 6)] == [[0, 1, 2], [3, 4, 5], [6]]
    assert scenes.counted(six | {300}, 198) == {1, 2, 4, 5}
    assert scenes.from_bytes(scenes.to_bytes({1, 8, 197})) == {1, 8, 197} and len(scenes.to_bytes(())) == scenes.MARK_BYTES


def test_a_deleted_preset():
    assert scenes.without({1, 2}, 0) == {2}                                 # the next one takes the song over
    assert scenes.without({1, 2}, 1) == set()                               # those behind it stand alone
    assert scenes.without({1, 2}, 2) == {1}
    assert scenes.without({1, 2, 5}, 8) == {1, 2, 5}


def order_after(count, marks, rows, start):
    rows, start, after = scenes.plan(count, marks, rows, start)
    order = list(range(count))
    for source, target in model.moves_together(count, rows, start):
        order.insert(target, order.pop(source))
    return order, after


@pytest.mark.parametrize("marks, rows, start, order, after", [
    ({1, 2}, [0], 4, [3, 4, 0, 1, 2, 5], {3, 4}),                           # a song takes its scenes along
    ({1, 2}, [0], 2, [0, 1, 2, 3, 4, 5], {1, 2}),                           # dropped where it is
    ({3, 4}, [2], 0, [2, 3, 4, 0, 1, 5], {1, 2}),
    ({1, 2}, [2], 1, [0, 2, 1, 3, 4, 5], {1, 2}),                           # inside its song the places stay what they are
    ({1, 2}, [1], 5, [0, 2, 3, 4, 5, 1], {1}),                              # a scene that leaves is a preset of its own
    ({3, 4}, [0], 3, [1, 2, 3, 4, 0, 5], {2, 3}),                           # nothing lands inside another song
    ({3, 4}, [5], 3, [0, 1, 5, 2, 3, 4], {4, 5}),
    ({1}, [0, 1], 3, [2, 3, 4, 0, 1, 5], {4}),                              # a song marked whole
    (set(), [1, 3], 0, [1, 3, 0, 2, 4, 5], set()),
])
def test_moving(marks, rows, start, order, after):
    assert order_after(6, marks, rows, start) == (order, after)


# ---- the protocol
def client(protocol=17, marks=()):
    fake = FakeOg()
    fake.protocol, fake.scenes = protocol, None if marks is None else set(marks)
    fake.stored += [bytes(model.RECORD_BYTES)] * (198 - len(fake.stored))
    return fake, P.Client(fake)


def test_read_and_write():
    fake, c = client()
    assert c.scenes() == set()
    c.set_scenes({1, 2, 3, 197})                                            # the third one does not count
    assert c.scenes() == {1, 2, 197} and fake.scenes == {1, 2, 3, 197}


@pytest.mark.parametrize("protocol, marks", [(16, ()), (17, None)])
def test_a_firmware_without_scenes(protocol, marks):
    fake, c = client(protocol, marks)
    assert c.scenes() is None
    assert protocol >= 17 or P.READ_SCENES not in [a for a, _, _ in fake.calls]


# ---- the Editor
def song_page(qapp, names, marks=(), protocol=17):
    """A page on a fake pedal that holds these presets from slot 1 on."""
    fake = FakeOg()
    fake.protocol, fake.scenes = protocol, None if marks is None else set(marks)
    muff = next(e for e in fake.cat.effects(1) if e.name == "EHX Big Muff '74")
    empty = make_record(model.EMPTY_NAME, [])                               # what the pedal gives for a slot that was never used
    fake.stored = [make_record(n, [(1, muff.id, True, {0: 40})]) if n else empty for n in names]
    fake.stored += [empty] * (198 - len(fake.stored))
    fake.record = bytearray(fake.stored[0])
    p = editor_page.EditorPage(connector=fake.connector)
    p.fake = fake
    p.show()
    assert wait_for(lambda: p.patch is not None and p.names and (p.scenes is not None) == (marks is not None and protocol >= 17), qapp)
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
    return [page.preset_list.item(i).text() for i in range(count)]


def buttons(page):
    return [b.text() for b in page.scene_row.buttons if not b.isHidden()]


def test_a_song_is_shown(make, qapp):                                        # noqa: F811
    p = make(["Intro", "Verse", "Solo", "Other"], marks={1, 2})
    assert p.scene_row.isVisible() and buttons(p) == ["1  Intro", "2  Verse", "3  Solo"] and p.scene_row.add.isHidden()
    assert [t.strip().startswith("└") for t in row_texts(p)] == [False, True, True, False]
    assert p.to_scenes_btn.isVisible()
    p.scene_row.buttons[2].click()
    assert wait_for(lambda: p.position == 2 and p.patch.name == "Solo" and p.fake.position == 2, qapp)
    p.preset_list.setCurrentRow(3)
    assert wait_for(lambda: p.position == 3 and not p.scene_row.isVisible(), qapp)
    assert not p.to_scenes_btn.isVisible()


@pytest.mark.parametrize("protocol, marks", [(16, ()), (17, None)])
def test_an_older_firmware_offers_nothing(make, protocol, marks):
    p = make(["Intro", "Verse"], marks=marks, protocol=protocol)
    assert p.scenes is None and not p.scene_row.isVisible()
    assert not [t for t in preset_menu(p, 0) if "scene" in t.lower()]


def test_add_a_scene(make, qapp):                                            # noqa: F811
    p = make(["Intro", "Other"])
    assert preset_menu(p, 0)["Add scene"]
    preset_menu(p, 0, "Add scene")
    assert wait_for(lambda: p.fake.scenes == {1} and p.position == 1 and p.patch.name == "Intro 2", qapp)
    assert stored_names(p.fake, 4) == ["Intro", "Intro 2", "Other", "Empty"] and len(p.patch.blocks) == 1
    assert wait_for(lambda: buttons(p) == ["1  Intro", "2  Intro 2"], qapp) and "Scene added" in p.message.text()
    p.scene_row.add.click()                                                 # a copy of the one that plays goes behind the last
    assert wait_for(lambda: p.fake.scenes == {1, 2} and p.position == 2, qapp)
    assert stored_names(p.fake, 4) == ["Intro", "Intro 2", "Intro 3", "Other"]
    assert not preset_menu(p, 0)["Add scene"]                                # three are the most


def test_add_a_scene_needs_an_empty_slot(make, qapp):                        # noqa: F811
    p = make(["A"])
    p.fake.stored = [p.fake.stored[0]] * len(p.fake.stored)
    p._refresh_current()
    assert wait_for(lambda: p.names[100] == "A", qapp)
    before = list(p.fake.stored)
    preset_menu(p, 0, "Add scene")
    assert "needs an empty slot" in p.message.text() and p.fake.stored == before and p.fake.scenes == set()


def test_link_and_unlink(make, qapp):                                        # noqa: F811
    p = make(["A", "B", "C", "D"])
    assert "Make it a scene of the preset above" not in preset_menu(p, 0)
    preset_menu(p, 1, "Make it a scene")
    assert wait_for(lambda: p.scenes == {1}, qapp)
    preset_menu(p, 2, "Make it a scene")
    assert wait_for(lambda: p.scenes == {1, 2}, qapp)
    assert not preset_menu(p, 3)["Make it a scene of the preset above"]      # the song is full
    preset_menu(p, 1, "Make it a preset of its own")                         # it goes behind the song
    assert wait_for(lambda: p.scenes == {1} and stored_names(p.fake, 4) == ["A", "C", "B", "D"], qapp)
    assert wait_for(lambda: p.names[:4] == ["A", "C", "B", "D"], qapp)


def test_deleting_takes_the_mark_away(make, qapp, boxes):                    # noqa: F811
    p = make(["A", "B", "C"], marks={1, 2})
    p.preset_list.setCurrentRow(0)
    boxes.click = "Delete"
    preset_menu(p, 1, "Delete")
    assert wait_for(lambda: p.fake.scenes == set() and p.scenes == set(), qapp)


def test_dragging_a_song(make, qapp):                                        # noqa: F811
    p = make(["A", "B", "C", "D"], marks={1})
    p._move_presets([0], 3)                                                  # the first one takes its scene along
    assert wait_for(lambda: stored_names(p.fake, 4) == ["C", "D", "A", "B"] and p.fake.scenes == {3}, qapp)
    assert wait_for(lambda: p.scenes == {3} and p.names[:4] == ["C", "D", "A", "B"], qapp)
    assert p.position == 2 and buttons(p) == ["1  A", "2  B"]                # the same preset plays on


def change(p, qapp, value=77):                                               # noqa: F811
    p.knobs[0]._user_set(value)
    assert wait_for(lambda: p.fake.modified, qapp)


def test_unsaved_changes_are_saved_first_or_nothing_happens(make, qapp, boxes):   # noqa: F811
    p = make(["A"])
    change(p, qapp)
    before = list(p.fake.stored)
    preset_menu(p, 0, "Add scene")                                           # nobody presses Save: Cancel
    wait_for(lambda: False, qapp, 200)
    assert "not saved" in boxes.texts[0] and p.fake.stored == before and p.fake.scenes == set()
    boxes.click = "Save"
    preset_menu(p, 0, "Add scene")
    assert wait_for(lambda: p.fake.scenes == {1} and p.position == 1, qapp)
    assert p.fake.stored[0] != before[0] and p.fake.stored[1][14:] == p.fake.stored[0][14:]


def chain(p, slot):
    return model.parse_record(p.fake.stored[slot], p.cat).blocks


def copy_to_others(p, qapp):                                                 # noqa: F811
    p.to_scenes_btn.click()
    assert wait_for(lambda: "Copied" in p.message.text(), qapp)


def test_copy_an_effect_to_the_other_scenes(make, qapp):                     # noqa: F811
    p = make(["A", "B", "C", "D"], marks={1, 2})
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
    p = make(["A", "B"], marks={1})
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
    p = make(["A", "B"], marks={1})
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
    p = make(["A"], marks=None)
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
@pytest.mark.parametrize("marked", [[], [1], [1, 2, 150, 197]])
def test_a_backup_keeps_order_and_scenes(codec, order, marked):
    state, assets = codec.decode_image(b"\xff" * codec.IMAGE_BYTES)
    assert "preset_scenes" not in state
    state["preset_order"] = order
    if marked:
        state["preset_scenes"] = marked
    image = codec.encode_image(state, assets)
    again, _ = codec.decode_image(image)
    stored = again["preset_order"]                                           # 99 long while the others are where they were
    assert stored + list(range(len(stored), 198)) == order and again.get("preset_scenes", []) == marked
    assert codec.encode_image(again, assets) == image
    if not marked:                                                          # no third format without scenes
        assert b"OGR3" not in image


@pytest.mark.parametrize("bad", [[198], [-1], ["1"], [True], 5, {"1": 1}])
def test_a_backup_refuses_bad_scenes(codec, bad):
    state, assets = codec.decode_image(b"\xff" * codec.IMAGE_BYTES)
    state["preset_scenes"] = bad
    with pytest.raises(Exception, match="invalid scenes"):
        codec.encode_image(state, assets)
