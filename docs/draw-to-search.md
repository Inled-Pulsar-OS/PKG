# Draw to Search and Shake to find

Two pointer gestures of Pulsar OS, both in the `pulsaros-circle-to-search` package (extension
`pulsar-circle-to-search@inled.es`, settings schema `org.gnome.shell.extensions.shotzy`, kept for existing
configurations).

| Gesture | What you do | What happens |
|---|---|---|
| **Draw to Search** (formerly Circle to Search) | Draw circles with the pointer two to four times in a row (setting `draw-circles`, 2 by default) within about 1.8 s per lap (a relaxed hand is fine) | The screenshot / search overlay opens: select an area, copy its text with OCR, ask Sayri, search with Google Lens |
| **Shake to find** | Shake the pointer quickly from side to side | The cursor grows (setting `shake-size`, 3x by default) while you shake, and goes back to normal when you stop. Nothing opens |

A single circle, a shake, a drag, selecting text, painting with the button down, a menu, the overview, the lock screen
and (optionally) a window in full screen never open the overlay.

## How it is built

* **Activity-driven sampling (`pointerSampler.js`), not stage events.** The first version listened to the stage
  `captured-event` motion events, and that only works on the empty desktop: on Wayland, while the pointer is over a client
  window mutter hands the pointer to that client and the shell stage emits no motion events (measured on GNOME Shell 51.2
  in a VM: 112 events over the desktop, 0 over a text editor, 0 on `window_group` and `uiGroup` too). The sampler arms a
  one-shot "user active" watch on the core idle monitor, which sees every input whatever is under the pointer. At rest
  nothing runs (no timer). The first input starts a 16 ms timer that reads `global.get_pointer()` and feeds the engine only
  when the position or the buttons changed; after 300 ms without movement the timer is removed and the watch re-armed.
  The engine costs about 40 to 60 ns per sample on preallocated typed arrays.
* **`gestures.js`** is pure JavaScript (no Clutter or GLib), so it runs in the shell and in the tests.
  * `CircleDetector` integrates the turning angle between steps of at least 12 px. A circle adds 2 pi per lap. It fires when
    the angle reaches `circles` laps (88 % of each), at least 70 % of the turning goes one way, and the path is round
    (diameter between 40 and 900 px, not wider than 1.6 times the diameter its length implies, aspect up to 3:1). Sharp
    reversals (more than about 126 degrees) reset it.
  * `ShakeDetector` counts reversals: a turn of more than about 110 degrees that ends a stroke of at least
    `minStroke` px at 0.45 px/ms or more. 3 to 5 reversals (by sensitivity) inside 0.7 to 1 s make a shake, and it stays
    active while reversals keep coming. Each reversal stroke must run against the previous one (collinear), so the chords of a fast, coarsely sampled circle do
    not count. `shakeOptionsFor()` derives the options from the sensitivity (stroke needed capped at 90 px, also on 4K).
  * `GestureEngine` feeds both recognisers. A circle with more than half of its turning done is never reported as a shake;
    the circle window is 1.8 s per lap requested.
* **`cursorFinder.js`** draws the bigger cursor with the same technique as the GNOME magnifier: the sprite texture of
  `Meta.CursorTracker` painted by a Clutter actor that follows the pointer. The real cursor is hidden through
  `inhibit_cursor_visibility()` only while the copy shows, and always given back (hide, destroy and `disable()`). It has
  a single timer (120 ms) that exists only while the effect is on screen.

## Tests

```
node tests/gestures.test.js        # from pulsaros-circle-to-search/
gjs -m tests/gestures.test.js
```

Synthetic traces at 60, 125, 250 and 1000 Hz with hand noise: two and three laps, ovals, tilted and drifting circles,
shakes in several directions, and false-positive checks (single circle, a lap and a half, slow circles, tiny and huge
circles, figure of eight, straight drags, reading text, slow selection sweeps, and five simulated hours of everyday
pointer use with reaches, corrections and pauses). The test also prints the cost per sample. Section 3c replays the
traces as the sampler delivers them over a window (16 ms timer, jitter, stalls of 30 to 120 ms, rest resets). The script
`tests/qmp-gesture.py` injects circles and shakes into a QEMU VM through QMP for the real-shell check.

## The capture tool, macOS-style (design, not built yet)

Draw to Search opens GNOME's screenshot UI (`Main.screenshotUI`), which the extension already extends with the OCR, Sayri,
Lens and QR buttons. The plan is to give that tool the flow people know from macOS, with a look of its own:

* **Floating bar at the bottom centre** with: capture entire screen, capture a window, capture a selection, record the
  screen, record a selection; a divider; **Options**; **Capture**. The same keys as macOS for the flow: `Shift+Super+5` opens the
  bar, `Esc` closes it, `Space` switches between selection and window, `Enter` captures.
* **Options menu:** where to save (clipboard, Desktop, Pictures, Documents, ask each time), timer (none, 5 s, 10 s), show
  the pointer, remember the last selection, show the floating thumbnail.
* **Floating thumbnail** after a capture, bottom right, for a few seconds: click to open in Files, drag into any app,
  swipe away to save, a button to copy.
* **Window capture** highlights the window under the pointer with a rounded overlay.
* **Implementation:** most of the look is CSS and layout of the existing panel (`ui._panel`, the type buttons and the
  bottom row that the extension already re-parents). Recording uses `Shell.Screencast`, as the shell does. Icons: the symbols already in the theme;
  nothing is drawn after an Apple icon,
  and the names in the interface are the generic ones above.
* **Open question:** a design from the KDE "Forma" project was mentioned. Nothing of it has been read or used: its
  licence has to be checked before its code or assets are looked at, and its design is only a reference for the flow.

## Pending in a real shell

The recognisers are tested. What needs a real GNOME Shell session (the host session is not used for this, and no headless
shell is started):

* the enlarged cursor on Wayland (texture, hotspot and scale on HiDPI),
* the cursor staying hidden/shown correctly when the extension is disabled while the effect shows,
* the feel of the thresholds with a real touchpad and mouse (settings `shake-sensitivity` and `draw-circles`).
