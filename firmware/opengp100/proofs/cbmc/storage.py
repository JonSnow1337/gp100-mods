#!/usr/bin/env python3
"""Prove that what the player saved survives a power cut (storage.c), and check the proofs.

    cbmc/storage.py [--app TREE] [--only TEXT] [--no-sabotage]

1. proofs     saves, settings, saved loops, shared sectors: any flash content, the power cut anywhere. Each must also reach its code
2. sabotage   bugs put into a copy of the firmware code; each must be caught
One at a time, 1.8 GB. The work is done by messages.py, with the lists below."""
import argparse
import subprocess
import sys
import time
from pathlib import Path

import messages
import places
from messages import tool
from places import BIN, ROOT, SOURCES, TREE

OUT = ROOT / ".out/storage"
# Every byte of the small flash on its own, and only the rules written in storage.c: the memory checks are in the proofs with the real sizes
CUT = ["--max-field-sensitivity-array-size", "1024", "--no-standard-checks"]
UPDATING = ["gp100_sector_journal_keep:keep_check", "gp100_sector_journal_done:done_check", "gp100_flash_bytes_are_erased:erased_check"]
SUM = ["gp100_user_store_crc:crc_check"]
LOOPS = [*SUM, "read_head:head_check", "get16:list_check", "erase:erase_check", "program:program_check"]
ERASED = ["gp100_flash_bytes_are_erased:erased_check"]
RECORD = ["gp100_flash_commit_read:read_check", "gp100_flash_commit_write:write_check", *ERASED]
HARD = [*CUT, "--sat-solver", "cadical"]
PAGE = ["gp100_flash_program_erased_range:page_check"]
# (group, proof): (longest loop + 1, stand-ins for the file's own functions, 0, more for CBMC)
PROOFS = {
    ("record", "page"): (34, [], 0, CUT + ["--unwindset", "gp100_flash_program_erased_range.0:2"]),
    **{("record", p): (100, PAGE, 0, CUT) for p in ("torn_erase_long", "torn_erase_short", "written_long", "written_short")},
    ("presets", "save_first"): (70, RECORD, 0, CUT), ("presets", "save_second"): (70, RECORD, 0, CUT),
    ("settings", "newer"): (70, [], 0, CUT), ("settings", "find_latest"): (70, RECORD, 0, CUT),
    **{("settings", p): (70, [*RECORD, "find_latest:latest_check"], 0, CUT) for p in ("write", "prepare", "next_sector")},
    ("real_record", "read"): (6, [], 0), ("real_record", "write"): (18, [*ERASED, "gp100_flash_program_erased_range:range_check"], 0),
    ("real_presets", "load"): (6, RECORD[:2], 0), ("real_presets", "save"): (6, RECORD, 0),
    ("real_settings", "find_latest"): (74, RECORD[:1], 0),
    **{("real_settings", p): (12, [*RECORD, "find_latest:latest_check"], 0) for p in ("load", "write", "erases")},
    ("whole", "save_first"): (100, PAGE, 0, CUT),
**{("journal", p): (162, ["gp100_sector_journal_done:closed_check"] if p.startswith("recover") else [], 0, HARD + ["--unwindset", "gp100_sector_journal_recover.0:3"]) for p in ("keep", "done", "recover_none", "recover_first", "recover_second", "recover_both")},
    ("update", "erased"): (34, [], 0, CUT), **{("update", p): (34, UPDATING, 0, HARD + ["--unwindset", f"gp100_flash_update.0:3,gp100_flash_update.1:{n},gp100_flash_program_erased_range.0:4"])
                                         for p, n in (("update", 2), ("across", 3))},
    **{("loop_parts", p): (18, SUM, 0) for p in ("read_head", "erase", "program")},
    **{("loops", p): (6, LOOPS, 0, ["--unwindset", "gp100_user_store_begin.0:24,gp100_user_store_write.0:4,gp100_user_store_delete.1:4,gp100_user_store_find.0:4"])
       for p in ("init", "entry", "find", "read", "begin", "write", "finish", "cancel", "delete", "restart", "cut_write", "cut_finish", "cut_delete")},
}
UPDATE, PRESET, SETTINGS = "storage/flash_update.h", "storage/preset_record.h", "storage/settings_record.h"
# The real header with smaller sizes: (file here, real file, [(name, real value, here)])
SMALL = [
    ("flash_update_presets.h", UPDATE, [("GP100_FLASH_SECTOR_SIZE", "0x1000u", "96u"), ("GP100_FLASH_PAGE_SIZE", "0x100u", "32u"),
                                        ("GP100_FLASH_PAGES_PER_SECTOR", "16u", "3u")]),
    ("preset_record_small.h", PRESET, [("GP100_PRESET_RECORD_SIZE", "0x30eu", "9u"), ("GP100_USER_PRESETS", "GP100_TOTAL_LOGICAL_PRESETS", "8u"),
                                       ("GP100_LEGACY_PRESETS", "99u", "3u")]),
    ("preset_store_small.h", "storage/preset_store.h", [("GP100_PRESET_STORE_GROUP_COUNT", "25u", "1u")]),
    ("flash_update_settings.h", UPDATE, [("GP100_FLASH_SECTOR_SIZE", "0x1000u", "64u"), ("GP100_FLASH_PAGE_SIZE", "0x100u", "16u"),
                                         ("GP100_FLASH_PAGES_PER_SECTOR", "16u", "4u")]),
    ("settings_record_small.h", SETTINGS, [
        ("GP100_SETTINGS_SECTOR_COUNT", "9u", "3u"), ("GP100_SETTINGS_RECORD_SIZE", "0x84u", "4u"), ("GP100_SETTINGS_LIMITER_RECORD_SIZE", "0x8cu", "6u"),
        ("GP100_SETTINGS_OUTPUT_RECORD_SIZE", "0x90u", "8u"), ("GP100_SETTINGS_DSP_BYTES", "3u", "1u"), ("GP100_SETTINGS_TEMPO_BYTES", "4u", "1u"),
        ("GP100_SETTINGS_BALANCE_BYTES", "2u", "1u"), ("GP100_SETTINGS_CLICK_BYTES", "6u", "1u"),
        ("GP100_SETTINGS_OUTPUTS_BYTES", r"\(8u \* 2u \+ GP100_SYSEX_GLOBAL_PARAMETER_COUNT \* 4u\)", "2u"),
        ("GP100_SETTINGS_TUNER_BYTES", r"\(2u \+ GP100_TUNER_OWN_COUNT \* \(1u \+ GP100_TUNER_MAX_STRINGS\)\)", "2u")]),
    ("flash_update_journal.h", UPDATE, [("GP100_FLASH_SECTOR_SIZE", "0x1000u", "40u"), ("GP100_FLASH_PAGE_SIZE", "0x100u", "20u"),
                                        ("GP100_FLASH_PAGES_PER_SECTOR", "16u", "2u")]),
    ("flash_update_plain.h", UPDATE, [("GP100_FLASH_SECTOR_SIZE", "0x1000u", "16u"), ("GP100_FLASH_PAGE_SIZE", "0x100u", "8u"),
                                      ("GP100_FLASH_PAGES_PER_SECTOR", "16u", "2u")]),
    ("flash_update_loops.h", UPDATE, [("GP100_FLASH_SECTOR_SIZE", "0x1000u", "512u"), ("GP100_FLASH_PAGES_PER_SECTOR", "16u", "2u")]),
    ("user_store_small.h", "storage/user_store.h", [("GP100_USER_STORE_END", r"UINT32_C\(0x00680000\)", "UINT32_C(0x00320a00)"),
                                                     ("GP100_USER_STORE_ENTRIES", "64u", "3u")]),
]
# what: (file, old, new, the proof that must fail)
COMMIT, PSTORE, SSTORE, USER, FLASH, JOURNAL = (f"storage/{n}.c" for n in ("flash_commit", "preset_store", "settings_store", "user_store", "flash_update", "sector_journal"))
SABOTAGE = {
    "preset written over its only copy": (PSTORE, "(current == first ? GP100_FLASH_SECTOR_SIZE : 0u)", "(current == first ? 0u : GP100_FLASH_SECTOR_SIZE)", ("presets", "save_first")),
    "preset saved with the old number": (PSTORE, "PRESET_STORE_TAG, generation + 1u)", "PRESET_STORE_TAG, generation)", ("presets", "save_second")),
    "second region written into the first": (PSTORE, "(in_first ? GP100_PRESET_STORE_BASE : GP100_PRESET_STORE2_BASE)", "GP100_PRESET_STORE_BASE", ("real_presets", "save")),
    "number without its opposite": (COMMIT, "        read_word(commit + GENERATION_INVERSE_OFFSET) != ~sequence ||\n", "", ("record", "torn_erase_short")),
    "checksum not compared": (COMMIT, "        gp100_crc32(slot, payload_size) != crc) {", "        false) {", ("record", "torn_erase_long")),
    "page filled up with zeros": (FLASH, "memset(page_workspace, 0xff, GP100_FLASH_PAGE_SIZE);", "memset(page_workspace, 0x00, GP100_FLASH_PAGE_SIZE);", ("record", "page")),
    "settings erase their own sector": (SSTORE, "slot = has_current ? sector_end % SETTINGS_STORE_SLOT_COUNT : 0u;", "slot = has_current ? sector_end - GP100_SETTINGS_STORE_SLOTS_PER_SECTOR : 0u;", ("settings", "write")),
    "settings written over a broken record": (SSTORE, "    for (; slot < sector_end; ++slot) {\n", "    for (; slot < sector_end; ++slot) {\n        break;\n", ("settings", "write")),
    "start erases every settings sector": (SSTORE, "sector != latest / GP100_SETTINGS_STORE_SLOTS_PER_SECTOR &&\n", "true &&\n", ("settings", "prepare")),
    "sector after the last one": (SSTORE, " % GP100_SETTINGS_SECTOR_COUNT * GP100_FLASH_SECTOR_SIZE;", " * GP100_FLASH_SECTOR_SIZE;", ("settings", "next_sector")),
    "sector in two entries": (USER, "if (sector >= GP100_USER_STORE_SECTORS || is_used(store, sector)) {", "if (sector >= GP100_USER_STORE_SECTORS) {", ("loops", "init")),
    "used sector taken for a new loop": (USER, "} while (is_used(store, sector));", "} while (false);", ("loops", "begin")),
    "loop read past its end": (USER, " || size > entry->length - offset) {", ") {", ("loops", "read")),
    "loop piece in the wrong sector": (USER, "const size_t sector = store->list[index];", "const size_t sector = store->list[index] + 1u;", ("loops", "cut_write")),
    "deleted loop keeps its sectors": (USER, "        release(store, &entry);         /* reads the list: before the erase */\n", "", ("loops", "delete")),
    "failed delete loses the sectors": (USER, "                (void)claim(store, &entry);\n", "", ("loops", "delete")),
    "head with any number of sectors": (USER, "entry->length != 0u && entry->sectors < GP100_USER_STORE_SECTORS && ", "entry->length != 0u && ", ("loop_parts", "read_head")),
    "shared sector without the journal": (FLASH, "const bool shared = hooks->journal != 0u &&", "const bool shared = hooks->journal == 0u &&", ("update", "update")),
    "neighbours behind it forgotten": (FLASH, "!gp100_flash_bytes_are_erased(workspace + behind, GP100_FLASH_SECTOR_SIZE - behind)", "false", ("update", "update")),
    "journal: copy not checked": (JOURNAL, "gp100_crc32(workspace, GP100_FLASH_SECTOR_SIZE) == get32(head + kDataCrc)", "true", ("journal", "recover_none")),
    "journal: old copy still there": (JOURNAL, "    if (!is_erased(hooks, hooks->journal, GP100_FLASH_PAGES_PER_SECTOR) && !hooks->erase_sector(hooks->context, hooks->journal)) {\n        return false;\n    }\n", "", ("journal", "keep")),
    "journal: a copy that stays open": (JOURNAL, "    return hooks->erase_sector(hooks->context, hooks->journal) && is_erased(hooks, hooks->journal, GP100_FLASH_PAGES_PER_SECTOR);", "    return true;", ("journal", "done")),
    "start erases a copy another entry needs": (JOURNAL, "(void)mark_closed(hooks, page);     /* the copy", "(void)gp100_sector_journal_done(hooks, page);     /* the copy", ("journal", "recover_second")),
    "save ignores a copy that stays open": (FLASH, "if (shared && !gp100_sector_journal_done(hooks, journal_page)) {", "if (shared && !gp100_sector_journal_done(hooks, journal_page) && false) {", ("update", "update")),
}


def build(src, tag, group, name, swaps, small, first=None):
    """The firmware's compiler for the #includes, then CBMC's program."""
    gcc = ["arm-none-eabi-gcc", "-std=gnu11", "-mcpu=cortex-m7", "-mthumb", "-mfpu=fpv5-d16", "-mfloat-abi=hard", f"-DGROUP_{group}",
           *(f"-I{i}" for i in [*([first] if first else []), src, src / "storage", OUT / "small"]), ROOT / "cbmc/storage.c"]
    base = OUT / tag
    tool(*gcc, "-E", "-P", "-o", f"{base}.i")
    tool(BIN / "goto-cc", "-m32", "-funsigned-char", "-c", f"{base}.i", "-o", f"{base}.2", "--function", f"proof_{name}",
         env={"PATH": f"{BIN}:/usr/bin:/bin"})
    for swap in swaps:
        tool(BIN / "goto-instrument", "--replace-calls", swap, f"{base}.2", f"{base}.3")
        Path(f"{base}.3").replace(f"{base}.2")
    return Path(f"{base}.2")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--app", type=Path, default=TREE, help="the gp100-mods tree to check")
    parser.add_argument("--only", default="", help="only what has this in its name, e.g. presets")
    parser.add_argument("--no-sabotage", action="store_true")
    args = parser.parse_args()
    places.check()
    src = args.app.resolve() / SOURCES
    began, failed = time.time(), 0
    for name, value in {"OUT": OUT, "PROOFS": PROOFS, "SMALL": SMALL, "SABOTAGE": SABOTAGE, "MEMORY": 1_800_000_000, "build": build}.items():
        setattr(messages, name, value)
    messages.small_headers(src)
    jobs = [(" ".join(k), lambda k=k: messages.prove(src, k), False) for k in PROOFS if args.only in " ".join(k)]
    if not args.no_sabotage:
        jobs += [(w, lambda n=n, w=w: messages.sabotaged(src, n, w), True) for n, w in enumerate(SABOTAGE, 1)
                 if args.only in w + " " + " ".join(SABOTAGE[w][3])]
    title = None
    for name, job, bug in jobs:
        if title != bug:
            title = bug
            print("2. sabotage is caught" if bug else "1. proofs, for any flash content and a power cut at any moment")
        try:
            if bug:
                bad, seconds = job()
                ok, more, bad = bool(bad), f"{bad[0]}, {seconds:.0f} s" if bad else "NOT CAUGHT", []
            else:
                count, bad, seconds = job()
                ok, more = not bad, f"{count} checks, {seconds:.0f} s"
        except RuntimeError as error:
            ok, more, bad = False, str(error), []
        failed += not ok
        print(("  ok    " if ok else "  FAIL  ") + f"{name} ({more})" + "".join(f"\n          {b}" for b in bad[:6]), flush=True)
    print(f"{'FAILED' if failed else 'PASSED'} in {time.time() - began:.0f} s")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
