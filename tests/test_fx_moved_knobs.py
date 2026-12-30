"""Send an effect with reordered knobs: the presets that use it follow (#50)."""
import struct
from pathlib import Path

import pytest

from fake_og import FakeOg, make_record
from gp100mods import fxbuilder as fx
from gp100mods.editor import model
from gp100mods.editor import protocol as P
from gp100mods.fxbuilder.graph import Graph

CHORUS = Path(__file__).parent / "data" / "chorus.ogfx"       # knobs: Rate, Depth, Mix
SLOT = 1
ALGORITHM = P.FXSLOT_BASE_ID + SLOT


class Pedal(FakeOg):
    """Takes the knobs of a newly sent effect, as the pedal does; `switch_after` = a footswitch is pressed after that many saves."""
    switch_after = None

    def exchange(self, address, cls, raw):
        result = super().exchange(address, cls, raw)
        if address == P.FXSLOT_COMMIT and result == bytes([0]):
            self.cat.set_user_fx({SLOT: fx.blob_to_recipe(self.fx_slots[SLOT])})
        if address == P.SAVE and self.switch_after is not None:
            self.switch_after -= 1
        if address == P.RECALL and self.switch_after == 0:
            self.switch_after = None
            self.recall_after = True
        elif address == P.SET_PARAM and getattr(self, "recall_after", False):
            self.recall_after = False
            self.position, self.record, self.modified = 50, bytearray(self.stored[50]), False
        return result


def graph(*moves):
    g = Graph.load(CHORUS)
    for index, to in moves:
        g.move_control(index, to)
    return g


def blob(g) -> bytes:
    return fx.compile_recipe(g.to_recipe())


@pytest.fixture(autouse=True)
def catalog_back(monkeypatch):
    monkeypatch.setattr(P.time, "sleep", lambda s: None)
    yield
    model.catalog().set_user_fx({})


def pedal(positions=(0,), blocks=1, presets=99):
    """A pedal with Chorus in user slot 1 and `blocks` of it in the presets at `positions`: Rate 2, Depth 20, Mix 30."""
    old = blob(graph())
    model.catalog().set_user_fx({SLOT: fx.blob_to_recipe(old)})
    empty = bytes(model.RECORD_BYTES)
    stored = [empty] * presets
    record = make_record("FX", [(6, ALGORITHM, True, {0: 2.0, 1: 20, 2: 30})] * blocks)
    for p in positions:
        stored[p] = record
    stored[50 if 50 not in positions else 51] = make_record("OTHER", [(6, ALGORITHM, True, {0: 2.0, 1: 20, 2: 30})])
    fake = Pedal(stored)
    fake.protocol = 16
    fake.fx_slots[SLOT] = old
    fake.fx_usage[SLOT] = list(positions)
    return fake, fake.connector()[0]


def chain(fake, position):
    return model.read_chain(fake.stored[position])


def values(block):
    return [round(v, 3) for v in block.values[:4]]


def test_values_switches_and_links_follow_their_knob():
    fake, c = pedal(positions=(0, 7))
    for position in (0, 7):
        c.recall(position)
        c.set_knob_switch(0, 2, model.FS_PLUS, 60.0)                   # Mix
        c.set_expression(0, 0, 0.5, 4.0)                               # Rate and Depth: they swap places
        c.set_expression(0, 1, 10.0, 90.0, 1)
        c.set_footswitch(0, model.FS_TOE)
        c.set_pedal_on_knobs(True)
        c.save()
    c.recall(7)
    c.fx_slot_replace(SLOT, blob(graph((0, 2))))                       # Depth, Mix, Rate
    assert fake.position == 7 and not fake.modified                    # back where the player was
    for position in (0, 7):
        block = chain(fake, position)[0]
        assert values(block)[:3] == [20, 30, 2]
        assert [(s.parameter, s.footswitch, s.other) for s in block.knob_switches] == [(1, model.FS_PLUS, 60.0)]
        links = model.read_links(fake.stored[position])
        assert [(x.parameter, round(x.heel, 3), round(x.toe, 3)) for x in links] == [(2, 0.5, 4.0), (0, 10.0, 90.0)]
        assert fake.stored[position][model.EXP_START + model.EXP_TOE_SWITCH] == 1     # the toe switch still bypasses it
        assert struct.unpack_from("<H", fake.stored[position], model.PEDAL_MOVES_AT)[0] == 1
    assert bytes(fake.record) == fake.stored[7]                        # loaded again, with what it has now
    assert values(chain(fake, 50)[0])[:3] == [2, 20, 30]               # not in the usage list: left alone


def test_an_added_and_a_removed_knob():
    fake, c = pedal()
    c.set_knob_switch(0, 2, model.FS_MINUS, 80.0)                      # Mix goes away
    c.set_expression(0, 2, 0.0, 99.0)
    c.save()
    g = graph()
    g.remove_control(2)
    g.move_control(g.add_control("Tone", default=66.0), 0)             # Tone, Rate, Depth
    c.fx_slot_replace(SLOT, blob(g))
    block = chain(fake, 0)[0]
    assert values(block)[:3] == [66, 2, 20]
    assert block.knob_switches == [] and model.read_links(fake.stored[0]) == []


def test_a_renamed_knob_keeps_its_value_while_others_move():
    fake, c = pedal()
    g = graph((0, 2))                                                  # Depth, Mix, Rate
    g.update_control(1, name="Wet")                                    # Mix, at the place Depth had
    c.fx_slot_replace(SLOT, blob(g))
    assert values(chain(fake, 0)[0])[:3] == [20, 50, 2]                # moved and renamed at once: it starts at its default


def test_a_knob_renamed_where_it_stood():
    fake, c = pedal()
    g = graph((0, 2), (0, 1))                                          # Mix, Depth, Rate
    g.update_control(1, name="Deep")
    c.fx_slot_replace(SLOT, blob(g))
    assert values(chain(fake, 0)[0])[:3] == [30, 20, 2]


def test_only_a_name_changed_moves_nothing():
    fake, c = pedal()
    g = graph()
    g.update_control(1, name="Deep")
    before = list(fake.stored)
    c.fx_slot_replace(SLOT, blob(g))
    assert fake.stored == before and not any(a in (P.SAVE, P.RECALL) for a, *_ in fake.calls)


def test_another_effect_in_the_slot_changes_no_preset():
    fake, c = pedal()
    g = graph()
    g.name = "Wobble"
    for i, name in enumerate(("One", "Two", "Three")):
        g.update_control(i, name=name)
    before = list(fake.stored)
    c.fx_slot_replace(SLOT, blob(g))
    assert fake.stored == before and fake.fx_slots[SLOT] == blob(g)
    assert not any(a in (P.SAVE, P.RECALL) for a, *_ in fake.calls)


def test_unsaved_changes_refuse_and_write_nothing():
    fake, c = pedal()
    c.set_param(0, 1, 44.0)
    before, old = list(fake.stored), fake.fx_slots[SLOT]
    with pytest.raises(ValueError):
        c.fx_slot_replace(SLOT, blob(graph((0, 2))))
    assert fake.fx_slots[SLOT] == old and fake.stored == before and fake.modified


def test_the_same_effect_twice_in_a_chain():
    fake, c = pedal(blocks=2)
    c.set_param(1, 1, 71.0)
    c.save()
    c.fx_slot_replace(SLOT, blob(graph((2, 0))))                       # Mix, Rate, Depth
    assert [values(b)[:3] for b in chain(fake, 0)] == [[30, 2, 20], [30, 2, 71]]


def test_every_preset_of_a_full_pedal():
    positions = tuple(range(198))
    fake, c = pedal(positions=positions, presets=198)
    c.recall(123)
    c.fx_slot_replace(SLOT, blob(graph((0, 2))))
    assert fake.position == 123
    assert all(values(chain(fake, p)[0])[:3] == [20, 30, 2] for p in positions if p not in (50, 51))


def test_a_footswitch_midway_saves_into_no_other_preset():
    fake, c = pedal(positions=(0, 7))
    fake.switch_after = 1                                              # pressed while the second preset is being changed
    with pytest.raises(P.PedalError):
        c.fx_slot_replace(SLOT, blob(graph((0, 2))))
    assert values(chain(fake, 0)[0])[:3] == [20, 30, 2]
    assert values(chain(fake, 7)[0])[:3] == [2, 20, 30] and values(chain(fake, 50)[0])[:3] == [2, 20, 30]
    assert fake.position == 0                                          # back where the player was
