"""The Editor against the fake pedal: effects on MIDI switches (#58) and knobs on the footswitches (#48)."""
import json

import pytest
from gp100mods.app.widgets import Menu as QMenu  # noqa: E402

from conftest import themed_app
from fake_og import FakeOg, make_record
from gp100mods.app import editor_page
from gp100mods.app.editor_page import EditorPage
from gp100mods.editor import history, loudness, model, preset_file
from test_editor_gui import wait_for


@pytest.fixture(scope="module")
def qapp():
    return themed_app()


def opened(qapp, protocol):
    fake = FakeOg()
    fake.protocol = protocol
    fake.stored += [bytes(model.RECORD_BYTES)] * (198 - len(fake.stored))       # a newer pedal has two banks
    p = EditorPage(connector=fake.connector)
    p.fake = fake
    p.resize(1300, 850)
    p.show()
    assert wait_for(lambda: p.patch is not None and p.names, qapp)
    return p


@pytest.fixture
def page(qapp):
    p = opened(qapp, 16)
    yield p
    p.shutdown()
    p.close()


def block(page, i=0):
    return page.patch.blocks[i]


def quiet(page, qapp):
    """Everything has arrived, and the history has the new state."""
    assert wait_for(page._quiet, qapp)
    wait_for(lambda: False, qapp, 400)


def stored(page, i=0):
    return model.read_chain(page.fake.record)[i]


def step(page, qapp, what, done):
    what()
    assert wait_for(done, qapp)
    quiet(page, qapp)


# ---------------------------------------------------------------- MIDI switches

def midi_menu(page, i=0):
    """What a right click on the effect's tile offers under "MIDI switch"."""
    tile = QMenu(page)
    page._fill_tile_menu(tile, i, None)
    menu = next(a.menu() for a in tile.actions() if a.text() == "MIDI switch")
    menu.of = tile                                      # it lives as long as the menu around it
    return menu, [a for a in menu.actions() if a.isCheckable()]


def test_the_menu_puts_an_effect_on_a_midi_switch(page, qapp):
    menu, choices = midi_menu(page)
    assert menu.isEnabled()
    assert menu.actions()[0].text().startswith(f"Always: CC {model.FAMILY_CC + block(page).family}")
    assert len(choices) == 16 and [a.isChecked() for a in choices] == [True] + [False] * 15
    assert choices[3].text() == "MIDI switch 3 (CC 104)"
    step(page, qapp, choices[3].trigger, lambda: stored(page).midi_switch == 3 and block(page).midi_switch == 3)
    assert "MIDI switch 3 (CC 104)" in page.chain.tiles[0].toolTip()
    assert page.modified and page.save_btn.isEnabled()
    page._set_midi_switch(block(page, 1), 3)                       # several effects on one
    assert wait_for(lambda: stored(page, 1).midi_switch == 3, qapp)
    quiet(page, qapp)
    menu, choices = midi_menu(page)
    assert choices[3].isChecked() and all(b.effect.name.replace("&", "&&") in choices[3].text() for b in page.patch.blocks)

    step(page, qapp, page._undo, lambda: stored(page, 1).midi_switch == 0)
    step(page, qapp, page._undo, lambda: stored(page).midi_switch == 0 and "MIDI" not in page.chain.tiles[0].toolTip())
    step(page, qapp, page._redo, lambda: stored(page).midi_switch == 3)


def test_copy_and_paste_keep_the_midi_switch(page, qapp):
    step(page, qapp, lambda: page._set_midi_switch(block(page), 7), lambda: block(page).midi_switch == 7)
    assert page._copy(0)
    step(page, qapp, lambda: page._paste(1), lambda: len(page.patch.blocks) == 3)
    assert [b.midi_switch for b in model.read_chain(page.fake.record)] == [7, 0, 7]


def test_a_preset_file_keeps_the_midi_switch(page, qapp):
    assert "midi_switch" not in preset_file.dump(page.patch)       # as files from before
    step(page, qapp, lambda: page._set_midi_switch(block(page), 15), lambda: block(page).midi_switch == 15)
    text = preset_file.dump(page.patch)
    assert [b.midi_switch for b in preset_file.load(text)[0].blocks] == [15, 0]
    doc = json.loads(text)
    for bad in (16, -1, "x"):
        doc["effects"][0]["midi_switch"] = bad
        try:
            assert 0 <= preset_file.load(json.dumps(doc))[0].blocks[0].midi_switch <= model.MIDI_SWITCHES
        except preset_file.PresetFileError:
            pass


def test_an_older_pedal_greys_midi_switches_and_knobs_out(qapp):
    p = opened(qapp, 15)
    try:
        assert not midi_menu(p)[0].isEnabled()
        assert all(k.switch_state is None for k in p.knobs.values())
        assert not p.switch_row.isVisible()
    finally:
        p.shutdown()
        p.close()


# ---------------------------------------------------------------- knobs on the footswitches

def put(page, qapp, knob=0, footswitch=model.FS_PLUS, i=0):
    index = block(page, i).effect.params[knob].index
    if i == page.selected:
        page.knobs[index].switchChosen.emit(footswitch)
    else:
        page._switch_chosen(block(page, i), block(page, i).effect.params[knob], footswitch)
    assert wait_for(lambda: block(page, i).switch_of(index) is not None, qapp)
    quiet(page, qapp)
    return index


def press(page):
    """The footswitch on the pedal: the knob goes to its other value, and nothing is "unsaved" by that."""
    blocks = page.fake._chain()
    for b in blocks:
        for s in b.knob_switches:
            slot = next(p.slot for p in b.effect.params if p.index == s.parameter)
            b.values[slot], s.other, s.active = s.other, b.values[slot], not s.active
    modified = page.fake.modified
    page.fake._store(blocks)
    page.fake.modified = modified


def test_put_a_knob_on_a_footswitch_set_it_and_take_it_off(page, qapp):
    was = block(page).values[0]
    index = put(page, qapp)
    assert page.switch_row.isVisible() and "Footswitch +" in page.switch_row.text.text()
    assert "what a press shall bring" in page.switch_row.now.text()
    assert page.knobs[index].switch_state == model.FS_PLUS
    step(page, qapp, lambda: page.switch_knob._user_set(30),
         lambda: stored(page).knob_switches and stored(page).knob_switches[0].other == 30.0)
    assert stored(page).values[0] == was                                # only the second value changed
    page.knobs[index].switchChosen.emit(model.FS_MINUS)
    assert wait_for(lambda: stored(page).knob_switches[0].footswitch == model.FS_MINUS, qapp)
    quiet(page, qapp)
    assert stored(page).knob_switches[0].other == 30.0 and "Footswitch −" in page.switch_row.text.text()
    step(page, qapp, lambda: page.knobs[index].switchChosen.emit(0), lambda: not stored(page).knob_switches)
    assert not page.switch_row.isVisible() and not block(page).knob_switches


def test_a_footswitch_that_also_switches_the_effect_is_warned_about(page, qapp):
    put(page, qapp)
    step(page, qapp, lambda: page._set_footswitch(block(page), model.FS_BOTH), lambda: block(page).switched_twice)
    assert "also turns this effect on and off" in page.switch_row.now.text()
    step(page, qapp, page._only_the_knob, lambda: block(page).footswitch == model.FS_MINUS)
    assert "also turns" not in page.switch_row.now.text() and block(page).knob_switches


def test_a_fifth_knob_is_refused_with_a_reason(page, qapp):
    for knob in range(3):
        put(page, qapp, knob)
    put(page, qapp, 0, i=1)
    calls = len(page.fake.calls)
    page._switch_chosen(block(page, 1), block(page, 1).effect.params[1], model.FS_PLUS)
    assert "four knobs" in page.message.text()
    wait_for(lambda: False, qapp, 300)
    assert page.patch.knob_switches == 4
    assert not any(c[0] == 0x4F470024 for c in page.fake.calls[calls:])


def test_a_press_on_the_pedal_shows_and_is_no_change(page, qapp):
    was = block(page).values[0]
    index = put(page, qapp)
    step(page, qapp, lambda: page.switch_knob._user_set(30), lambda: stored(page).knob_switches[0].other == 30.0)
    steps, saved = len(page.history.undo), history.key(page.patch)
    press(page)
    assert wait_for(lambda: page.knobs[index].value() == 30, qapp)
    quiet(page, qapp)
    assert page.switch_knob.value() == 30 and page.switch_row.now.text().startswith("Pressed now")
    assert page.knobs[index].switch_on and len(page.history.undo) == steps and history.key(page.patch) == saved

    # A file written now holds the first value as the knob's own.
    loaded = preset_file.load(preset_file.dump(page.patch))[0]
    assert loaded.blocks[0].values[0] == was and loaded.blocks[0].knob_switches[0].other == 30.0
    assert not loaded.blocks[0].knob_switches[0].active

    # Undo while pressed: back to before the second value was set, with the first values.
    page._undo()
    assert wait_for(lambda: stored(page).knob_switches and stored(page).knob_switches[0].other == was and
                    stored(page).values[0] == was, qapp)
    quiet(page, qapp)
    step(page, qapp, page._undo, lambda: not stored(page).knob_switches)
    assert stored(page).values[0] == was
    step(page, qapp, page._redo, lambda: len(stored(page).knob_switches) == 1)
    step(page, qapp, page._redo, lambda: stored(page).knob_switches[0].other == 30.0)


def test_compare_plays_the_saved_preset_and_comes_back(page, qapp):
    put(page, qapp)
    step(page, qapp, lambda: page.switch_knob._user_set(30), lambda: stored(page).knob_switches[0].other == 30.0)
    step(page, qapp, page._compare, lambda: not stored(page).knob_switches)
    step(page, qapp, page._compare, lambda: stored(page).knob_switches and stored(page).knob_switches[0].other == 30.0)


def test_copy_and_paste_take_what_fits(page, qapp):
    for knob in range(3):
        put(page, qapp, knob)
    assert page._copy(0)
    step(page, qapp, lambda: page._paste(1), lambda: len(page.patch.blocks) == 3)
    assert [len(b.knob_switches) for b in model.read_chain(page.fake.record)] == [3, 0, 1]


def test_a_preset_file_keeps_the_knobs_and_checks_them(page, qapp):
    assert "knob_switches" not in preset_file.dump(page.patch)
    index = put(page, qapp)
    doc = json.loads(preset_file.dump(page.patch))
    loaded = preset_file.load(json.dumps(doc))[0]
    assert [(s.parameter, s.footswitch) for s in loaded.blocks[0].knob_switches] == [(index, model.FS_PLUS)]
    one = doc["effects"][0]["knob_switches"][0]
    doc["effects"][0]["knob_switches"] = [one] * 9                      # the same knob again and again
    assert len(preset_file.load(json.dumps(doc))[0].blocks[0].knob_switches) == 1


def test_equal_loudness_leaves_what_the_foot_decides():
    """A knob on a footswitch is not turned; an effect on a MIDI switch gives its knob only if need be, like one on a footswitch."""
    cat = model.catalog()
    effect = next(e for f in range(len(cat.families)) for e in cat.effects(f) if loudness._entry(model.Block(0, e.family, e.id, True, [0.0] * 15, e)).get("linear")
                  and "knob" in loudness._entry(model.Block(0, e.family, e.id, True, [0.0] * 15, e)))
    values = {p.slot: p.default for p in effect.params}
    record = make_record("TWO", [(effect.family, effect.id, True, values)] * 2)

    def raised(change):
        patch = model.parse_record(record)
        change(patch.blocks)
        return [k.block.id for k in loudness.Knobs(patch).knobs]
    knob = loudness._entry(model.parse_record(record).blocks[0])["knob"]
    assert raised(lambda b: None) == [1, 0]                                 # the end of the chain first
    assert raised(lambda b: setattr(b[1], "midi_switch", 2)) == [0, 1]
    assert raised(lambda b: b[1].knob_switches.append(model.KnobSwitch(knob, model.FS_PLUS, 1.0))) == [0]
