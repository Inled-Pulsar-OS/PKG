# Dock icons: same visual size

Pulsar Dock (`Pulsar-Dock`, fork of Dash to Dock, packaged by `pulsaros-gnome`)
scales every icon so that what is really drawn has the same size, whatever
transparent margin the PNG/SVG carries.

## What was measured

Visible-content size = larger side of the bounding box of pixels with alpha
above 0.1 (so soft shadows do not count), as a percentage of the square canvas,
icons rendered at 128 px from the theme in use (PulsarSymbols, inherits
MacTahoe-blue-dark). 190 launchers of the dev machine (without the
`pulsar-win-*` ones): 71 % to 100 %, most between 88 % and 92 % (macOS plate),
with outliers on both sides.

| Icon | Before | Scale | After |
|---|---|---|---|
| video-player | 81 % | 1.08 | 88 % |
| pulsar-files | 82 % | 1.07 | 88 % |
| nowtor (hicolor) | 82 % | 1.07 | 88 % |
| search-hub, calculator, code-oss | 88 % | 1.00 | 88 % |
| Chrome, Safari | 90 % | 1.00 | 90 % (inside the dead band) |
| Loupe | 93 % | 0.95 | 88 % |
| AppInstall | 98 % | 0.90 | 88 % |
| pulsaros-recovery logo | 99 % | 0.89 | 88 % |
| sayri (full bleed) | 100 % | 0.88 | 88 % |

Spread of the 12 icons of the table: 81-100 % before (ratio 1.23), 88-90 % after.
`docs/dock-icons-before-after.png`: top row before, bottom row after (rendered
with the same `iconMetrics.js` code; not a capture of the real shell).

## How it works

- `Pulsar-Dock/iconMetrics.js`: pure maths (alpha bounding box, scale,
  cache format). Tested with `node --test tests/iconMetrics.test.js`.
- `Pulsar-Dock/iconNormalizer.js`: resolves the file the dock will paint,
  reads it asynchronously at 96 px with GdkPixbuf (one icon at a time, never
  per frame), keeps the result in memory and in
  `~/.cache/pulsar/dock-icon-metrics.json` (key: file path + mtime, so a
  changed theme or a regenerated Clear/Tinted theme is measured again).
  Test: `gjs -m tests/iconNormalizer.test.js` (synthetic PNG/SVG, broken file,
  persistence, invalidation).
- `appIcons.js` (`_createIcon`) applies the scale to the St.Icon about its
  centre; `dash.js` applies the same factor to the high-resolution copy used
  by magnification. Bounce, running indicator, magnification, Liquid Glass and
  the Tinted/Clear override act on other actors and are unaffected.
- First paint of a never measured icon is at scale 1; it eases to its size
  (160 ms) once measured. Next sessions get it from the cache with no flash.

Rules: target = 88 % of the canvas (mode of the theme, so most icons are not
touched); correction below 3 % is skipped; maximum enlargement 1.35x (more
would blur a raster: a tiny glyph stays smaller and is not forced); minimum
0.75; never scaled past the canvas edge (nothing gets cropped).

Not normalised: symbolic icons, the Show Apps button and minimised window
thumbnails.

## Turning it off

Dock settings, "Same visual size for all icons", or
`gsettings set org.gnome.shell.extensions.dash-to-dock dock-normalize-icon-size false`
(takes effect at once). Delete the cache with
`rm ~/.cache/pulsar/dock-icon-metrics.json` if needed.

## Not verified

Not run in a real gnome-shell session (see the report): the logic and the
rendering of the algorithm are tested; the integration in `appIcons.js` /
`dash.js` and the preferences row still need a visual check in the shell.

## Packages to rebuild

`pulsaros-gnome` (Arch pkgrel 71, Debian 1.0.291), which ships `Pulsar-Dock`
(extension version 107, schema recompiled).
