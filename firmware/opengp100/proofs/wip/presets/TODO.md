# Preset proofs: where it stopped (2027-01-02)

Goal: a preset with any content (782 bytes, also damaged ones with a right checksum) can be opened, edited, repaired and recalled without leaving its memory, and a valid one stays valid.
`cbmc/presets.py` and `presets.c` are **not finished**: 77 of 103 proofs passed once, none of the 18 planted bugs was run, there was no full run.

## Next steps
1. `cbmc/presets.py --no-sabotage` in the background (about 20 minutes): the true state. Results stay in `.out/presets/results.json`; from then on `--open` runs only what has not passed since `presets.c` changed.
2. The open ones below, one at a time. One solver at a time (1.8 GB).
3. All planted bugs must be caught: `cbmc/presets.py --only ""`.
4. Then the section for `README.md` (below).

## Open
- **No pass yet (19):** chain id, block, block_at (others stand on these three, so first), chain_cpu, usage, any_remove_plain, remove, remove_long, insert, replace, import,
  keep_update_0, keep_update_2, keep_update_3, keep_footswitch, keep_midi_apply, keep_expression, keep_switch_set; runtime tap_stock (its table size was fixed after the last run).
- **Passed with an older harness, run again (7):** chain move, insert_plain, insert_third, remove_plain, move_plain, valid, keep_midi_set.
- **chain import:** no verdict in 40 s, and the log hinted at a second failed check. Random tests of the real code with memory checks say nothing is wrong there
  (222,000 old presets converted, 4.3 million damaged ones opened and edited, `fuzz.sh`), so look for the reason in the model first.

## Found
- NaN went through the repair of Valeton-format presets: fixed 2027-01-02 in `preset_normalize.c`, with a test. The proof `normalize` still allows NaN: make it strict.
- No memory bug so far.

## Tools here
`try.sh NAME...` proofs in the background, waits 15 s; `wait.sh N` the next results; `phase.py GROUP NAME SECONDS` where the time goes; `trace.py GROUP NAME TEXT` the counterexample of a failed check;
`compile.py GROUP` only the compiler; `host.sh TEST.c` a small C program with the real sources and the sanitizers (`nan_test.c`: an example); `fuzz.sh [SECONDS]` random damaged presets.

## What helped
- CBMC needs offsets that are constants. Killers: `havoc_slice` or the library's `memset` on a record; an id or a length that is unknown after a refused read;
  a question about the record after "refused" and "done" were merged (hence `when_stamped`).
- `memcpy`, `memmove` and `memset` did nothing in the first runs, and the proofs passed. Every proof needs its planted bug before it counts.

## Section for README.md, only after a full clean run
> ## Proved: a damaged preset cannot make the firmware leave its memory
> `cbmc/presets.py`: for any content of a preset's 782 bytes, also with a right checksum, reading, editing, repairing and recalling it stays inside its memory and ends. A valid preset stays valid after every edit.
> **With shorter tables** (`SMALL` in `presets.py`): number of effects, knobs and presets; "stays valid" with 2 plain or 4 packed effects, 1 knob each, the family and mostly the effect fixed.
> **Not covered:** the sound code of the effects, the screens.
