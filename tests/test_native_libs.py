"""tools/native_libs.py: a library is built when its C code changed, and a failed build leaves the old one."""
import importlib.util
from pathlib import Path

import pytest

SCRIPT = Path(__file__).resolve().parents[1] / "tools" / "native_libs.py"


@pytest.fixture
def libs(tmp_path, monkeypatch):
    """The script on a made-up library: `build` writes what the source says, or fails."""
    spec = importlib.util.spec_from_file_location("native_libs_under_test", SCRIPT)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    source, file, built = tmp_path / "src" / "a.c", tmp_path / "lib.so", []
    source.parent.mkdir()
    source.write_text("one")

    def build(out, zig):
        if source.read_text() == "broken":
            raise RuntimeError("no compile")
        built.append(source.read_text())
        out.write_text(source.read_text())

    monkeypatch.setattr(m, "REPO", tmp_path)
    monkeypatch.setattr(m, "STAMPS", tmp_path / "build" / "stamps.json")
    monkeypatch.setattr(m, "libraries", lambda: {"made up": (file, build, [source.parent])})
    monkeypatch.setattr(m.sys, "argv", ["native_libs.py"])
    return m, source, file, built


def test_builds_only_what_changed(libs, monkeypatch):
    m, source, file, built = libs
    assert m.main() == 0 and m.main() == 0 and built == ["one"]
    source.write_text("two")
    assert m.main() == 0 and built == ["one", "two"] and file.read_text() == "two"
    file.rename(file.with_name("gone"))
    assert m.main() == 0 and built == ["one", "two", "two"]
    monkeypatch.setattr(m.sys, "argv", ["native_libs.py", "--force"])
    assert m.main() == 0 and len(built) == 4


def test_a_failed_build_leaves_the_old_library(libs):
    m, source, file, built = libs
    assert m.main() == 0
    source.write_text("broken")
    assert m.main() == 1 and file.read_text() == "one"
    assert m.main() == 1                        # tried again, not taken as built
    source.write_text("fixed")
    assert m.main() == 0 and file.read_text() == "fixed" and built == ["one", "fixed"]
