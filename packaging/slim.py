"""Takes out of a packaged app what PyInstaller packs along but the app never uses, about a fifth of the download.
Used by build-app.sh and build-windows.ps1: python packaging/slim.py dist/GP100FirmwareBuilder

The tab support (web_engine.py) needs Qt Quick and QML themselves, but none of their controls. The self-test with GP100_SELFTEST_TABS=1 shows if
too much is gone."""
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "src"))
from gp100mods.i18n import LANGUAGES  # noqa: E402

LIBRARY = r"(.*/)?(lib)?Qt6(%s)\w*(\.dll|\.so[.\d]*)"
UNUSED = [re.compile(p) for p in (
    r"PySide6/(Qt/)?qml/.*",                                                                  # ready-made controls for QML apps
    LIBRARY % ("QuickControls2|QuickDialogs2|QuickTemplates2|QuickLayouts|QuickEffects|QuickParticles|QuickShapes|QuickTimeline|QuickVectorImage|"
               "QuickTest|Labs|QmlCore|QmlLocalStorage|QmlNetwork|QmlXmlListModel|Sql|Test|WaylandCompositor"),
    r"PySide6/(Qt/)?plugins/(qmltooling|tls|networkinformation)/.*",                          # the app's downloads use Python's own SSL
    r"PySide6/plugins/platforms/qdirect2d\.dll",
    r"(PySide6/)?lib(crypto|ssl)-3-x64\.dll",                                                 # Qt's; Python has its own
    r"PySide6/Qt(OpenGL|Quick|QuickWidgets|Qml)(\.abi3\.so|\.pyd)",                           # Python's side of them
    rf"PySide6/(Qt/)?translations/(?!qtbase_({'|'.join(LANGUAGES)})\.qm).*",                  # main.py loads qtbase_*
    r"PIL/_avif\..*", r"(pillow\.libs/)?libavif-.*",
    r".*\.pdb",
)]


def main(app: Path):
    inside = app / "_internal"
    before = size(app)
    for file in [f for f in inside.rglob("*") if f.is_symlink() or f.is_file()]:
        if any(p.fullmatch(file.relative_to(inside).as_posix()) for p in UNUSED):
            file.unlink()
    for folder in sorted((f for f in inside.rglob("*") if f.is_dir() and not f.is_symlink()), reverse=True):
        if not any(folder.iterdir()):
            folder.rmdir()
    lost = [f.name for f in inside.rglob("*") if f.is_symlink() and not f.exists()]
    if lost:
        sys.exit(f"links to nothing: {lost}")
    if sys.platform == "linux":                        # three quarters of GitHub's libpython is for debuggers
        for file in inside.glob("libpython3*.so*"):
            subprocess.run(["strip", "--strip-unneeded", file], check=True)
    print(f"slim: {before / 1e6:.0f} -> {size(app) / 1e6:.0f} MB")


def size(folder: Path) -> int:
    return sum(f.stat().st_size for f in folder.rglob("*") if f.is_file() and not f.is_symlink())


if __name__ == "__main__":
    main(Path(sys.argv[1]))
