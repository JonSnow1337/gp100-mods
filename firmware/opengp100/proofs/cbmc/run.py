#!/usr/bin/env python3
"""Prove that the firmware's flash code never touches the bootloader or recovery (flash_gate.c), and check the proof itself.

    cbmc/run.py [--app TREE] [--elf gp100_stock_slot.elf]

1. proofs     every function that can erase or write, for every input
2. reached    the proofs really get to the chip (a proof of code that never runs proves nothing)
3. sabotage   twelve bugs put into a copy of the firmware code; each must be caught
4. only door  nothing else in the sources (and in the built firmware, with --elf) calls the chip's erase and write functions
"""
import argparse
import concurrent.futures as futures
import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path

import places
from places import BIN, OUT, ROOT, SDK, SOURCES, TREE

CBMC = BIN / "cbmc"

PROOFS = {  # name: does it get to the chip?
    "start": False, "hook_erase": True, "hook_program": True, "restore_backup": True, "factory_reset_begin": False,
    "factory_reset_step": True, "enter_recovery": True, "last_guard": True, "allowed_list": False,
}
# name: (file, old text, new text, proof that must fail, rule that must catch it)
SABOTAGE = {
    "last guard forgets the lower limit": ("board/flash_storage.c",
        " ||\n        !GP100_FlashStorageMayTouch(address, GP100_FLASH_SECTOR_SIZE))", ")", "last_guard", "RECOVERY"),
    "loops begin where updates write": ("board/flash_storage.c",
        "return (address >= GP100_USER_STORE_BASE &&", "return (address >= 0x002cc000u &&", "last_guard", "FIRMWARE"),
    "loops reach into the cabinets": ("board/flash_storage.c",
        "address < GP100_USER_STORE_END && size <= GP100_USER_STORE_END - address)", "address < 0x00690000u)", "last_guard", "FIRMWARE"),
    "full reset erases loops": ("storage/factory_reset_plan.c",
        "*address = GP100_EXPRESSION_CALIBRATION_FLASH_BASE +", "*address = 0x00320000u +", "factory_reset_step", "LOOPS"),
    "lower limit set to 0": ("board/flash_storage.c",
        "(address >= GP100_FLASH_WRITE_FLOOR && address", "(address >= 0u && address", "last_guard", "RECOVERY"),
    "write without asking the list": ("board/flash_storage.c",
        " ||\n        !GP100_FlashStorageAddressAllowed(address, size))\n    {\n        GP100_FlashStorageReject(address);\n        return false;\n"
        "    }\n    return GP100_FlashStorageProgramPhysicalPage",
        ")\n    {\n        GP100_FlashStorageReject(address);\n        return false;\n    }\n    return GP100_FlashStorageProgramPhysicalPage",
        "hook_program", "RECOVERY"),
    "erase without asking the list": ("board/flash_storage.c",
        "    if (!GP100_FlashStorageAddressAllowed(\n            address, GP100_FLASH_SECTOR_SIZE))", "    if (false)",
        "hook_erase", "IDENTITY"),
    "list forgets that sizes can wrap around": ("board/flash_storage.c",
        "address < BOARD_FLASH_SIZE && size <= BOARD_FLASH_SIZE - address)", "address < BOARD_FLASH_SIZE)", "allowed_list", "LIST"),
    "chip settings not checked at start": ("board/flash_storage.c",
        " ||\n        s_flashConfig.sectorSize != GP100_FLASH_SECTOR_SIZE)", ")", "start", "STATE"),
    "full reset runs one sector too far": ("storage/factory_reset_plan.c",
        "*address = GP100_EXPRESSION_CALIBRATION_FLASH_BASE +", "*address = 0x1000u + GP100_EXPRESSION_CALIBRATION_FLASH_BASE +",
        "factory_reset_step", "IDENTITY"),
    "registers stay open after an erase": ("board/flash_storage.c",
        "        GP100_FlashStorageInvalidate(address, GP100_FLASH_SECTOR_SIZE);\n    }\n    BOARD_SetFlashControllerOpen(false);\n",
        "        GP100_FlashStorageInvalidate(address, GP100_FLASH_SECTOR_SIZE);\n        BOARD_SetFlashControllerOpen(false);\n    }\n",
        "last_guard", "CLOSED"),
    "write with closed registers": ("board/flash_storage.c",
        "    BOARD_SetFlashControllerOpen(true);\n    result = ROM_FLEXSPI_NorFlash_ProgramPage(", "    result = ROM_FLEXSPI_NorFlash_ProgramPage(",
        "hook_program", "OPEN"),
}


def preprocess(src, tag, storage=None, plan=None, defines=()):
    """The same compiler, headers and defines as the firmware build; CBMC gets the result."""
    includes = [src, src / "board", SDK / "CMSIS/Include", SDK / "devices/MIMXRT1052", SDK / "devices/MIMXRT1052/drivers",
                SDK / "devices/MIMXRT1052/xip", SDK / "drivers/common", SDK / "drivers/flexspi", SDK / "drivers/igpio"]
    base = ["arm-none-eabi-gcc", "-E", "-P", "-std=c11", "-mcpu=cortex-m7", "-mthumb", "-mfpu=fpv5-d16", "-mfloat-abi=hard",
            "-DCPU_MIMXRT1052DVL6B", "-DXIP_EXTERNAL_FLASH=1", "-DBOARD_FLASH_SIZE=0x00800000", "-DGP100_STOCK_SLOT_BUILD=1",
            *defines, *(f"-I{p}" for p in includes)]
    out = []
    plan = plan or src / "storage/factory_reset_plan.c"
    storage = storage or src / "board/flash_storage.c"
    for name, file, extra in (("gate", ROOT / "cbmc/flash_gate.c", [f'-DFLASH_STORAGE_C="{storage}"']),
                              ("plan", plan, [f"-I{src / 'storage'}"])):
        target = OUT / f"{tag}_{name}.i"
        subprocess.run([*base, *extra, str(file), "-o", str(target)], check=True)
        out.append(target)
    return out


def cbmc(files, proof):
    """-> (number of checks, texts of the failed ones). Raises if CBMC gave no verdict."""
    run = subprocess.run([CBMC, *files, "--function", f"proof_{proof}", "--arch", "arm", "--os", "none", "--unwind", "18",
                          "--unwinding-assertions", "--json-ui"], capture_output=True, text=True, timeout=600)
    (OUT / f"{files[0].stem}_{proof}.json").write_text(run.stdout)
    results = [r for part in json.loads(run.stdout) for r in part.get("result", [])]
    if run.returncode not in (0, 10) or not results:
        raise RuntimeError(f"{proof}: CBMC gave no verdict (exit {run.returncode}), see .out/{files[0].stem}_{proof}.json")
    bad = [r["description"] for r in results if r["status"] != "SUCCESS"]
    if (run.returncode == 0) != (not bad):
        raise RuntimeError(f"{proof}: CBMC's exit code and results disagree")
    return len(results), bad


def sabotaged(src, number, change):
    file, old, new = change[:3]
    text = (src / file).read_text()
    if text.count(old) != 1:
        raise RuntimeError(f"the code to sabotage is not in {file} exactly once; update SABOTAGE")
    copy = OUT / f"sabotage{number}_{Path(file).name}"
    copy.write_text(text.replace(old, new))
    return preprocess(src, f"sabotage{number}", **{"storage" if "flash_storage" in file else "plan": copy})


def other_doors(src):
    """Source lines outside board/flash_storage.c that name the flash controller or the ROM's flash functions."""
    pattern = re.compile(r"ROM_FLEXSPI|fsl_romapi|FLEXSPI_(?!MAPPED_BASE)[A-Z]\w*\(|FLEXSPI->|0x402A[89]|0x0*20001c|0x0*2106e7", re.I)
    found = []
    for path in sorted(src.rglob("*")):
        rel = path.relative_to(src)
        if path.suffix not in (".c", ".h", ".S") or rel.parts[0].startswith("build") or str(rel) == "board/flash_storage.c":
            continue
        for number, line in enumerate(path.read_text(errors="replace").splitlines(), 1):
            opens = "SetFlashControllerOpen" in line and rel.parts[0] != "board"
            if opens or pattern.search(line):
                found.append(f"{rel}:{number}: {line.strip()}")
    return found


def elf_doors(elf):
    """Functions in the built firmware that use the ROM's erase and write functions, and flash functions that should not be there."""
    text = subprocess.run(["arm-none-eabi-objdump", "-d", "--no-show-raw-insn", str(elf)], check=True, capture_output=True, text=True).stdout
    users, present, current = set(), set(), ""
    for line in text.splitlines():
        head = re.match(r"[0-9a-f]+ <(.+)>:$", line)
        if head:
            current = head[1]
            present.add(current)
            continue
        use = re.search(r"<_*(ROM_FLEXSPI_NorFlash_(?:EraseSector|ProgramPage))(?:_veneer)?(?:\+0x[0-9a-f]+)?>", line)
        if use and use[1] not in current:
            users.add(current)
    unwanted = {n for n in present if re.search(r"ROM_FLEXSPI_NorFlash_(Erase|EraseAll|CommandXfer|UpdateLut)$|^FLEXSPI_(?!(Driver)?IRQHandler$)", n)}
    # Allowed: the SDK's interrupt handler. It only calls a handler set by FLEXSPI_TransferCreateHandle, which would be listed here.
    return users, unwanted


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--app", type=Path, default=TREE, help="the gp100-mods tree to check")
    parser.add_argument("--elf", type=Path, help="also check this built firmware (gp100_stock_slot.elf)")
    args = parser.parse_args()
    places.check()
    src = args.app.resolve() / SOURCES
    OUT.mkdir(exist_ok=True)
    began, failed = time.time(), 0

    def report(ok, text):
        nonlocal failed
        failed += not ok
        print(("  ok    " if ok else "  FAIL  ") + text)

    normal, reach = preprocess(src, "real"), preprocess(src, "reach", defines=["-DREACH"])
    broken = {name: sabotaged(src, i, change) for i, (name, change) in enumerate(SABOTAGE.items(), 1)}
    with futures.ThreadPoolExecutor(max(1, min(6, (os.cpu_count() or 2) // 2))) as pool:
        proofs = {p: pool.submit(cbmc, normal, p) for p in PROOFS}
        reached = {p: pool.submit(cbmc, reach, p) for p, chip in PROOFS.items() if chip}
        caught = {n: pool.submit(cbmc, broken[n], SABOTAGE[n][3]) for n in SABOTAGE}
    print("1. proofs, for every possible input")
    for name, job in proofs.items():
        count, bad = job.result()
        report(not bad, f"{name} ({count} checks)" + "".join(f"\n          {b}" for b in bad))
    print("2. the proofs reach the chip")
    for name, job in reached.items():
        report(any(b.startswith("REACH") for b in job.result()[1]), name)
    print("3. sabotage is caught")
    for name, job in caught.items():
        bad = job.result()[1]
        report(any(b.startswith(SABOTAGE[name][4]) for b in bad), f"{name} -> {SABOTAGE[name][4]}")
    print("4. there is no other way to the chip")
    doors = other_doors(src)
    report(not doors, "sources" + "".join(f"\n          {d}" for d in doors))
    if args.elf:
        users, unwanted = elf_doors(args.elf)
        good = bool(users) and all(u.startswith("GP100_FlashStorage") for u in users) and not unwanted
        report(good, f"built firmware: used by {', '.join(sorted(users)) or 'nobody (?)'}"
               + (f"; should not be there: {', '.join(sorted(unwanted))}" if unwanted else ""))
    print(f"{'FAILED' if failed else 'PASSED'} in {time.time() - began:.0f} s")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
