#!/usr/bin/env python3
"""Prove that a preset record with any content never makes the firmware read or write outside its memory (presets.c), and check the proofs.

    cbmc/presets.py [--app TREE] [--only TEXT] [--no-sabotage] [--open]

NOT FINISHED: some proofs have no answer yet, and the planted bugs were never run. --open: only the proofs that have not passed since presets.c was changed.

1. proofs     every function that reads or changes a preset, for every content of the 782 bytes. Each must also reach its code
2. sabotage   bugs put into a copy of the firmware code; each must be caught
One at a time, 1.8 GB. How a proof is run is the code of messages.py."""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path

import messages
import places
from places import BIN, ROOT, SDK, SOURCES, TREE

FLAT = messages.FLAT
OUT = ROOT / ".out/presets"
LIBRARY = "mem(cpy|move|set|cmp)|str(len|cmp)|f(min|max|abs|loor)f"
CADICAL = ["--sat-solver", "cadical"]

LOOPS = "shift_bytes.0:50,shift_bytes.1:50,fill_bytes.0:50,chain_ok.1:50,gp100_preset_validate.0:140,packed_layout_valid.1:50"
SHAPES = ["--max-field-sensitivity-array-size", "200", "--object-bits", "12"]
BLOCK = ["read_block:block_check"]
EDIT = ["knob_word:one_word_check", "declared_slots:all_slots_check", "knob_value:value_check", "drop_cabinet_leftovers:leftovers_check", "gp100_patch_chain_cpu:cpu_check"]
ONCE = EDIT + ["validate_chain:chain_ok_check", "read_block:known_block_check"]
ANY = BLOCK + ["gp100_patch_block_at:any_block_at_check", "flags_byte:flags_check", "write_block:write_block_check", "packed_at_id:id_check",
               "gp100_patch_chain_cpu:cpu_check", "validate_chain:validate_check", "pack_chain:pack_check"]
LINKS = ["read_links:read_links_check", "write_links:write_links_check", "drop_links:drop_links_check", "gp100_patch_update:update_check",
         "gp100_patch_knob_switch_remove:switch_remove_check", "drop_knob_switches:drop_switches_check"]
CRC = ["gp100_preset_update_crc:stamp_check", "gp100_preset_validate:crc_fits_check"]
# (group, proof): (longest loop + 1, stand-ins for the file's own functions, SMALL or FEW tables, more for CBMC)
PROOFS = {
    ("chain", "length"): (17, [], ""),
    ("chain", "position"): (96, ["packed_length:length_check"], ""),
    ("chain", "id"): (28, ["packed_length:length_check"], "SMALL"),
    ("chain", "block"): (17, ["packed_at_id:id_check", "toe_switches:toe_check", "drop_cabinet_leftovers:leftovers_check"], ""),
    ("chain", "block_at"): (17, ["packed_length:length_check", "packed_at_position:position_check", "read_block:block_check"], ""),
    ("chain", "links"): (5, [], ""),
    ("chain", "knob_switches"): (8, [], ""),
    ("chain", "word"): (6, [], ""), ("chain", "declared"): (12, [], ""), ("chain", "encode"): (17, ["knob_word:word_check"], ""),
    ("chain", "fitting"): (17, ["packed_encode:encode_check", "declared_slots:declared_check"], ""),
    ("chain", "splice"): (5, ["packed_at_position:used_check"], ""), ("chain", "write_links"): (5, [], ""),
    ("chain", "flags"): (17, ["packed_at_id:id_check"], ""), ("chain", "leftovers"): (12, [], ""), ("chain", "targets"): (17, BLOCK, ""),
    ("chain", "midi_switch"): (17, BLOCK, ""), ("chain", "init"): (5, [], ""),
    ("chain", "cost"): (17, [], ""),
    ("chain", "chain_cpu"): (257, ["read_block:same_block_check", "gp100_patch_block_at:block_at_check", "cpu_cost:cost_check"], "FEW"),
    ("chain", "slot_cost"): (34, ["cpu_cost:cost_check"], ""), ("chain", "shed"): (6, ["gp100_patch_slot_cpu_cost:slot_cost_check"], "SMALL"),
    ("chain", "limits"): (4, [], ""), ("chain", "usage"): (257, ["gp100_patch_block_at:block_at_check"], "FEW"),
    **{("chain", edit): (6, ONCE, "SMALL", SHAPES + ["--unwindset", f"proof_{edit}.{loop}:{cases},{LOOPS}"])
       for edit, loop, cases in (("move", 2, 65), ("remove", 1, 65), ("remove_long", 1, 257), ("insert", 1, 65), ("replace", 1, 65))},
    ("chain", "import"): (6, ONCE + ["packed_layout_valid:layout_check", "all_effects_known:layout_check"], "SMALL", SHAPES + ["--unwindset", f"proof_import.1:10,gp100_patch_import.2:50,{LOOPS}"]),
    **{("chain", edit): (8, ONCE, "SMALL", SHAPES + ["--unwindset", LOOPS]) for edit in ("insert_plain", "insert_third", "remove_plain", "move_plain")},
    ("chain", "valid"): (6, EDIT, "SMALL", SHAPES + ["--unwindset", f"proof_valid.1:65,{LOOPS}"]),
    **{("chain", f"keep_{edit}"): (6, ONCE, "SMALL", SHAPES + ["--unwindset", f"proof_keep_{edit}.1:65,{LOOPS}"])
       for edit in ("update_0", "update_2", "update_3", "footswitch", "midi_apply", "midi_set", "expression", "switch_set")},
    ("chain", "walk"): (9, ["packed_length:steady_length_check"], "SMALL"),
    ("chain", "write_block"): (17, ["packed_at_id:walk_id_check", "packed_at_position:walk_end_check", "packed_length:walk_length_check",
                                    "encode_fitting:fitting_check"], ""),
    ("chain", "pack"): (17, ["encode_fitting:fitting_check"], ""),
    **{("chain", f"any_{edit}"): (loops, ANY + [swap for swap in LINKS if edit not in swap], "FEW" if loops == 257 else "") for edit, loops in (("update", 17), ("turn", 17), ("replace", 17), ("expression_set", 17),
       ("expression_clear", 17), ("expression_mode", 17), ("switch_set", 17), ("switch_remove", 17), ("switch_state", 17), ("footswitch", 257),
       ("midi_apply", 257))},
    **{("chain", f"any_{edit}_plain"): (17, ["is_packed:plain_check", "gp100_patch_block_at:plain_block_at_check", "packed_at_position:position_check",
                                         "packed_splice:splice_check", "encode_fitting:fitting_check", "memset:memset_check"] + ANY + LINKS, "") for edit in ("insert", "remove", "move")},
    ("chain", "any_validate"): (257, ["gp100_patch_block_at:any_block_at_check", "packed_layout_valid:layout_check", "gp100_patch_chain_cpu:cpu_check"], ""),
    ("record", "texts"): (62, [], ""), ("record", "families"): (17, [], ""), ("record", "select"): (17, [], ""), ("record", "knob"): (17, [], ""), ("record", "controls"): (5, [], ""),
    ("record", "crc"): (66, [], ""), ("record", "checksum"): (22, [], "TINY"),
    ("normalize", "normalize"): (17, ["normalize_algorithms:algorithms_check"], ""), ("normalize", "algorithms"): (7, [], "FIVE", ["--unwindset", "normalize_algorithms.1:3,has_leftover_knobs.0:3"]), ("normalize", "range"): (17, [], ""),
    ("order", "load"): (9, [], "SHORT"), ("order", "song"): (9, [], "SHORT"), ("order", "songs"): (9, ["gp100_preset_order_song:song_check"], "SHORT"),
    ("order", "set_song"): (9, [], "SHORT"), ("order", "move_preset"): (9, [], "SHORT"), ("order", "save"): (20, [], "SHORT"),
    ("rules", "apply"): (66, ["gp100_effect_available:available_check", "gp100_fx_slot_info:slot_check", "gp100_effect_parameter_rule:rule_check",
                              "tempo_sync_selector_slot:selector_check"], "", ["--unwindset", "gp100_effect_apply_parameter_change.0:11"]),
    ("rules", "available"): (66, [], ""), ("rules", "index"): (66, ["gp100_effect_available:any_available_check"], ""),
    ("rules", "default"): (66, ["gp100_effect_available:any_available_check"], ""),
    **{("rules", p): (66, ["gp100_effect_available:available_check", "gp100_fx_slot_info:slot_check"], "",
       ["--unwindset", "gp100_effect_parameter_index_for_storage_slot.0:11,gp100_effect_apply_parameter_change.0:11,gp100_effect_tempo_sync_selector_slots.0:11"])
       for p in ("id", "count", "sync", "rule", "beats")},
    ("runtime", "native"): (17, [], "FEW"), ("runtime", "apply_stock"): (17, [], ""), ("runtime", "sync_stock"): (17, [], "", ["--unwindset", "memcmp.0:62"]),
    ("runtime", "effect_chain"): (34, [], ""), ("runtime", "process"): (34, [], ""), **{("runtime", p): (17, [], "") for p in ("enable", "choose", "target")}, ("runtime", "tap"): (11, ["gp100_patch_is_native:yes_check"], "TWO"), ("runtime", "tap_stock"): (11, ["gp100_patch_is_native:no_check"], "THREE"),
    **{("recall", p): (17, CRC, "") for p in ("load", "consumers", "download", "names", "action")},
    ("extra", "clamp"): (20, ["from_tempo:tempo_check"], ""),
    ("recall", "stored"): (17, CRC + ["gp100_preset_runtime_load_and_recall:recall_check"], ""),
}
PROOFS = {key: (loops, swaps, small, [*(more[0] if more else []), "--drop-unused-functions"]) for key, (loops, swaps, small, *more) in PROOFS.items()}
# The real file with shorter tables: (file here, real file, [(name, real value, here)])
SMALL = [
    ("preset_record_short.h", "storage/preset_record.h", [("GP100_TOTAL_LOGICAL_PRESETS", "198u", "6u"), ("GP100_LEGACY_PRESETS", "99u", "3u")]),
    ("preset_record_tiny.h", "storage/preset_record.h", [("GP100_PRESET_RECORD_SIZE", "0x30eu", "0x8u"), ("GP100_PRESET_CRC_OFFSET", "0x30au", "0x4u")]),
    ("preset_record_five.h", "storage/preset_record.h", [("GP100_EFFECT_FAMILY_COUNT", "9u", "5u"), ("GP100_PARAMETERS_PER_FAMILY", "15u", "2u")]),
    ("preset_record_three.h", "storage/preset_record.h", [("GP100_PARAMETERS_PER_FAMILY", "15u", "3u")]),
    ("preset_record_two.h", "storage/preset_record.h", [("GP100_PATCH_MAX_BLOCKS", "32u", "2u"), ("GP100_PARAMETERS_PER_FAMILY", "15u", "3u")]),
    ("preset_record_few.h", "storage/preset_record.h", [("GP100_PATCH_MAX_BLOCKS", "32u", "4u")]),
    ("preset_record_small.h", "storage/preset_record.h", [
        ("GP100_PATCH_MAX_BLOCKS", "32u", "4u"), ("GP100_PARAMETERS_PER_FAMILY", "15u", "1u"), ("GP100_PRESET_RECORD_SIZE", "0x30eu", "0x8au"),
        ("GP100_PRESET_CRC_OFFSET", "0x30au", "0x86u")]),
    ("patch_chain_small.h", "storage/patch_chain.h", [("GP100_PATCH_V1_BLOCKS", "8u", "2u"), ("GP100_PATCH_CHAIN_END", "0x240u", "0x38u")]),
    ("patch_chain_small.c", "storage/patch_chain.c", [
        ("BLOCK_SIZE", "68", "12"), ("MIDI_SWITCH_START", "0x260", "0x60"), ("COMMON_FIELDS_START", "0x272", "0x64"), ("KNOB_SWITCH_START", "0x286", "0x66"),
        ("KNOB_SWITCH_END", "0x29e", "0x7e"), ("KNOB_SWITCH_TAG_AT", "0x2a6", "0x80"), ("CHAIN_MAGIC", "0x308", "0x84")]),
]
# what: (file, old, new, the proof that must fail)
CHAIN, LIVE = "storage/patch_chain.c", "protocol/midi/sysex/vendor_sysex_live.c"
SABOTAGE = {
    "block past the chain's place": (CHAIN, "        if (at > CHAIN_END) {\n            return 0u;\n        }\n", "", ("chain", "length")),
    "any number of expression links": (CHAIN, "index >= GP100_PATCH_EXPRESSION_LINKS || data[0] != EXP_TAG", "data[0] != EXP_TAG", ("chain", "links")),
    "any number of knobs on footswitches": (CHAIN, "index >= GP100_PATCH_KNOB_SWITCHES || !has_knob_switches(preset)", "!has_knob_switches(preset)", ("chain", "knob_switches")),
    "block id not checked": (CHAIN, "        if (id >= GP100_PATCH_V1_BLOCKS) {\n            return false;\n        }\n        const uint8_t *record = &preset->bytes[block_offset(id)];",
        "        const uint8_t *record = &preset->bytes[block_offset(id)];", ("chain", "block")),
    "no look at the room left": (CHAIN, "if (used == 0u || used + length - old_length > CHAIN_END) {", "if (used == 0u) {", ("chain", "splice")),
    "knob of a cabinet one too far": (CHAIN, "block.parameters[link.parameter + 1u] = 1.0f;", "block.parameters[link.parameter + 7u] = 1.0f;", ("chain", "chain_cpu")),
    "removed block leaves its end behind": (CHAIN, "        memset(&preset->bytes[used - (old_length - length)], 0, old_length - length);\n", "", ("chain", "remove")),
    "moved block lands one too far": (CHAIN, "for (size_t i = 0; i < to; ++i) {\n            target += packed_length", "for (size_t i = 0; i <= to; ++i) {\n            target += packed_length", ("chain", "move")),
    "MIDI switch without a new checksum": (CHAIN, "    write_midi_switch(preset, block_id, midi_switch);\n    gp100_preset_update_crc(preset);\n", "    write_midi_switch(preset, block_id, midi_switch);\n", ("chain", "keep_midi_set")),
    "name one letter too long": ("storage/preset_record.c", "for (index = 0u; index < field_size; ++index) {\n        uint8_t byte = record->bytes", "for (index = 0u; index <= field_size; ++index) {\n        uint8_t byte = record->bytes", ("record", "texts")),
    "position of an effect not checked": ("storage/preset_record.c", "    if (value >= GP100_EFFECT_FAMILY_COUNT) {\n        return false;\n    }\n    *position", "    *position", ("runtime", "effect_chain")),
    "repair of a knob that does not exist": ("storage/preset_normalize.c", " ||\n                    rule.storage_slot >= GP100_PARAMETERS_PER_FAMILY) {", ") {", ("normalize", "algorithms")),
    "order with a preset that does not exist": ("storage/preset_order.c", "slot >= count || seen[slot]", "seen[slot]", ("order", "load")),
    "scene that does not exist": ("storage/preset_order.c", "scene <= GP100_USER_PRESETS && ", "", ("order", "load")),
    "effect number one too far": ("audio/effects/effect_catalog.c", "|| algorithm_index >= 64u)", "|| algorithm_index > 64u)", ("rules", "available")),
    "broken chain played all the same": ("audio/effects/effect_runtime.c", "            return false;          /* nothing written yet */", "            break;", ("runtime", "native")),
    "knob value not limited": ("audio/effects/extra/extra_run.c", "value >= knob->minimum ? value : knob->minimum", "value", ("extra", "clamp")),
    "names of too many presets": (LIVE, "raw[1] > GP100_OG_EDIT_NAMES_MAX ||", "", ("recall", "names")),
}


def shorten(src, first):
    """Writes the files of SMALL, from `first` (a copy with a bug in it) where it has them."""
    for name, real, values in SMALL:
        text = (first / real if first and (first / real).exists() else src / real).read_text()
        for constant, old, new in values:
            text, count = re.subn(rf"(#define {constant}\s+|\b{constant} = ){old}\b", rf"\g<1>{new}", text)
            if count != 1:
                raise RuntimeError(f"{constant} is not {old} in {real} any more; update SMALL")
        (OUT / "small" / name).write_text(text)


def build(src, tag, group, name, swaps, small, first=None):
    """The same compiler, headers and defines as the firmware build -> CBMC's program. What nobody defines gives and changes anything."""
    includes = [*([first] if first else []), src, src / "storage", src / "app", src / "board", src / "protocol/midi", src / "protocol/midi/sysex",
                src / "audio/effects", src / "audio/effects/builder", src / "audio/effects/nam", OUT / "small", SDK / "CMSIS/Include",
                SDK / "devices/MIMXRT1052", SDK / "devices/MIMXRT1052/drivers", SDK / "devices/MIMXRT1052/xip", SDK / "drivers/common", SDK / "drivers/igpio"]
    gcc = ["arm-none-eabi-gcc", "-std=gnu11", "-mcpu=cortex-m7", "-mthumb", "-mfpu=fpv5-d16", "-mfloat-abi=hard", "-DCPU_MIMXRT1052DVL6B",
           "-DXIP_EXTERNAL_FLASH=1", "-DBOARD_FLASH_SIZE=0x00800000", "-DGP100_STOCK_SLOT_BUILD=1", "-D__builtin_isfinite(x)=__CPROVER_isfinitef(x)",
           f"-DGROUP_{group}", *([f"-D{small}"] if small else []), *(f"-I{i}" for i in includes), ROOT / "cbmc/presets.c"]
    base = OUT / tag
    shorten(src, first)
    messages.tool(*gcc, "-E", "-P", "-o", f"{base}.i")
    wrong = [line for line in subprocess.run([str(c) for c in gcc] + ["-fsyntax-only", "-D__CPROVER_allocate(size, zero)=((void *)0)"], capture_output=True, text=True).stderr.splitlines()
             if "incompatible-pointer-types" in line or "int-conversion" in line or "conflicting types" in line]
    if wrong:
        raise RuntimeError(f"wrong types: {wrong[0]}")
    goto_cc = [BIN / "goto-cc", "-m32", "-funsigned-char"]
    path = {"PATH": f"{BIN}:/usr/bin:/bin"}
    messages.tool(*goto_cc, "-c", f"{base}.i", "-o", f"{base}.1", "--function", f"proof_{name}", env=path)
    if group == "rules":      # with the descriptors of OpenGP100's own effects
        effects = []
        (OUT / "extra").mkdir(exist_ok=True)
        for source in sorted((src / "audio/effects/extra").glob("*.c")):
            effects.append(OUT / "extra" / f"{source.stem}.o")
            if effects[-1].exists() and effects[-1].stat().st_mtime > source.stat().st_mtime:
                continue
            messages.tool(*gcc[:-1], source, "-E", "-P", "-o", effects[-1].with_suffix(".i"))
            messages.tool(*goto_cc, "-c", effects[-1].with_suffix(".i"), "-o", effects[-1], env=path)
        messages.tool(*goto_cc, f"{base}.1", *effects, "-o", f"{base}.2", "--function", f"proof_{name}", env=path)
        Path(f"{base}.2").replace(f"{base}.1")
    # CBMC brings its own memcpy and the like, which check both sides; a generated body would do next to nothing in their place.
    for step in (["--generate-function-body", rf"^(?!nondet_|__CPROVER|__builtin|({LIBRARY})$).*", "--generate-function-body-options", "havoc,params:.*"],
                 *(["--replace-calls", swap] for swap in swaps)):
        messages.tool(BIN / "goto-instrument", *step, f"{base}.1", f"{base}.2")
        Path(f"{base}.2").replace(f"{base}.1")
    return Path(f"{base}.1").replace(f"{base}.2")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--app", type=Path, default=TREE, help="the gp100-mods tree to check")
    parser.add_argument("--only", default="", help="only what has this in its name, e.g. chain or 'order'")
    parser.add_argument("--no-sabotage", action="store_true")
    parser.add_argument("--open", action="store_true", help="only the proofs without a pass for this presets.c")
    args = parser.parse_args()
    places.check()
    src = args.app.resolve() / SOURCES
    messages.OUT, messages.SMALL, messages.PROOFS, messages.SABOTAGE, messages.build = OUT, [], PROOFS, SABOTAGE, build
    messages.MEMORY = 1_800_000_000
    # CBMC compiles its library for 32 bit; the headers for that come with the ARM compiler.
    found = re.search(r'"(/[^"]*)/string\.h"', messages.tool("arm-none-eabi-gcc", "-E", "-xc", "-", input="#include <string.h>\n").stdout)
    os.environ["C_INCLUDE_PATH"] = found[1]
    began, failed = time.time(), 0
    messages.small_headers(src)
    profile = src / "build-host/generated/gp100_effect_profile.h"
    (OUT / "small/gp100_effect_profile.h").write_text(profile.read_text() if profile.exists() else "#include <stdint.h>\n#define GP100_PROFILE_FULL 1\n")
    results, version = OUT / "results.json", hashlib.sha256((ROOT / "cbmc/presets.c").read_bytes()).hexdigest()[:12]
    passed = json.loads(results.read_text()) if results.exists() else {}
    keys = [k for k in PROOFS if args.only in " ".join(k) and not (args.open and passed.get(" ".join(k)) == version)]
    bugs = [] if args.no_sabotage else [(n, w) for n, w in enumerate(SABOTAGE, 1) if args.only in w + " " + " ".join(SABOTAGE[w][3])]
    for title, jobs in (("1. proofs, for every possible record", keys), ("2. sabotage is caught", bugs)):
        print(title)
        for job in jobs:
            try:
                if jobs is keys:
                    label = " ".join(job)
                    count, bad, seconds = messages.prove(src, job)
                    ok, more = not bad, f"{count} checks, {seconds:.0f} s"
                    if ok:
                        passed[label] = version
                        results.write_text(json.dumps(passed, indent=1))
                else:
                    label = job[1]
                    bad, seconds = messages.sabotaged(src, *job)
                    ok, more, bad = bool(bad), f"{bad[0]}, {seconds:.0f} s" if bad else "NOT CAUGHT", []
            except RuntimeError as error:
                ok, more, bad = False, str(error), []
            failed += not ok
            print(("  ok    " if ok else "  FAIL  ") + f"{label} ({more})" + "".join(f"\n          {b}" for b in bad[:8]), flush=True)
    print(f"{'FAILED' if failed else 'PASSED'} in {time.time() - began:.0f} s")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
