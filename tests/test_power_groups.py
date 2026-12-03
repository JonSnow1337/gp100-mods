"""The OpenGP100 group and the "pedal power" display: the app's group and costs come from the firmware's own table
(opengp100_params.json, made by tools/dump_effect_catalog.c) and must agree with it."""
import pytest
from PySide6.QtWidgets import QApplication

from gp100mods.app.add_effect_dialog import OPENGP100, AddEffectDialog
from gp100mods.app.power import PowerCard
from gp100mods.editor import model

EXTRAS = {"STUDIO COMP", "LIMITTER", "OCTB", "BALLS", "ENVELOPE", "MUFF"}


@pytest.fixture(scope="module")
def qapp():
    return QApplication.instance() or QApplication([])


@pytest.fixture(scope="module")
def cat():
    return model.catalog()


def test_group_is_the_pedals_group(cat):
    og = cat.og_effects()
    assert [n for n, _ in cat.groups].count("OG100") == 1
    assert {e.name.upper() for e in og} == EXTRAS | {"NAM"} and len(og) == 7


def test_nam_only_in_opengp100_extras_also_elsewhere(cat):
    others = {m for name, members in cat.groups if name != "OG100" for m in members}
    for e in cat.og_effects():
        assert ((e.family, e.index) in others) == (e.name.upper() in EXTRAS), e.name
    assert "NAM" not in [e.name for e in cat.family_effects(0)]
    assert EXTRAS & {e.name.upper() for e in cat.family_effects(0)}          # the Pre FX extras stay there


def test_costs_and_budget(cat):
    assert cat.cpu_budget == 72
    nam = next(e for e in cat.og_effects() if e.name == "NAM")
    assert nam.cost == 51 and cat.percent(nam.cost) == 71
    assert all(e.cost > 0 for e in cat.og_effects())
    assert cat.chain_cost([nam]) == 51
    assert cat.chain_cost([nam, nam]) == 51 + 72              # a second NAM is charged the whole budget
    assert cat.chain_cost([None]) == 0


def test_add_dialog_lists_opengp100(qapp, cat):
    d = AddEffectDialog(cat)
    texts = [d.groups.item(i).text() for i in range(d.groups.count())]
    assert texts[-1] == "OpenGP100  (7)" and "Pre FX  (21)" in texts
    d.groups.setCurrentRow(d.groups.count() - 1)
    assert d.groups.currentItem().data(0x0100) == OPENGP100
    assert d.effects.count() == 7
    names = [d.effects.item(i).text() for i in range(7)]
    assert names == sorted(names, key=str.lower)                # the pedal lists them by name too
    d.effects.setCurrentRow(names.index("NAM"))
    d._accept()
    assert d.choice == (0, next(e.index for e in cat.og_effects() if e.name == "NAM"))


def test_power_card(qapp, cat):
    nam = next(e for e in cat.og_effects() if e.name == "NAM")
    cab = cat.effects(4)[0]
    blocks = [model.Block(0, 0, nam.id, True, [0] * 15, nam), model.Block(1, 4, cab.id, True, [0] * 15, cab)]
    card = PowerCard()
    card.set_chain(blocks, cat)
    assert card.used.text() == f"{cat.percent(51 + cab.cost)}% used  (full at 100%)"
    assert card.measured.isHidden()
    card.set_measured({"cpu_last": 78.4, "cpu_peak": 100.2})
    assert not card.measured.isHidden() and "78%" in card.now.text() and "100%" in card.peak.text()
    card.set_measured(None)
    assert card.measured.isHidden()
    card.set_chain(blocks + [blocks[0]], cat)                 # two NAMs: over the limit
    assert int(card.used.text().split("%")[0]) > 100
