"""Times and frequencies from 1000 on read as s and kHz, the same on the pedal (gp100_format_measure) and in the app (measured)."""
import ctypes
import re
import shutil
import subprocess
from pathlib import Path
from types import SimpleNamespace

import pytest

pytest.importorskip("PySide6")

from conftest import themed_app  # noqa: E402
from gp100mods.editor import model  # noqa: E402

SOURCES = Path(__file__).resolve().parents[1] / "firmware/opengp100/sources"


@pytest.fixture(scope="module")
def qapp():
    return themed_app()


@pytest.mark.parametrize("value, unit, text", [
    (0, "ms", "0ms"), (999, "ms", "999ms"), (1000, "ms", "1s"), (1001, "ms", "1.001s"), (1500, "ms", "1.5s"), (20000, "ms", "20s"),
    (999, "Hz", "999Hz"), (1000, "Hz", "1kHz"), (1004, "Hz", "1kHz"), (1005, "Hz", "1.01kHz"), (1250, "Hz", "1.25kHz"),
    (9995, "Hz", "10kHz"), (19985, "Hz", "19.99kHz"), (20000, "Hz", "20kHz"), (-1500, "ms", "-1.5s")])
def test_the_app_writes_it(value, unit, text):
    assert model.measured(value, unit) == text
    assert model.measured(value, unit, gap=" ") == re.sub(r"([a-zA-Z]+)$", r" \1", text)


def test_a_value_that_rounds_up_to_1000_is_already_seconds():
    assert model.measured(999.6, "ms") == "1s" and model.measured(999.4, "ms") == "999ms"
    assert model.measured(999.94, "Hz", 1) == "999.9Hz"


@pytest.mark.skipif(not shutil.which("gcc"), reason="gcc required")
@pytest.mark.parametrize("unit", ["ms", "Hz"])
def test_the_app_and_the_pedal_write_the_same(tmp_path, unit):
    source = (SOURCES / "audio/effects/effect_parameter_format.c").read_text(encoding="utf-8")
    function = re.search(r"^void gp100_format_measure\(.*?^}$", source, re.M | re.S)[0]
    (tmp_path / "measure.c").write_text("#include <stdbool.h>\n#include <stdio.h>\n#include <string.h>\n"
                                        "#ifdef _WIN32\n__declspec(dllexport)\n#endif\n" + function, encoding="utf-8")
    library = tmp_path / "measure.so"
    subprocess.run(["gcc", "-O1", "-shared", "-fPIC", "-o", str(library), str(tmp_path / "measure.c")], check=True)
    pedal = ctypes.CDLL(str(library))
    text = ctypes.create_string_buffer(24)
    different = []
    for value in range(-20001, 20002):
        pedal.gp100_format_measure(text, len(text), ctypes.c_long(value), ctypes.c_bool(unit == "Hz"))
        if text.value.decode() != model.measured(value, unit):
            different.append((value, text.value.decode(), model.measured(value, unit)))
    assert not different, different[:5]


def test_the_editors_knobs_show_the_unit(qapp):
    from gp100mods.app.editor_widgets import make_control
    for unit, shown in (("ms", "1.5s"), ("Hz", "1.5kHz"), ("", "1500")):
        knob = make_control(model.Param(0, 1, "X", 0, 5000, 0, unit=unit))
        knob.set_value(1500)
        assert knob.text() == shown
        knob.set_value(20)
        assert knob.text() == ("20" + unit)
        knob.start_typing()                                 # typed as the plain number, whatever is shown
        assert knob._edit.text() == "20"


def test_every_unit_in_the_effect_table_is_one_the_app_knows():
    table = (Path(model.__file__).resolve().parents[1] / "data/opengp100_params.json").read_text(encoding="utf-8")
    units = set(re.findall(r'"unit":"([^"]*)"', table))
    assert units == {"ms", "Hz"}


def test_the_effect_builder_writes_it(qapp):
    from gp100mods.app.fx_graph_view import fmt
    from gp100mods.app.fx_page import KnobRow
    from gp100mods.app.spectrum_card import hertz
    assert (fmt(1500, "ms"), fmt(2500, "Hz"), fmt(750, "Hz"), fmt(1500)) == ("1.5s", "2.5kHz", "750", "1500")
    assert [KnobRow._fmt(SimpleNamespace(unit_text=u), v) for u, v in (("ms", 1500), ("Hz", 1250), ("ms", 20), ("dB", 1500))] \
        == ["1.5 s", "1.25 kHz", "20 ms", "1500 dB"]
    assert (hertz(1000), hertz(1250), hertz(750)) == ("1 kHz", "1.2 kHz", "750 Hz")


def test_the_output_window_reads_back_every_frequency_it_writes(qapp):
    from gp100mods.app.outputs_dialog import CutBox, HertzBox
    box = HertzBox()
    box.setRange(20, 20000)
    for value in range(20, 20001):
        assert box.valueFromText(box.textFromValue(value)) == value
    assert (box.textFromValue(750), box.textFromValue(1250), box.textFromValue(1255), box.textFromValue(20000)) \
        == ("750 Hz", "1.25 kHz", "1.255 kHz", "20 kHz")
    for typed, value in (("1250", 1250), ("1250 Hz", 1250), ("1.25k", 1250), ("1,25 kHz", 1250), ("2 KHZ", 2000), (".5k", 500)):
        assert box.valueFromText(typed) == value, typed
    box.setValue(440)
    for typed in ("", "abc", "1.2.3", "k"):
        assert box.valueFromText(typed) == 440, typed           # keeps what it had
    assert box.validate("abc", 0)[0].name == "Invalid" and box.validate("1", 0)[0].name == "Intermediate"
    assert box.validate("25000", 0)[0].name == "Intermediate" and box.validate("1.2 k", 0)[0].name == "Acceptable"
    cut = CutBox(20, 20001, 20001)
    assert (cut.textFromValue(20001), cut.textFromValue(8000)) == ("Off", "8 kHz")
    assert cut.valueFromText("8 kHz") == 8000 and cut.valueFromText("off") == 20001
