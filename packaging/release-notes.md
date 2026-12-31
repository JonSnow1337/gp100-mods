Standalone GP-100 Firmware Builder for Windows and Linux. Unzip and run. You need your own copy of Valeton's official GP-100 Firmware V2.1.

## New

* **A new look for the whole app:** fewer buttons, one play button, and a Firmware page where one button builds the firmware and installs it.
* **Footswitches:** momentary mode, where effects switch while your foot is down (#52), and a footswitch can move a knob to a second value and back (#48).
* **MIDI:** 15 switches per preset (CC 102 to 116) for the effects you choose (#58).
* **Looper:** undo the last overdub with the right footswitch, or in the app.
* **Tuner:** All strings. Strum once and see which string is off.
* **Input Level:** the input gain as an effect, so a preset can have its own.
* **Test Drive:** learn the expression pedal with a car.
* **11 drum kits,** or mix your own.
* **13 more cabinets,** computed from the speaker makers' curves.
* **Choosing an effect:** a short list with search, what each effect sounds like and who played it.
* **Effect builder:** a guide with six missions, and knobs you can drag into another order (#50). For developers: `process_beat` (#55).
* **Practice:** play over chords, open MIDI files as tabs, and cut out the good moment of what you played.
* **Report a problem:** the app packs what is needed for a bug report.

## Better

* Presets change almost without a gap, and the looper and drums play on.
* Far fewer clicks when you turn knobs, start or stop something.
* What you do on the pedal shows in the app at once.
* More effects fit into a preset.
* The download is about half as big (#61).

## Fixed

* Windows: the Effect builder stopped with error 0xc000001d on many computers.
* Once in a while the pedal started without sound after an update.

## Good to know

* **Install the new firmware too:** many of the new things need it.
* **Some presets sound a little different:** Pre Delay of Room, Hall, Church, Mod Verb and Shimmer now moves the whole reverb, and cabinets change by up to 1.5 dB.
* 15 effects count for a little more power. In a preset that was full, the pedal may switch one effect off.
* **Tabs:** click **Download tab support** once more after this update.
* The app's backup does not include your own effects. Save them in the app too.

Much of this release is the work of [DmytroNikitchenko](https://github.com/DmytroNikitchenko01). Thank you!

Build the firmware and install it on the **Firmware** page.

**macOS:** there is no download. You can build the app from source (see docs/developers.md); it is untested, and reports and fixes are welcome.

**Disclaimer:** unofficial, not affiliated with Valeton, provided as is without warranty. Flashing can leave the pedal unusable, and a firmware
update with the official GP-100 app can erase the presets on it.
**OpenGP100:** it replaces Valeton's firmware, and the official GP-100 app stops working with the pedal. It will only show "Device Connected" and
can't edit your effect patches: use this app's **Effects** page instead. The official app works again only when the pedal is in recovery mode, and
then only to install a firmware update (for example to go back to Valeton's firmware).

**Recommendations:** back up your presets first, don't unplug the pedal or USB cable during the update, and read
[docs/recovery.md](https://github.com/JonSnow1337/gp100-mods/blob/v0.6.2/docs/recovery.md) before flashing.
