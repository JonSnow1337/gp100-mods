"""One version for the app and the firmware it ships: the app's first three numbers are the bundled firmware's version, a fourth
number (0.5.0.1) is for app-only fixes."""
import json
import re
from pathlib import Path

import gp100mods

ROOT = Path(__file__).resolve().parents[1]


def test_app_version_starts_with_the_firmware_version():
    firmware = (ROOT / "firmware/opengp100/sources/VERSION").read_text().strip()
    assert re.fullmatch(r"\d+\.\d+\.\d+", firmware)
    assert re.fullmatch(re.escape(firmware) + r"(\.\d+)?", gp100mods.__version__)
    assert re.search(r'^version = "([^"]+)"', (ROOT / "pyproject.toml").read_text(), re.M).group(1) == gp100mods.__version__


def test_bundled_firmware_is_the_source_version():
    firmware = (ROOT / "firmware/opengp100/sources/VERSION").read_text().strip()
    manifest = json.loads((ROOT / "src/gp100mods/data/firmware/manifest.json").read_text())["firmwares"]
    assert [f["version"] for f in manifest] == [firmware]


