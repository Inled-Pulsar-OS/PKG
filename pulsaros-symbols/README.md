# PulsarSymbols

The default icon theme of Pulsar OS, built from Apple's
[SF Symbols](https://github.com/andrewtavis/sf-symbols-online) glyph set.

- `symbolic/` contains traced, recolourable SVGs for the XDG icon names used by
  the shell, GNOME apps and the Forma suite (Wi-Fi, Bluetooth, battery, audio,
  folders, trash, media controls, MIME types…).
- `scalable/apps/finder.svg` is the macOS Finder face, also installed at 16,
  24, 32, 48, 64, 128, 256 and 512 px.
- `scalable/apps/org.gnome.Settings.svg` (and its aliases) is the polished
  MacTahoe Settings gear, used by gnome-control-center and System Settings.

`index.theme` follows the freedesktop icon theme spec: every symbolic context
has a `Size`/`MinSize`/`MaxSize`, every app size is a fixed-size directory with
`Context=Applications`, and icons are also available as scalable SVGs. It
inherits `macOS-27-Icons`, `MacTahoe-blue-dark`, `Adwaita` and `hicolor`, so
full-colour app icons with no SF equivalent still resolve. Build it with:

```sh
bash prepare-assets.sh /tmp/pulsar-symbols-stage
```
