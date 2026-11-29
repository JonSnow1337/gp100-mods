# gp100-mods

An **all-in-one desktop app** for the Valeton GP-100 pedal: patch the firmware, update the pedal over USB and edit your
presets live. Valeton's bootloader and footswitch+PARA recovery stay untouched.

| In one app | What it does |
| --- | --- |
| **Patch the firmware** | Builds **OpenGP100** from your own copy of Valeton's official update file, with your presets and boot animation |
| **Update the pedal** | Installs OpenGP100 over USB, backs up and restores your user data, and goes back to Valeton's firmware |
| **Edit presets** | Turns knobs, swaps and reorders effects and saves presets on the pedal while you play (OpenGP100 only) |

<p>
  <img src="docs/img/app-editor.png" width="100%" alt="The app's Editor tab: preset list, signal chain with footswitch tags, and the knobs of an amp">
</p>

### OpenGP100 on the pedal

<p>
  <img src="docs/img/screen-play.png" height="200" alt="Play screen">
  <img src="docs/img/screen-edit.png" height="200" alt="Edit screen">
  <img src="docs/img/screen-effect-picker.png" height="200" alt="Effect list with live preview">
  <img src="docs/img/screen-signal-chain.png" height="200" alt="Signal chain editor">
</p>

> **Unofficial.** Not affiliated with Valeton. Flashing can leave a device unusable; read [docs/recovery.md](docs/recovery.md)
> first. A firmware update with the official GP-100 app can erase the presets on the pedal.

## Why OpenGP100

OpenGP100 is a community firmware written from scratch by Aleksey Khristolyubov (Reddit: Natural-Mechanic7484). Compared to
the original firmware it has:

* **A better UI.** Mode tags in color, one list for choosing effects (with live preview while you scroll), EDIT changes the current
  effect directly, EXIT always goes back, and an on-pedal guide (hold GLOBAL). See [pedal-ui](docs/pedal-ui.md).
* **An editable signal chain.** Add, remove and reorder effects freely.
* **Any preset in any slot.**
* **Any effect in any position**, even the same effect several times in one chain.
* **New pedal/effects simulations.** Six new effects: Studio Comp, Limitter, Muff, OCTB, Balls and Envelope, plus a global output limiter. See [new effects](docs/new-effects.md).
* **Preset reordering** and separate **left/right output routing** (chain, drums, or both).
* **USB updates and backups** from this app: no manual recovery needed after the first install.
* **Live preset editing** from your computer, in this app's **Editor** tab.

**Trade-off:** while OpenGP100 is installed, the official GP-100 app only shows "Device Connected" and can't edit patches.
Use this app's **Editor** tab instead. To use the official app again, restore Valeton's firmware from the **Update pedal**
tab, or flash another firmware in **recovery mode** ([docs/recovery.md](docs/recovery.md)).

This app can convert your Valeton `.prst` presets and install them with OpenGP100.

## Using the app

Run the packaged **GP-100 Firmware Builder**, or from source: `pip install -e ".[app]"`, `python -m gp100mods.app`
(Python 3.10+).

Releases have packages for **Windows** and **Linux** (x86-64, built on Ubuntu 22.04). There is no macOS download: run the app
from source or [build it yourself](#building-the-app-on-macos). macOS is untested, and reports and fixes are welcome.

1. On first run, give it your copy of Valeton's official **GP-100 Firmware V2.1** (the GP-100 app can download it). It checks
   the SHA-256, refuses anything else and keeps a local copy. Nothing is uploaded.
2. On the **OpenGP100** tab you can tick **Finer MASTER volume steps**, keep or untick **live preview** of effects while browsing the effect list, keep or untick the **new drum sounds**
   (on by default; untick for Valeton's original drum sounds; the rhythms are always Valeton's), add `.prst` presets (installed in P01, P02, ...)
   and choose a boot animation.
3. Click **Generate firmware**, then install the file (below).

## Updating the pedal

The **Update pedal** tab uses the updater by OpenGP100's author. Close the official GP-100 app and other MIDI software first.

| Action | Pedal must be running |
| --- | --- |
| Install an OpenGP100 file | Valeton's firmware, OpenGP100 0.3.3+, or in recovery mode |
| Back up / restore user data (presets, settings, user cabinets and amps, expression calibration) | OpenGP100 0.3.3+ |
| Restore Valeton's V2.1 (wipes all user data) | OpenGP100 0.3.3+ |

* Installing keeps your presets and settings unless you tick **Erase all user data after updating**.
* After the app has put a pedal into recovery, the pedal can stay there until a firmware is installed (cycling the power does
  not always leave it). Run the install again if it was interrupted. See [recovery](docs/recovery.md).
* **OpenGP100 0.3.2 or older:** put the pedal in recovery by hand first (both footswitches + PARA while plugging the power in).
  This is needed once.
* The official GP-100 app also installs OpenGP100 files (recovery mode if OpenGP100 is already running), but can erase presets.
* Command line: `python -m gp100mods pedal --help`; `--list` shows the connected pedal.
* Linux uses the pedal's MIDI device directly (your user needs access to it; under WSL attach `84ef:0021` and `84ef:0022`).
  Windows and macOS use `python-rtmidi` (Python 3.10 to 3.12 when running from source).

**Tested:** firmware V2.1 and GP-100 app 1.5.0, on Windows and WSL. On one pedal from Windows: installing from Valeton's
firmware, backing up, restoring Valeton's firmware and restoring user data. Installing also from a Linux virtual machine.
**Not tested:** other app versions, macOS and native Linux. Please report what happens if you try them.

**Before you flash:** back up your presets, keep the pedal powered and the USB cable untouched, and know the recovery steps.

## Editing presets

Connect the pedal by USB and open the **Editor** tab. It needs OpenGP100 0.3.6 or newer on the pedal (this app bundles
0.3.8), but not Valeton's update file.

* Pick a preset from the list, then change its name, level and tempo.
* Click an effect to turn its knobs and switches or swap it for another one. The switch on its tile bypasses it.
* Add and remove effects (up to 8), and drag them to reorder the chain.
* Link the expression pedal to a knob.
* Choose which footswitch switches an effect on and off in STOMP mode (needs 0.3.8 on the pedal).

Changes play at once, but are only stored when you press **Save to pedal**; **Discard changes** throws them away. Changes made
on the pedal itself show up after **Refresh**. A slot that does not hold an OpenGP100 preset can be started as an empty one.

The Editor has been used with one pedal on Windows and in a Linux virtual machine.

## How it works

An update file has a header and four sections. In a generated file, section 0 (the main program) is the bundled OpenGP100
build and everything else is from your official file.

* [`firmware/opengp100/`](firmware/opengp100/): OpenGP100 source with our changes (boot animation, your presets, finer MASTER).
* `src/gp100mods/data/firmware/`: the compiled OpenGP100 build. Valeton's drum samples and patterns are stored blank and restored
  from your official file when you generate (hash-checked, see `firmware/opengp100/valeton_fills.json`).
* `src/gp100mods/data/drums/`: the new drum sounds (CrocellKit, CC BY 4.0). See [drums](docs/drums.md).

More: [pedal UI](docs/pedal-ui.md), [drums](docs/drums.md), [architecture](docs/architecture.md), [boot chain](docs/boot-chain.md), [animation format](docs/boot-animation-format.md),
[OpenGP100 port](docs/opengp100-port.md), [recovery](docs/recovery.md), [legal](docs/legal.md).

## Building (developers)

Needs your official V2.1 file, an Arm GNU toolchain (10.3), CMake and git. Paths must not contain spaces.

```sh
pip install -e .
python -m gp100mods opengp100-build --stock-fw GP-100-Firmware-V2.1.bin --fetch-deps \
    --out opengp100-update.bin --register-version 0.3.8 --register-notes "what changed"
```

This builds OpenGP100 as a Valeton update file, adds the app's reserved areas and (with `--register-version`) adds it to the bundle.
To add an existing update file: `python -m gp100mods firmware-add FILE --version 0.5 --fills firmware/opengp100/valeton_fills.json`.
The packaged app must be built on each OS (`packaging/build-windows.ps1`, or the steps in `.github/workflows/release.yml`).

Tests: `pip install -e ".[app,dev]" && pytest` (optional env vars: `GP100_V21_FILE`, `GP100_FW_TREE` = `firmware/opengp100`, `GP100_FW_LIB` = `libgp100_core.a` from `make host-check`).

### Building the app on macOS

This needs no V2.1 file or Arm toolchain: the compiled firmware is already in the repository. Use Python 3.10 to 3.12, from
the repository root:

```sh
python3 -m venv .venv && . .venv/bin/activate
pip install -e ".[app,dev]"
pytest -q
pyinstaller --noconfirm --windowed --name GP100FirmwareBuilder --collect-all imageio_ffmpeg \
    --add-data "src/gp100mods/data:gp100mods/data" --paths src \
    --paths firmware/opengp100/sources/tools --hidden-import stock_usb_update --exclude-module tkinter \
    --add-data "firmware/opengp100/sources/tools/*.py:opengp100/tools" \
    --add-data "firmware/opengp100/sources/storage/flash_layout.h:opengp100/storage" \
    packaging/entry.py
QT_QPA_PLATFORM=offscreen dist/GP100FirmwareBuilder.app/Contents/MacOS/GP100FirmwareBuilder --selftest
```

The app is then `dist/GP100FirmwareBuilder.app`.

## License

MIT for this repository's code. OpenGP100 is Aleksey Khristolyubov's work; OpenGP100, Valeton firmware and the NXP SDK have
their own terms: [docs/legal.md](docs/legal.md).
