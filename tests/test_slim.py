"""packaging/slim.py takes out of the packaged app what it never uses: here on a small stand-in for the package's `_internal` folder."""
import importlib.util
import os
from pathlib import Path

import pytest

spec = importlib.util.spec_from_file_location("slim", Path(__file__).resolve().parents[1] / "packaging" / "slim.py")
slim = importlib.util.module_from_spec(spec)
spec.loader.exec_module(slim)

GOES = [
    "PySide6/Qt/qml/QtQuick/Controls/Button.qml", "PySide6/qml/QtQml/qmldir",
    "PySide6/Qt/lib/libQt6QuickControls2.so.6", "PySide6/Qt/lib/libQt6QuickControls2Basic.so.6", "PySide6/Qt/lib/libQt6QuickTemplates2.so.6",
    "PySide6/Qt6QuickDialogs2.dll", "PySide6/Qt6Sql.dll", "PySide6/Qt6Test.dll", "PySide6/Qt6Labs.dll", "libQt6QuickLayouts.so.6",
    "PySide6/Qt/plugins/qmltooling/libqmldbg_tcp.so", "PySide6/plugins/tls/qopensslbackend.dll",
    "PySide6/Qt/plugins/networkinformation/libqglib.so", "PySide6/plugins/platforms/qdirect2d.dll",
    "PySide6/libcrypto-3-x64.dll", "PySide6/libssl-3-x64.dll",
    "PySide6/QtOpenGL.abi3.so", "PySide6/QtQuick.pyd", "PySide6/QtQuickWidgets.abi3.so", "PySide6/QtQml.pyd",
    "PySide6/Qt/translations/qtbase_de.qm", "PySide6/translations/qt_help_ru.qm", "PySide6/translations/qtdeclarative_en.qm",
    "PIL/_avif.cpython-310-x86_64-linux-gnu.so", "pillow.libs/libavif-1234.so.16", "PIL/_avif.pyd", "some/thing.pdb",
]
STAYS = [
    # tab support needs Qt Quick and QML themselves, and OpenGL
    "PySide6/Qt6Quick.dll", "PySide6/Qt6Qml.dll", "PySide6/Qt6QmlModels.dll", "PySide6/Qt6QuickWidgets.dll", "PySide6/Qt6OpenGL.dll",
    "PySide6/Qt/lib/libQt6Quick.so.6", "PySide6/Qt/lib/libQt6Qml.so.6", "PySide6/Qt/lib/libQt6QmlModels.so.6",
    "PySide6/Qt/lib/libQt6QuickWidgets.so.6", "PySide6/Qt/lib/libQt6OpenGL.so.6",
    "PySide6/Qt6Core.dll", "PySide6/QtCore.abi3.so", "PySide6/QtWidgets.pyd", "PySide6/Qt6Network.dll", "PySide6/Qt6WebChannel.dll",
    "PySide6/Qt/plugins/platforms/libqxcb.so", "PySide6/plugins/platforms/qwindows.dll", "PySide6/plugins/imageformats/qgif.dll",
    "PySide6/Qt/translations/qtbase_ru.qm", "PySide6/translations/qtbase_en.qm",
    "libcrypto-3.dll", "libssl-3.dll", "libcrypto.so.3",                     # Python's own, for the downloads
    "PIL/_imaging.pyd", "pillow.libs/libwebp-1234.so.7", "gp100mods/data/firmware/manifest.json",
]


def make(app: Path, names):
    for name in names:
        path = app / "_internal" / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"x" * 100)


def left(app: Path):
    inside = app / "_internal"
    return sorted(p.relative_to(inside).as_posix() for p in inside.rglob("*") if p.is_symlink() or p.is_file())


def test_what_goes_and_what_stays(tmp_path, capsys):
    from gp100mods.i18n import LANGUAGES
    stays = [n for n in STAYS if not n.endswith(".qm")] + [f"PySide6/translations/qtbase_{code}.qm" for code in LANGUAGES]
    goes = [n for n in GOES if not any(n.endswith(f"qtbase_{code}.qm") for code in LANGUAGES)]
    make(tmp_path, goes + stays)
    slim.main(tmp_path)
    assert left(tmp_path) == sorted(stays)
    assert not (tmp_path / "_internal/PySide6/Qt/qml").exists() and not (tmp_path / "_internal/some").exists()   # no empty folders
    assert capsys.readouterr().out.startswith("slim: ")


@pytest.mark.skipif(os.name == "nt", reason="links")
def test_links_go_with_their_library_and_kept_ones_stay(tmp_path, monkeypatch):
    stripped = []
    monkeypatch.setattr(slim.subprocess, "run", lambda args, **_: stripped.append(args))
    make(tmp_path, ["PySide6/Qt/lib/libQt6Sql.so.6", "PySide6/Qt/lib/libQt6Quick.so.6", "libpython3.10.so.1.0"])
    inside = tmp_path / "_internal"
    for name in ("libQt6Sql.so.6", "libQt6Quick.so.6"):
        (inside / name).symlink_to(f"PySide6/Qt/lib/{name}")
    slim.main(tmp_path)
    assert left(tmp_path) == ["PySide6/Qt/lib/libQt6Quick.so.6", "libQt6Quick.so.6", "libpython3.10.so.1.0"]
    assert (inside / "libQt6Quick.so.6").read_bytes() == b"x" * 100
    if slim.sys.platform == "linux":
        assert stripped == [["strip", "--strip-unneeded", inside / "libpython3.10.so.1.0"]]


@pytest.mark.skipif(os.name == "nt", reason="links")
def test_a_link_left_without_its_file_stops_the_build(tmp_path):
    make(tmp_path, ["PySide6/Qt/lib/libQt6Sql.so.6"])
    (tmp_path / "_internal" / "sql").symlink_to("PySide6/Qt/lib/libQt6Sql.so.6")
    with pytest.raises(SystemExit, match="links to nothing"):
        slim.main(tmp_path)
