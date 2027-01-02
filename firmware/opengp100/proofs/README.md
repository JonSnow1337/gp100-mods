# proofs

Mathematical checks of the OpenGP100 firmware. A test tries examples; these cover every possible input.

    cbmc/run.py                                       # about 5 s: PASSED or FAILED, with the rule that broke
    cbmc/run.py --elf BUILD/gp100_stock_slot.elf      # also a built firmware
    cbmc/messages.py                                  # about 4 minutes: every message from the computer (--only loops, --no-sabotage)
    cbmc/storage.py                                   # about 8 minutes: what the player saved survives a power cut (--only presets, --no-sabotage)

They check the sources in this repo (`--app TREE`: another one). A change of the code and of its proof belong into the same commit: the planted bugs look for exact lines.

**Needed:** `arm-none-eabi-gcc`, NXP's `mcux-sdk` (as for the firmware build; `MCUX_SDK` says where), and CBMC 6.11.0: installed, or the
[Ubuntu package](https://github.com/diffblue/cbmc/releases/tag/cbmc-6.11.0) unpacked with `dpkg -x ubuntu-22.04-cbmc-6.11.0-Linux.deb .tools/cbmc-6.11.0`. 8 GB of memory.

| folder | what |
| --- | --- |
| `cbmc/` | [CBMC](https://github.com/diffblue/cbmc) on the real C code. `flash_gate.c`, `messages.c` and `storage.c` = the rules, the `.py` with that name (`run.py` for the first) = run them |
| `wip/presets/` | tools for the proofs of presets with any content (`cbmc/presets.py`), which are **not finished**: [TODO](wip/presets/TODO.md) |
| `.tools/` | CBMC 6.11.0, unpacked, not in git |
| `.out/` | output, not in git; `real_gate_<proof>.json` has CBMC's full answer |

## Proved: the flash code never touches bootloader or recovery

`board/flash_storage.c`, unchanged, for every address, size, backup sector and reset step, in any order of calls:
- erases and writes only from `0x6A9000` on, and the storage for saved loops (`0x320000` to `0x680000`). So never the bootloader, recovery,
  the firmware itself, anything an update file writes, or the cabinet bank, nor past the end of the flash;
- a factory reset, a restored backup and entering recovery never touch the saved loops;
- the pedal's identity record is erased only by the function that enters recovery;
- the chip's erase and write registers are open only during such an operation (`BOARD_SetFlashControllerOpen`).

`run.py` also puts twelve bugs into a copy of the code and checks that each is caught, and looks for any other code that uses the
chip's erase and write functions.

## Proved: no message from the computer reaches outside its memory

For every message of up to 9216 bytes, with any content, at any moment, the code that takes it apart and answers reads and writes only inside its own memory:
- MIDI bytes to messages. Also: nothing beside a message is swallowed, and clock or reset bytes change nothing;
- Valeton's commands and uploads (presets, cabinets, User AMPs), OpenGP100's edit commands, captures, recipes of the Effect builder, saved loops;
- backup and restore: a restore is written only after one was begun. A memory dump reads only memory, never registers.

`messages.py` also checks that every proof reaches its code, and puts 19 bugs into copies of the code that must be caught.

**With shorter tables** than the real ones (`SMALL` in `messages.py`), because the solver cannot do the full size: the MIDI input ring, the capture file, pieces of a fetched loop,
the list of presets that use an effect, and parts of a recipe. A recipe's list of sections is proved up to 48 bytes, a switch's names up to 24, checking a saved loop up to 600. The code treats every entry of these alike.

**Not covered:** what the rest of the firmware does with a valid message (`vendor_sysex_live.c` between the commands, `patch_chain.c`, effects, screens),
the USB driver, and two interrupts at once. The storage of the saved loops: next section.

## Proved: a power cut does not take what was saved

For any content of the flash, with the power going at any moment, also in the middle of an erase or a write:
- **presets:** the saved one is the old or the new one, every other preset of its group is unchanged. A save that ends well loads back as the new one;
- **settings:** the old or the new ones, also when they go on in the next sector and when sectors are erased ahead;
- **saved loops:** a cut while one is written or deleted leaves all others there. No sector belongs to two entries, the count of free ones is always right,
  and for any flash content the code reads and writes only inside the area and its own memory;
- **cabinets and User AMP entries that share a sector** (`gp100_flash_update` with `sector_journal.c`): after the next start the sector is the old or the new one,
  also if that start is cut off itself.

Presets and settings erase and write only inside their stores. `storage.py` also puts 24 bugs into copies of the code that must be caught.

**How:** in steps, each proved alone and then taken as given by the next: one record with its checksum, then the store made of such records; finding a loop's head, then the store;
the journal, then the update.

**With smaller sizes:** pages of 8 to 32 bytes, sectors of 2 to 4 pages, short records, one group of presets in each region, 3 sectors of 2 settings, 5 sectors of 512 bytes and 3 entries for the loops,
updates of up to 2 sectors. The checks of memory and places for presets and settings, and for the parts of the loops that touch the flash, use the real sizes.

**Assumed:**
- checksums can be any function, but torn or random bytes do not fit to one by chance, and a cut-off erase does not turn a broken record into a good one;
- a cut-off erase leaves more ones, more zeros, or noise; a cut-off write leaves some bits unwritten. Bits that read differently each time are not in the model;
- the numbers of the stored settings lie within 256 of each other (they count up by one per write, and there is room for 72);
- no saved loop contains data made to look like the head of an entry, and no unknown heads lie in the area (only for "all others are still there").

**Not covered:** that a loop's data is stored byte for byte (its checksum is tested when it loads); `preset_order.c`, `genre_record.c` and `expression_calibration_record.c`; that a piece alone in its sector
survives a cut (it goes without the journal: it can be lost, and the empty rest of its sector can hold noise).

## Not proved

- **"Cannot brick".** A bug elsewhere that corrupts memory could jump into the erase function past its checks. The closed registers stop most such jumps,
  but not one that lands just before they are opened.
- The chip's own ROM functions: trusted to erase and write only what they are asked to, and not to change the page and sector size.
- That the compiler translates the code correctly.
- Installing firmware: Valeton's recovery program does that.
- Broken hardware.

**"The code to sabotage is not in ...":** the scripts plant bugs in a copy of the code to check that the proofs catch them. You changed a line that one of them looks for.
Put the new line into that entry of `SABOTAGE`; don't delete the entry, or nobody notices when the proof stops working.
