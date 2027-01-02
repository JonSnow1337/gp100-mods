#!/usr/bin/env python3
"""Prove that no message from the computer makes the firmware read or write outside its memory (messages.c), and check the proofs.

    cbmc/messages.py [--app TREE] [--only TEXT] [--no-sabotage]

1. proofs     every handler, for every message of up to 9216 bytes and every earlier state. Each must also reach its code
2. sabotage   bugs put into a copy of the firmware code; each must be caught
At most three at a time, 1.9 GB each: more does not fit into the PC's memory."""
import argparse
import concurrent.futures as futures
import json
import re
import resource
import subprocess
import sys
import time
from pathlib import Path

import places
from places import BIN, ROOT, SDK, SOURCES, TREE

OUT = places.OUT / "messages"
MEMORY, SECONDS, AT_ONCE = 1_900_000_000, 150, 3

LOOPS = ["GP100_LoopPack:pack_check", "GP100_LoopUnpack:unpack_check", "GP100_LoopFetch:fetch_check"]
READER = ["rd_u8:u8_check", "rd_f32:f32_check", "rd_text:text_check", "strcmp:names_check"]
SECTIONS = ["crc32_zeroed_field:blob_crc_check", "parse_blocks:blocks_check", "gp100_fxb_recipe_valid:valid_check",
            *(f"parse_{s}:section_check" for s in ("meta", "controls", "maps", "curves", "switches"))]
BLOCK = ["find_block:find_block_check"]
FLAT = ["--no-array-field-sensitivity"]
# (group, proof): (longest loop + 1, stand-ins for the file's own functions, with the small tables, more for CBMC)
PROOFS = {
    ("helpers", "parse"): (3, [], 0), ("helpers", "numbers"): (9, [], 0), ("helpers", "encode"): (145, [], 0),
    ("helpers", "decode"): (145, [], 0), ("helpers", "response"): (288, [], 0),
    ("stream", "push"): (18, [], 0), ("stream", "poll"): (20, [], 0),
    ("uploads", "preset_upload"): (10, [], 0), ("uploads", "preset_download"): (10, [], 0),
    ("uploads", "cabinet_upload"): (30, [], 0), ("uploads", "amp_upload"): (30, [], 0),
    ("edit", "captures"): (30, [], 0), ("edit", "recipes"): (16, [], 0), ("edit", "usage"): (9, [], 1),
    ("edit", "reads"): (66, BLOCK, 0, FLAT), ("edit", "writes"): (20, BLOCK, 0, FLAT), ("edit", "find_block"): (257, [], 0, FLAT),
    ("edit", "tuner"): (8, [], 0),
    ("genre", "genre"): (20, [], 0), ("settings", "settings"): (4, [], 0), ("preset", "preset"): (210, [], 0), ("data", "data"): (10, [], 0),
    ("control", "control"): (30, [], 0), ("system", "system"): (20, [], 0), ("global", "global"): (40, [], 0),
    ("performance", "performance"): (30, [], 0), ("effect", "effect"): (30, [], 0),
    **{("loops", p): (5, LOOPS, 0) for p in ("info", "entry", "read", "begin", "piece", "commit", "delete", "cancel", "get", "get_end",
                                             "save", "load", "unknown")},
    ("loops", "get_mono"): (5, LOOPS, 1), ("loops", "get_stereo"): (5, LOOPS, 1),
    ("loops", "pack"): (34, [], 0), ("loops", "unpack"): (34, [], 0), ("loops", "fetch"): (81, [], 0),
    ("backup", "backup"): (7, ["GP100_MemoryCopy:dump_check", "GP100_MemoryBlockFill:fill_check"], 0), ("backup", "restore"): (5, [], 0),
    ("capture", "capture"): (27, [], 0),
    ("recipe", "reader"): (14, [], 0), ("recipe", "table"): (3, [], 0), ("recipe", "meta"): (3, READER, 0),
    ("recipe", "controls"): (12, READER, 0), ("recipe", "maps"): (34, READER, 0), ("recipe", "curves"): (5, READER, 1),
    ("recipe", "switches"): (5, READER, 1), ("recipe", "sections"): (10, SECTIONS, 1),
    ("recipe", "blocks"): (13, ["rd_u8:few_check", "rd_f32:f32_check", "info_for:info_check", "clampf:clamp_check"], 1,
                           ["--unwindset", "parse_blocks.1:5,parse_blocks.2:3"]),
    ("recipe", "option_name"): (6, ["rd_text:text_step_check"], 1, FLAT),
}
# The real header with shorter tables: (file here, real file, [(name, real value, here)])
SMALL = [
    ("midi_stream_small.h", "protocol/midi/midi_stream.h", [("GP100_MIDI_STREAM_CAPACITY", "0x2400u", "16u")]),
    ("a2f_blob_small.h", "audio/effects/nam/a2f_blob.h", [("A2F_WEIGHTS", "1871u", "24u")]),
    ("og_edit_small.h", "protocol/midi/sysex/vendor_sysex_og_edit.h", [("GP100_OG_EDIT_FXSLOT_USAGE_MAX", "120u", "6u")]),
    ("loop_storage_small.h", "app/loop_storage.h", [("GP100_STORE_PIECE", "224u", "49u")]),
    ("fx_builder_small.h", "audio/effects/builder/fx_builder.h",
     [("GP100_FXB_MAX_BLOCKS", "24u", "1u"), ("GP100_FXB_MAX_CONTROLS", "10u", "3u"), ("GP100_FXB_MAX_MAPS", "32u", "3u"),
      ("GP100_FXB_MAX_CURVES", "4u", "2u"), ("GP100_FXB_MAX_POINTS", "32u", "3u"), ("GP100_FXB_MAX_OPTIONS", "8u", "3u")]),
]
SX = "protocol/midi/sysex/"
# what: (file, old, new, the proof that must fail)
SABOTAGE = {
    "one chunk too many in a preset": (SX + "vendor_sysex_transfer.c", "if (chunk_index >= 9u ||", "if (chunk_index > 9u ||", ("uploads", "preset_upload")),
    "cabinet message of any size": (SX + "vendor_sysex_cabinet.c",
        "        request->payload_length !=\n            GP100_SYSEX_CABINET_UPLOAD_PAYLOAD_BYTES ||\n", "", ("uploads", "cabinet_upload")),
    "capture piece past its end": (SX + "vendor_sysex_og_edit.c", "            offset + n > s_stage_length)", "            offset > s_stage_length)", ("edit", "captures")),
    "one preset piece too many": (SX + "vendor_sysex_og_edit.c", "raw[0] >= GP100_OG_EDIT_CHUNK_COUNT", "raw[0] > GP100_OG_EDIT_CHUNK_COUNT", ("edit", "reads")),
    "recipe piece not cut to size": (SX + "vendor_sysex_og_edit.c", "                if (n > GP100_OG_EDIT_FXSLOT_PIECE) n = GP100_OG_EDIT_FXSLOT_PIECE;\n", "", ("edit", "recipes")),
    "setting number not checked": (SX + "vendor_sysex_og_edit.c", "if (raw[0] >= GP100_OG_EDIT_SETTING_COUNT)", "if (false)", ("edit", "writes")),
    "genre name of any length": (SX + "vendor_sysex_genre.c", "        request->payload_length > GP100_SYSEX_GENRE_READ_BYTES ||\n", "", ("genre", "genre")),
    "half bytes without a limit": (SX + "vendor_sysex.c", "(encoded_length & 1u) != 0u || raw_capacity < required)", "(encoded_length & 1u) != 0u)", ("helpers", "decode")),
    "loop piece too long": ("app/loop_storage.c", "length > GP100_STORE_PIECE / 7u * 8u || ", "", ("loops", "unpack")),
    "loop read not cut to size": ("app/loop_storage.c", "left < GP100_STORE_PIECE ? left : GP100_STORE_PIECE", "left", ("loops", "read")),
    "one backup piece too many": ("app/user_data_transfer.c", "index >= sizeof(s_image) / GP100_USER_CHUNK_BYTES", "index > sizeof(s_image) / GP100_USER_CHUNK_BYTES", ("backup", "backup")),
    "dump of any address": ("app/user_data_transfer.c", " || !GP100_MemoryReadable(address, GP100_USER_CHUNK_BYTES))", ")", ("backup", "backup")),
    "restore that was never begun": ("app/user_data_transfer.c", "if (s_phase == kStaging && request->payload_length == 0u &&", "if (request->payload_length == 0u &&", ("backup", "backup")),
    "real-time bytes let in": ("protocol/midi/midi_stream.c", "return byte >= 0xf8u;", "return byte == 0xf8u;", ("stream", "push")),
    "input ring overfilled": ("protocol/midi/midi_stream.c", " ||\n        byte_count > GP100_MIDI_STREAM_CAPACITY - stream->used)", ")", ("stream", "push")),
    "capture longer than its slot": ("audio/effects/nam/a2f_blob.c", " || len > max_bytes", "", ("capture", "capture")),
    "recipe text past its section": ("audio/effects/builder/fx_builder.c", "n > max || n > r->left)", "n > max)", ("recipe", "reader")),
    "recipe with any number of knobs": ("audio/effects/builder/fx_builder.c", "    if (count > GP100_FXB_MAX_CONTROLS) return false;\n", "", ("recipe", "controls")),
    "recipe section past the end": ("audio/effects/builder/fx_builder.c", "        if (n > length - pos) return GP100_FXB_ERR_SECTION;\n", "", ("recipe", "sections")),
}


def limit():
    resource.setrlimit(resource.RLIMIT_AS, (MEMORY, MEMORY))


def tool(*command, **more):
    run = subprocess.run([str(c) for c in command], capture_output=True, text=True, **more)
    if run.returncode:
        raise RuntimeError(f"{Path(str(command[0])).name}: {(run.stderr + run.stdout).strip()[-400:]}")
    return run


def small_headers(src):
    (OUT / "small").mkdir(parents=True, exist_ok=True)
    for name, real, values in SMALL:
        text = (src / real).read_text()
        for macro, old, new in values:
            text, count = re.subn(rf"(#define {macro}\s+){old}", rf"\g<1>{new}", text)
            if count != 1:
                raise RuntimeError(f"{macro} is not {old} in {real} any more; update SMALL")
        (OUT / "small" / name).write_text(text)
    (OUT / "small/gp100_version.h").write_text(f'#define GP100_FIRMWARE_VERSION "{(src / "VERSION").read_text().strip()}"\n')


def build(src, tag, group, name, swaps, small, first=None):
    """The same compiler, headers and defines as the firmware build -> CBMC's program, with bodies for what other files do."""
    includes = [*([first] if first else []), src, src / "app", src / "board", src / "protocol/midi", src / SX, src / "audio/effects/builder",
                src / "audio/effects/nam", OUT / "small", SDK / "CMSIS/Include", SDK / "devices/MIMXRT1052", SDK / "devices/MIMXRT1052/drivers",
                SDK / "devices/MIMXRT1052/xip", SDK / "drivers/common", SDK / "drivers/igpio"]
    gcc = ["arm-none-eabi-gcc", "-std=gnu11", "-mcpu=cortex-m7", "-mthumb", "-mfpu=fpv5-d16", "-mfloat-abi=hard", "-DCPU_MIMXRT1052DVL6B",
           "-DXIP_EXTERNAL_FLASH=1", "-DBOARD_FLASH_SIZE=0x00800000", "-DGP100_STOCK_SLOT_BUILD=1", "-D__builtin_isfinite(x)=__CPROVER_isfinitef(x)",
           f"-DGROUP_{group}", *(["-DSMALL"] if small else []), *(f"-I{i}" for i in includes), ROOT / "cbmc/messages.c"]
    base = OUT / tag
    tool(*gcc, "-E", "-P", "-o", f"{base}.i")
    # CBMC takes a stand-in with other parameter types without a word. The real compiler does not.
    wrong = [line for line in subprocess.run([str(c) for c in gcc] + ["-fsyntax-only", "-D__CPROVER_allocate(size, zero)=((void *)0)"], capture_output=True, text=True).stderr.splitlines()
             if "incompatible-pointer-types" in line or "int-conversion" in line]
    if wrong:
        raise RuntimeError(f"wrong types: {wrong[0]}")
    tool(BIN / "goto-cc", "-m32", "-funsigned-char", "-c", f"{base}.i", "-o", f"{base}.1", "--function", f"proof_{name}",
         env={"PATH": f"{BIN}:/usr/bin:/bin"})
    tool(BIN / "goto-instrument", "--generate-function-body", "^(?!nondet_|__CPROVER|__builtin).*", "--generate-function-body-options",
         "havoc,params:.*", f"{base}.1", f"{base}.2")
    for swap in swaps:
        tool(BIN / "goto-instrument", "--replace-calls", swap, f"{base}.2", f"{base}.3")
        Path(f"{base}.3").replace(f"{base}.2")
    return Path(f"{base}.2")


def prove(src, key, tag="real", first=None):
    """-> (number of checks, texts of the failed ones, seconds). Raises if there was no verdict or a loop was not followed to its end."""
    group, name = key
    unwind, swaps, small, *more = PROOFS[key]
    began = time.time()
    program = build(src, f"{tag}_{group}_{name}", group, name, swaps, small, first)
    try:
        run = subprocess.run([str(BIN / "cbmc"), str(program), "--function", f"proof_{name}", "--unwind", str(unwind), "--unwinding-assertions",
                              "--object-bits", "9", "--slice-formula", "--json-ui", *(more[0] if more else [])],
                             capture_output=True, text=True, timeout=SECONDS, preexec_fn=limit)
    except subprocess.TimeoutExpired:
        raise RuntimeError(f"no verdict within {SECONDS} s")
    for rest in OUT.glob(f"{program.stem}.[123i]"):
        rest.unlink()
    try:
        results = [r for part in json.loads(run.stdout) for r in part.get("result", [])]
    except ValueError:
        results = []
    if run.returncode not in (0, 10) or not results or (
            first is None and any(r["status"] not in ("SUCCESS", "FAILURE") for r in results)):
        raise RuntimeError(f"no verdict (exit {run.returncode}): {run.stdout[-200:]!r}")
    bad = {f"{r['description']} ({r['property'].rsplit('.', 2)[0]})" for r in results if r["status"] == "FAILURE"}
    reached = {b for b in bad if b.startswith("REACH ")}
    if first is None:
        bad |= {b for b in ["VACUOUS: the proof never gets to the code"] if not reached}
    return len(results), sorted(bad - reached), time.time() - began


def sabotaged(src, number, what):
    file, old, new, key = SABOTAGE[what]
    text = (src / file).read_text()
    if text.count(old) != 1:
        raise RuntimeError(f"the code to sabotage is not in {file} exactly once; update SABOTAGE")
    copy = OUT / f"sabotage{number}" / file
    copy.parent.mkdir(parents=True, exist_ok=True)
    copy.write_text(text.replace(old, new))
    _, bad, seconds = prove(src, key, f"sabotage{number}", OUT / f"sabotage{number}")
    return [b for b in bad if "unwinding assertion" not in b], seconds


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--app", type=Path, default=TREE, help="the gp100-mods tree to check")
    parser.add_argument("--only", default="", help="only what has this in its name, e.g. loops or 'recipe'")
    parser.add_argument("--no-sabotage", action="store_true")
    args = parser.parse_args()
    places.check()
    src = args.app.resolve() / SOURCES
    began, failed = time.time(), 0
    small_headers(src)
    keys = [k for k in PROOFS if args.only in " ".join(k)]
    bugs = [] if args.no_sabotage else [(n, w) for n, w in enumerate(SABOTAGE, 1) if args.only in w + " " + " ".join(SABOTAGE[w][3])]
    with futures.ThreadPoolExecutor(AT_ONCE) as pool:
        proofs = {k: pool.submit(prove, src, k) for k in keys}
        caught = {w: pool.submit(sabotaged, src, n, w) for n, w in bugs}
        for title, jobs in (("1. proofs, for every possible message", proofs), ("2. sabotage is caught", caught)):
            print(title)
            for name, job in jobs.items():
                label = name if isinstance(name, str) else " ".join(name)
                try:
                    if jobs is proofs:
                        count, bad, seconds = job.result()
                        ok, more = not bad, f"{count} checks, {seconds:.0f} s"
                    else:
                        bad, seconds = job.result()
                        ok, more, bad = bool(bad), bad[0] if bad else "NOT CAUGHT", []
                except RuntimeError as error:
                    ok, more, bad = False, str(error), []
                failed += not ok
                print(("  ok    " if ok else "  FAIL  ") + f"{label} ({more})" + "".join(f"\n          {b}" for b in bad[:6]), flush=True)
    print(f"{'FAILED' if failed else 'PASSED'} in {time.time() - began:.0f} s")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
