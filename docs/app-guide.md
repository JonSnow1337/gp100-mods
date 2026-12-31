# App guide

## The firmware

**Firmware**, at the bottom of the left menu, is where everything starts.

<img src="img/app-firmware.png" width="100%" alt="The Firmware page: what goes into the firmware as tiles, the pedal's screen, the steps and the button">

* **Build:** give it Valeton's official file (only once) and choose the effects, drum kit, boot animation, screen theme, effect names, presets and options. **Build and update pedal** makes the firmware and installs it, and asks
  before it writes anything. Your presets and settings stay. **Save as a file...** only makes the file.
* **Update pedal:** install a firmware file you already have, back up and restore, or go back to Valeton's firmware.
* An orange dot on **Firmware** means that this app has a newer version than the pedal.

## Editing presets

Connect the pedal by USB and open the **Effects** page. The pedal must run the OpenGP100 that comes with this app (install it on
**Firmware**; the app and its firmware share one version number). Valeton's update file is not needed.

* Pick a preset from the list, then change its name at the top, and its volume and tempo under the chain. In a small window the list is behind **☰**.
* **Find a preset** above the list filters it by name or number. Empty slots are hidden; a right click on the list shows them. **New preset** goes to the first empty one.
* **Delete a preset** with a right click on it: its effects, settings and name go, and the slot is empty. It asks first; there is no undo.
* Click an effect to see its knobs. The light under it, or the switch beside its name, turns it on and off.
* **Click its name to swap it:** a short list of the same kind; type to search all effects. **All effects...** opens the big list.
* Add effects until the pedal's power is used up (at most 32), remove them, and drag them to reorder the chain.
  A preset with more than 8 needs version 0.5.5 or newer: older firmware cannot read it.
* The big list searches every name an effect has: the device, its maker, Valeton's old name, and who played the original ("gilmour"). It can show one
  genre only, sorts by popularity, name or power, keeps your favorites together, and the panel at the right says what the chosen one sounds like.
* Link the expression pedal to a knob (right click the knob). **Expression** under the chain chooses what the pedal does.
* Choose which footswitch switches an effect on and off in STOMP mode.
* **A footswitch can move a knob to a second value and back:** right click the knob (or use the **Footswitch** button) and pick − or +, then turn **Pressed** to
  the value a press shall bring. In STOMP mode a press brings it and the next one goes back; in MOMENTARY it stays while your foot is down. Up to four knobs per
  preset. The expression pedal lets go of such a knob, and saving keeps the knob's first value.
* **MIDI switch** (right click on an effect in the chain) puts it on one of 15 switches (CC 102 to 116), saved with the preset: your MIDI controller sends 0 for on and 127 for off. Several effects can
  share one. Without that, CC 48 to 56 switch all effects of one type; the menu shows which.
* **⋯** at the top right has what you need now and then: save a copy, preset files, captures, cabinets and the outputs.
* **Riff** under the chain repeats something you played while you turn the knobs. **Spectrum** beside it shows how loud the sound is from bass to treble.
* **⋯ > Captures...** loads your `.nam` files onto the pedal (ten slots); the NAM effect's Capture knob lists them by name.
* **⋯ > Cab IRs...** loads your own cabinet impulse responses (`.wav`) into the 20 user cab slots, or takes some of the 13 that come with the app. See [cab IRs](user-irs.md).
* **⋯ > Output** changes the settings of the output jacks and of the headphones, and which of the two plays. These belong to the pedal,
  not to a preset, and are stored without **Save**.
* **Power** under the chain shows how full the pedal is; a click opens the details. The lists show what every effect takes.

Changes play at once but are only stored when you press **Save**, which is there once something changed. **A/B** plays the saved version for comparison; **⋯ > Discard changes** goes back to it.
Changes made on the pedal show up by themselves (F5 reads everything again).

## Practising

The app is also a practice room; the pedal is its sound card. Everything follows your own instrument: 4 to 9 strings, any tuning.

* **Tabs:** drop a Guitar Pro, MusicXML or MIDI file on the window. (MIDI has no tab: the app chooses the places on the neck.) It shows notes and tab, plays every instrument at any speed, repeats a part, and
  **Play along** listens and colors every note: right, early, late, wrong, missed, or not sure.
* **Songsterr:** paste a link or a name; the browser opens it, and the Guitar Pro file you download there (Songsterr Plus) opens in the app by itself.
* **In the tab player:** space bar plays, ← → go bar by bar, ↑ ↓ change the speed, R repeats, U speeds up every round, P mutes your part, M is the
  metronome, I shows the instruments, + and − zoom; the same is under **Practice options**. On the map of the song, in the bar at the bottom: click to go there, drag to choose bars, double click to repeat a section.
* **The bar below every page** has one play button for what the page is about: a song, an exercise, a riff, or else the metronome and the pedal's drums (click their name to choose). At the right are
  the tuner, the looper, **Remember my playing** (the round dot) and the pedal's volume. The loudspeaker opens all volumes, and where you listen: on the pedal, on this computer, or through
  another interface the pedal is plugged into.
* **Practice:** exercises for the neck, technique, scales, chords and arpeggios, with a metronome and the same marks. *Play over chords* gives you a chord loop to improvise over, without marks.
* **Fretboard:** scales, chords and intervals on the neck, positions, CAGED, grips, and what you are playing right now.
* **My progress:** how often, how well, and what to work on.

A video as boot animation needs one more part too (39 MB on Windows, 68 MB on Linux): the app offers it when you choose one. GIFs and pictures work without it.

Listening works on Linux and Windows. Tabs need one more part, about 130 MB: click **Download tab support** on the Tabs page, then start the app again. The app hears
best with **Pedal > Sound and USB > Dry on the left, effects on the right**.

## The pedal's settings

**Pedal** in the left menu has what the pedal keeps for all presets: sound and USB, footswitches, tempo, drums and looper, and the limiter. Changes are stored at once.
**Reset** has the factory reset, and a copy of the pedal's memory for a bug report.

## When something goes wrong

**Settings > Report a problem** packs the app's error log and a copy of the pedal's memory (your presets and settings) into one `.zip` and opens a filled-in GitHub issue. The app sends nothing by itself: you drag the file
into the issue, and everybody can see it there.
