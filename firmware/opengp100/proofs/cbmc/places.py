"""Where things are. MCUX_SDK and CBMC_BIN say it if they are somewhere else."""
import os
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]                  # firmware/opengp100/proofs
TREE = ROOT.parents[2]                                      # the gp100-mods tree this lies in: checked by default
OUT = ROOT / ".out"
SOURCES = "firmware/opengp100/sources"
SDK = Path(os.environ.get("MCUX_SDK") or TREE.parents[1] / "sdk/mcux-sdk")
_unpacked = ROOT / ".tools/cbmc-6.11.0/usr/bin"
BIN = Path(os.environ.get("CBMC_BIN") or (_unpacked if _unpacked.exists() else Path(shutil.which("cbmc") or _unpacked / "cbmc").parent))


def check():
    for what, place, name in (("CBMC 6.11.0", BIN / "cbmc", "CBMC_BIN"), ("NXP's SDK (mcux-sdk)", SDK / "devices/MIMXRT1052", "MCUX_SDK")):
        if not place.exists():
            raise SystemExit(f"{what} is not in {place.parent}: see README.md, or set {name}")
    if not shutil.which("arm-none-eabi-gcc"):
        raise SystemExit("arm-none-eabi-gcc is missing")
