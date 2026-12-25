# Pulsar Draw to Search

Pulsar OS fork of Shotzy (GPL-3.0). It adds two pointer gestures:

- **Draw to Search**: draw circles with the pointer two or more times in a row (2 to 4, setting `draw-circles`) and the
  screenshot / search overlay opens: OCR, Sayri, Google Lens. One circle, a shake or a drag never open it.
- **Shake to find**: shake the pointer quickly and the cursor grows (setting `shake-size`) for a moment, like the
  "shake to find the cursor" of other desktops. It opens nothing.

How it works: the gestures are recognised from the stage motion events, so nothing runs while the pointer rests (no
timer, no polling). Dragging with a button pressed, menus, the overview and full-screen windows (optional) are ignored.
The recognisers are in `gestures.js` (pure JavaScript, tests in `tests/gestures.test.js` of the package source:
`node tests/gestures.test.js` or `gjs -m tests/gestures.test.js`).

Settings (schema `org.gnome.shell.extensions.shotzy`, kept for existing configurations): `draw-enabled`,
`draw-circles`, `draw-ignore-fullscreen`, `shake-enabled`, `shake-sensitivity`, `shake-size`.
`disable-shake-with-mouse` is no longer used.

---

# Shotzy

Image search on Google Lens, OCR and QR scan directly from the built-in GNOME Screenshot tool.

[![Watch demo]()](https://github.com/user-attachments/assets/90a6394f-106a-43af-aaf4-62a27cb8a25f)

## Installation

### Dependencies:
Install **Tesseract OCR** and **zbar-tools** before proceeding
(if you wish to use OCR / QR scanning):
```bash
# Arch
sudo pacman -S tesseract tesseract-data-eng
sudo pacman -S zbar

# Ubuntu/Debian
sudo apt install tesseract-ocr
sudo apt install zbar-tools
```
Shotzy detects installed OCR languages from `/usr/share/tessdata`.

[Install](https://github.com/tesseract-ocr/tessdata/tree/main) extra Tesseract language packs to make them selectable in the OCR settings.

---

### GNOME Extensions Portal
> https://extensions.gnome.org/extension/9707/shotzy/
---

### Manual Install
```bash
mkdir -p ~/.local/share/gnome-shell/extensions/shotzy@SamkitJain660.github.io && \
wget -qO- https://github.com/SamkitJain660/Shotzy/archive/refs/heads/main.tar.gz | \
tar -xz --strip-components=1 -C ~/.local/share/gnome-shell/extensions/shotzy@SamkitJain660.github.io
```
Compile schemas:
```bash
glib-compile-schemas ~/.local/share/gnome-shell/extensions/shotzy@SamkitJain660.github.io/schemas/
```
Then restart GNOME Shell and enable the extension:
```bash
gnome-extensions enable shotzy@SamkitJain660.github.io
```
