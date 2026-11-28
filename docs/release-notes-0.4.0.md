# GP-100 Firmware Builder 0.4.0

0.4.0 turns the app into an all-in-one tool: **build** OpenGP100, **install** it over USB and **edit your presets live** from
the computer. It also brings in Aleksey Khristolyubov's OpenGP100 0.1.1. The bundled pedal firmware is **0.3.6** (the app and
the pedal firmware have their own version numbers).

## Downloads

Windows and Linux (x86-64, built on Ubuntu 22.04). **There is no macOS download any more.** The app can still be built from
source on a Mac ([README](../README.md#building-the-app-on-macos)); this is untested, and reports and fixes are welcome.

## How to install

You need your own copy of Valeton's official **GP-100 Firmware V2.1**. Generate the file on the **OpenGP100** tab, then follow
the case that matches your pedal.

### The pedal runs Valeton's firmware

1. Export your presets with the official GP-100 app, then close it.
2. Open **Update pedal**, choose the generated file and click **Install on pedal**.

### The pedal runs OpenGP100 0.3.2 or older

Those versions cannot enter recovery by themselves, and they cannot be backed up. This one time:

1. Close the official GP-100 app. Unplug the power adapter (keep USB connected), hold **both footswitches and the PARA knob**,
   and plug the power back in.
2. Open **Update pedal**, choose the file and click **Install on pedal**.

The official GP-100 app can also install the file, but do not count on the presets on the pedal surviving it.

### Later updates

From this version on, choose the file on **Update pedal** and click **Install on pedal**. The pedal reboots into recovery by
itself.

How the pedal gets into recovery depends on its bootloader. If OpenGP100 knows it, the pedal jumps into recovery and cycling
the power brings it back. Otherwise OpenGP100 does what Valeton's own firmware does: it erases the device record and restarts.
The pedal then stays in recovery until a firmware is installed; if an install was interrupted, run it again.

An update from this tab keeps your presets and settings unless you tick **Erase all user data after updating**. A preset you
saved stays in its slot; an imported `.prst` preset in the new file only shows in a slot where nothing is saved.

## New: Editor tab

Edit presets on the pedal over USB while you play. It needs the firmware bundled with this version (0.3.6).

* Turn knobs, bypass effects and swap one effect for another.
* Add, remove and reorder effects (up to 8).
* Link the expression pedal to a knob.
* Change a preset's name, level and tempo.
* Changes play at once and are stored only when you press **Save to pedal**.
* Changes made on the pedal itself show up after **Refresh**.

## New: Update pedal tab

* Install firmware, back up user data, restore user data and restore Valeton's firmware, using Aleksey's updater. An
  interrupted transfer can be run again. The firmware data is sent the way the official GP-100 app sends it, because pedals
  differ.
* A backup (`.ogpbackup`) holds your saved presets and their order, global settings, genre names, user cabinets and amps, and
  the expression calibration.
* The same functions on the command line: `python -m gp100mods pedal --help`.
* On Linux the computer needs access to the pedal's MIDI device. Under WSL, attach USB IDs `84ef:0021` (normal) and
  `84ef:0022` (recovery) to Linux.

## New on the pedal (from OpenGP100 0.1.1)

* **Reorder presets:** Global > Presets. Turn PARA to a preset, press to pick it up, turn to move it, press to save. EXIT cancels.
* **Output routing:** Global > I/O, page 2: Left Out and Right Out can each play Chain + Drums, Chain only, or Drums only.
* **Effect lists are sorted by name** inside each group.
* **Global EQ** now shapes everything sent to the outputs (guitar, looper, drums, USB playback), after MASTER. USB recordings
  and loops no longer include it.
* **Stomp screen:** a frame around each footswitch's effects shows whether they are on or off.
* **Naming presets:** the letter knob continues from the letter under the cursor, and space comes first.
* **Octaver2 is now OCTB.** Its level controls go up to 150 instead of 99. Presets that used it load as OCTB and sound the same.
* The Envelope wah follows your playing differently (it holds peaks briefly and falls faster), and the page number in Global
  moved to the top right.

Our pedal UI, boot animation, imported presets, finer MASTER volume and new drum sounds are unchanged.

## Removed

* The **Original firmware + mods** option. The app now builds OpenGP100 only.
* The macOS download (see above).

## Tested

The firmware and the app pass their automated tests. On one pedal, from Windows: installing OpenGP100 from Valeton's firmware,
backing up, restoring Valeton's firmware, restoring user data, and the Editor. Installing and the Editor have also been tried
from a Linux virtual machine. **Not tried:** macOS, Linux outside a virtual machine, and GP-100 app versions other than 1.5.0.

## Notes

* While OpenGP100 is installed, the official GP-100 app only shows "Device Connected" and cannot edit presets; use the Editor
  tab instead.
* Credit: OpenGP100 and its USB updater by Aleksey Khristolyubov, used with his permission. New drum sounds: CrocellKit by Lars
  Muldjord (CC BY 4.0).
* Unofficial, not affiliated with Valeton. Flashing can leave a pedal unusable; read [recovery.md](recovery.md) first.
