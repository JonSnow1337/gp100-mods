# GP-100 Firmware Builder 0.4.1.1

A small bug-fix release. Bundled pedal firmware: **OpenGP100 0.3.9**.

## Fixed

* **Footswitch hold:** holding the **left** footswitch used to start a hidden tap-tempo mode (every press then changed the BPM).
  Now holding **either** footswitch switches between PATCH and STOMP. Tap tempo can no longer be started from the footswitches.
* **Editor, dragging a knob** is smooth: values the pedal sends back while you drag no longer pull the knob around.
* **Editor, typing a value:** the number box now closes when you click anywhere else, press Enter, or press Esc (Esc cancels).

## New

* **Editor, Save as…** stores a copy of the preset under a new name in another slot. The preset you are editing stays open
  with its unsaved changes, so you can keep experimenting and still get the usual warning when you leave it.
  Needs firmware 0.3.9 (Update pedal tab).
