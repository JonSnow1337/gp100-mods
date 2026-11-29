# GP-100 Firmware Builder 0.4.1

0.4.1 fixes three problems reported by users of 0.4.0. The bundled pedal firmware is **0.3.7** (the app and the pedal firmware
have their own version numbers).

## Fixed

### No more "unsaved changes" warning after playing (needs pedal firmware 0.3.7)

Switching an effect on or off with a footswitch counted as editing the preset, so the next turn of PARA showed **UNSAVED
CHANGES**. Playing no longer counts as editing:

* switching effects with the footswitches,
* the expression pedal's toe switch,
* tap tempo,
* the same controls sent over MIDI (effect on/off, expression pedal mode, tempo).

Real edits still warn, also if you use the footswitches afterwards. **SAVE** still stores the state you see. The pedal's `*`
marker and the Editor's "Unsaved changes" follow the same rule, so after only playing, the Editor's **Save to pedal** button
stays greyed out: press **SAVE** on the pedal if you want to keep that state.

### Editor: the lists stay where you scrolled them

In a long effect chain, switching an effect on or off made the chain scroll to its far end. The preset list also jumped back
to the top. Both now stay put.

### Editor: switches and lists instead of knobs

* On/off settings (for example Hammy's **Harmony**, **Bright**, **Sync**, **Trail**) are switches.
* Settings with two named values (**Cool / Hot**, **Guitar / Bass**) are two buttons.
* Settings with more (for example Hammy's **Range**) are drop-down lists with the same names the pedal shows.
* With **Sync** on, **Time** or **Rate** is a list of note values (1/4, 1/8 ...). Before, the Editor showed a wrong number there,
  and linking the expression pedal to a synced delay time set heel and toe to the same value.

## Downloads

Windows and Linux (x86-64, built on Ubuntu 22.04). There is no macOS download; the app can be built from source on a Mac
([README](../README.md#building-the-app-on-macos)), which is untested.

## How to update

The Editor fixes only need the new app. The warning fix also needs the new firmware on the pedal. You need your own copy of
Valeton's official **GP-100 Firmware V2.1**: generate the file on the **OpenGP100** tab, then follow the case that matches
your pedal.

* **OpenGP100 0.3.3 or newer:** open **Update pedal**, choose the file and click **Install on pedal**. The pedal reboots into
  recovery by itself. Your presets and settings are kept unless you tick **Erase all user data after updating**.
* **Valeton's firmware:** export your presets with the official GP-100 app and close it, then do the same on **Update pedal**.
* **OpenGP100 0.3.2 or older:** close the official GP-100 app, unplug the power adapter (keep USB connected), hold **both
  footswitches and the PARA knob** and plug the power back in. Then install from **Update pedal**.

If an install is interrupted, run it again.

## Tested

The firmware and the app pass their automated tests.

## Notes

* While OpenGP100 is installed, the official GP-100 app only shows "Device Connected" and cannot edit presets; use the Editor
  tab instead.
* Credit: OpenGP100 and its USB updater by Aleksey Khristolyubov, used with his permission. New drum sounds: CrocellKit by Lars
  Muldjord (CC BY 4.0).
* Unofficial, not affiliated with Valeton. Flashing can leave a pedal unusable; read [recovery.md](recovery.md) first.
