# PulsarSymbols

The default symbolic icon theme of Pulsar OS, built from [Ionicons](https://ionic.io/ionicons) (MIT licence,
Copyright (c) 2015-present Ionic). The licence text is in `third_party/ionicons/LICENSE` and installed as
`/usr/share/licenses/pulsaros-symbols/IONICONS-LICENSE`.

- `symbolic/` contains recolourable SVGs for the XDG icon names used by the shell, GNOME apps and Pulsar apps (Wi-Fi,
  Bluetooth, battery, audio, folders, trash, media controls, MIME types...). GTK only recolours fills, so each Ionicons
  stroke is converted to a filled outline by `tools/generate_theme.py`. Symbols Ionicons has no drawing for (sidebar,
  columns, keyboard, zoom, text alignment and styles, Wi-Fi off) are composed from the same 32 px round strokes.
- Nothing in the theme comes from Apple's SF Symbols. Earlier versions were traced from them; this release removes all
  of that artwork.

`index.theme` follows the freedesktop icon theme spec (scalable symbolic contexts). It inherits `MacTahoe-blue-dark`,
`Adwaita` and `hicolor`, so full-colour application icons and the few names without a drawing still resolve.

Regenerate (offline; commit the result, package builds only copy it):

```sh
python3 -m venv /tmp/v && /tmp/v/bin/pip install shapely svgelements
/tmp/v/bin/python tools/generate_theme.py --stage .          # add --fetch to refresh the vendored Ionicons
```
