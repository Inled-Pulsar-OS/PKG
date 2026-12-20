# Tuning the Pulsar UI Liquid Glass

Every Pulsar UI app (Finder, Settings, Calculator, Video Player, System Monitor, ...) draws its glass through one shared
library, `pulsar-uikit`. **There is a single place to change how the glass looks, and every app follows.** This guide
shows where it is, what each parameter does, and how to check your change without installing anything.

> This is the *uikit* glass (the apps). The GNOME Shell glass (dock, panels, shell popups) is a different thing, the
> `Pulsar-Liquid-Glass` extension, with its own settings. The uikit glass can follow that extension, see "Switch" below.

The look is still being refined. The reference is Apple's macOS Tahoe Liquid Glass, for example the Control Center panel
and the desktop widgets: an almost clear interior with vivid colours, a thin bright rim, and a lens that bends the
background only near the edge. Compare against real screenshots, not memory.

## 1. Where things live

| What | File |
|---|---|
| **The parameter tables (start here)** | `pulsar-uikit/src/theme/theme.cpp`, function `Theme::material()` |
| Meaning and ranges of every parameter | `pulsar-uikit/include/uikit/theme.hpp`, struct `MaterialStyle` |
| The rendering (lens, rim, dispersion, glow, shadow) | `pulsar-uikit/shaders/ui.frag` (backdrop branch) |
| Lens profile maths, mirrored on the CPU for tests | `pulsar-uikit/src/render/glass_math.hpp` |
| On/Off/Automatic switch | `pulsar-uikit/include/uikit/glass.hpp`, `src/core/glass*.{cpp,hpp}` |
| Full reference | `pulsar-uikit/docs/liquid-glass.md` |
| Tests | `pulsar-uikit/tests/test_glass.cpp` |

`Theme::material(Material)` returns a `MaterialStyle` for each material kind. When glass is on, it starts from a base
and then a `switch` adjusts it per kind. **Most tuning is editing numbers in that function.**

Materials: `Sidebar`, `Titlebar` (flat bar, no lens), `Popover`, `Menu`, `Glass` (regular: cards, toolbar groups, glass
buttons), `GlassClear` (for photos and video), `Knob` (small beads: toggle/slider knobs, segmented selection).

## 2. The parameters

Edit these in `Theme::material()` (the `if (liquidGlassActive())` block). Units are points (pt) unless noted.

| Parameter | Try | Effect |
|---|---|---|
| `blurRadius` | 4 to 24 | Frost. Lower = the background stays recognisable (Apple is gentle, about 8 to 12). |
| `tint` | alpha 0.04 to 0.2 | Colour laid over the blurred background. Raise it for contrast, lower it for clarity. |
| `saturation` | 1.0 to 1.6 | Boosts the colour that shows through. |
| `bezelWidth` | 8 to 30 | Width of the edge band where the lens bends the background. |
| `refraction` | 8 to 40 | How far the background is displaced at the very edge. The main "glass thickness" knob. |
| `dispersion` | 0 to 0.4 | Thin red/blue colour fringe at the edge. 0 = none. |
| `magnify` | 0 to 0.15 | Zooms the interior. Used on knobs. |
| `rimStrength` | 0 to 1 | The bright 1 pt specular edge, lit from the top-left. |
| `glow` | 0 to 1 | Soft light just inside the rim. |
| `adaptive`, `legibleLow`, `legibleHigh` | 0 to 1 | Keeps text readable without a grey veil: dark content under light glass is lifted (`legibleLow`), bright content under dark glass is dimmed (`legibleHigh`). `adaptive` is the strength. |
| `dim` | 0 to 1 | Black layer under the tint. Useful for `GlassClear` over bright video. |
| `shadowOpacity`, `shadowBlur`, `shadowOffsetY` | 0..1, pt, pt | Soft drop shadow, drawn outside the glass only. |
| `noise` | 0 to 0.02 | Grain that stops gradients banding. Keep it small. |

The two appearances are tuned separately inside the same function (`dark ? ... : ...`). Always check both.

Common adjustments:
- **Looks grey or foggy**: lower `tint` alpha, lower `blurRadius`, lower `adaptive`.
- **Text hard to read**: raise `adaptive` a little, or `tint`, before raising `blurRadius`.
- **Edge not "glassy" enough**: raise `refraction` and `bezelWidth` together, then add a little `dispersion`.
- **Rim too harsh or too faint**: `rimStrength` and `glow`.
- **Flat over plain colour**: expected. The lens only shows over detail (see testing below).

## 3. Build and check your change (nothing installed)

You need the build dependencies from `pulsar-uikit/DEBIAN/control` or the Arch `PKGBUILD` (SDL3, FreeType, OpenGL/Vulkan
headers).

```bash
cd pulsar-uikit
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure      # glass maths and mode tests
```

Render a window to a PNG (headless friendly, no interaction needed):

```bash
UIKIT_APPEARANCE=dark  UIKIT_SCALE=2 UIKIT_SCREENSHOT=/tmp/glass-dark.png  UIKIT_SCREENSHOT_FRAMES=10 \
  build/applications/component_gallery/uikit-gallery
UIKIT_APPEARANCE=light UIKIT_SCALE=2 UIKIT_SCREENSHOT=/tmp/glass-light.png UIKIT_SCREENSHOT_FRAMES=10 \
  build/applications/component_gallery/uikit-gallery
```

Open both PNGs and compare with an Apple screenshot of the same kind of control. Tips:
- Judge over a **colourful, detailed background** (gradients, text, thin lines). Over flat colour a lens is invisible.
- Check light and dark, scale 1 and 2.
- Check both renderers: `UIKIT_RENDERER=opengl` and `UIKIT_RENDERER=vulkan` should look the same.
- Check the real apps too (Finder sidebar and toolbar, Settings, the Video Player controls), not just the gallery.

Run apps under a throwaway desktop session if you do not want test windows on your own screen.

## 4. Switch Liquid Glass on and off

Users can choose **Automatic / On / Off** in Settings > Appearance > Liquid Glass. The same choice can be made
without the UI:

- Environment (wins over everything, good for tests): `UIKIT_LIQUID_GLASS=on|off|auto`
- Per user: `liquid-glass=on|off|auto` in `~/.config/pulsar/uikit.conf`. Running apps pick the change up live.
- **Automatic** follows the GNOME extension: glass is on when the `Pulsar-Liquid-Glass` extension is enabled and its
  `enable-menu-glass` setting is true. On any other desktop it is on.

When it is off, apps get the old plain translucent material. Both looks live in `Theme::material()`, so do not delete
the off path (`classicMaterial`).

Reduce transparency (`UIKIT_NO_TRANSPARENCY=1`) always gives solid fills, in either mode.

## 5. Changing the shape of the effect

If the numbers are not enough, the lens itself is in `shaders/ui.frag`:

- The edge distance and normal are computed from the rounded-rectangle outline.
- Inside the bezel the background is sampled from further inside the shape by `refraction * glassLens(depth / bezel)`.
- `glassLens` (`src/render/glass_math.hpp`) is a convex-bump refraction profile: strongest at the rim, exactly zero at
  the bezel width so there is no visible seam.
- Rim, glow and dispersion are added after the lens.

If you change `glassLens` or the stability rules, update the matching code in the shader and run `ctest`: the tests check
the profile is finite, monotonic and zero past the bezel, for tiny and huge radii.

## 6. Adding a new look for one widget

Do not hard-code numbers in an app. Ask the theme and override only what you need:

```cpp
MaterialStyle m = theme().material(Material::Glass);
m.refraction = 24;
m.interaction = pressAmount();   // 0..1, brightens and strengthens the lens
painter.drawMaterial(rect, radius, m);
```

Because the starting point is `theme().material()`, your widget still follows light/dark, reduce transparency and the
On/Off switch.

## 7. Before you send a change

1. `ctest` passes.
2. Screenshots in light and dark, scale 1 and 2, attached to the pull request, next to the Apple reference.
3. Text on the glass is readable over bright and dark backgrounds.
4. `UIKIT_LIQUID_GLASS=off` still renders the classic look.
5. Bump `pkgver` in `arch/pkgbuilds/pulsar-uikit/PKGBUILD` and the version in `pulsar-uikit/CMakeLists.txt` and
   `pulsar-uikit/DEBIAN/control`. Apps built against an older uikit must be rebuilt when `MaterialStyle` changes
   (the layout is part of the ABI).

Written by claude and dario amodei horse