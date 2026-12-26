# Liquid Glass

The glass look lives in the library, not in the apps. An app asks for a *material*; the theme decides how it is drawn
(lens, blur, tint, rim light, shadow) and follows light/dark mode and `UIKIT_NO_TRANSPARENCY`.

`enum class Material` (`uikit/theme.hpp`):

| Material | Use |
|---|---|
| `Sidebar` | sidebar panel (frost, 24 pt blur; `SplitView` paints it flush to the window edge) |
| `Titlebar` | toolbar / title bar over scrolled content (continuous bar: no outline, no drop shadow) |
| `Popover` | popovers, tooltips, sheets, alerts |
| `Menu` | menus and submenus |
| `Glass` | Regular Liquid Glass: cards, toolbar groups, `ButtonStyle::Glass` buttons. Tone-compressed so text stays legible |
| `GlassClear` | Clear variant: almost no blur, no tone compression, optional dimming layer. For photos and video |
| `Knob` | small lens of clear glass over a track: toggle and slider knobs, the segmented-control selection |

Stock widgets use these automatically (sidebar, toolbar groups, popovers, menus, tooltips, glass buttons, toggles,
sliders, segmented controls). Custom drawing: `painter.drawMaterial(rect, radii, Material::Glass)`.
Colours come from `theme().colors.*`; avoid hard-coded colours in apps.

## Switching Liquid Glass on and off

`#include <uikit/glass.hpp>`: `enum class GlassMode { Auto, On, Off }`, `GlassMode glassMode()`,
`void setGlassMode(GlassMode)`, `bool liquidGlassActive()`, `int onGlassChanged(std::function<void()>)` /
`removeGlassListener(id)` (callbacks run on the UI thread).

- **Off** draws the classic 0.3-style material: a plain translucent blur with tint (no lens, dispersion, rim glow or
  adaptive tone), opaque knobs, flat glass buttons. `Theme::material()` returns that table, so custom code that starts from
  it follows the switch automatically; check `liquidGlassActive()` if you draw something special.
- Resolution order: environment `UIKIT_LIQUID_GLASS=auto|on|off|1|0` (for tests), then `liquid-glass=auto|on|off` in
  `~/.config/pulsar/uikit.conf` (INI; written by `setGlassMode()` and by Settings > Appearance > Liquid Glass), then Auto.
- **Auto** follows the desktop. On GNOME with the Pulsar glass shell extension's schema installed
  (`org.gnome.shell.extensions.liquid-glass@thinkingcoding1231.gmail.com`) glass is on when the extension uuid is in
  `org.gnome.shell enabled-extensions` and `enable-menu-glass` is true. Anywhere else (KDE, bare Wayland, tests) Auto is on.
  A missing schema is never an error (it is looked up with `g_settings_schema_source_lookup`).
- Changes are live: a GIO thread watches the conf file and the two GSettings schemas; every window repaints without
  restart. `UIKIT_NO_TRANSPARENCY=1` still turns materials into solid fills in either mode.

## The lens model

For a shape (rounded rectangle with per-corner radii, so also capsules and circles) the shader computes the distance
`depth` to the outline and the outward normal. Inside a bezel of `bezelWidth` points the backdrop is sampled from
further *inside* the shape, `refraction * glassLens(depth / bezel)` points along the inward normal. `glassLens` is the
refraction (Snell, n = 1.5) of a convex squircle height profile: 1 at the rim (vertical tangent), falling to exactly 0 at
the bezel width, so there is no seam where the lens ends. On top, `magnify` zooms the interior towards the centre.

Stability rules (implemented in `ui.frag`, mirrored in `src/render/glass_math.hpp` and tested in `tests/test_glass.cpp`):
the bezel is clamped to the smaller half side (a capsule or circle simply becomes a full dome), and the lens geometry
uses corner radii of at least the bezel so iso-depth lines are arcs: no crease along corner diagonals for any radius.

`dispersion` shifts the red channel's displacement outwards and the blue one inwards (by `dispersion/2`), giving a thin
colour fringe on the rim. The rim is a crisp ~1 pt line brightest where the edge faces the top-left light, nearly as bright at the opposite
(bottom-right) side and almost absent at the other two corners, plus a faint inner glow, blended with "screen" so it never clips.

## `MaterialStyle` fields

| Field | Range / unit | Meaning |
|---|---|---|
| `blurRadius` | pt | frost: dual-Kawase blur of the backdrop |
| `tint` | colour | laid over the blurred backdrop (premultiplied internally) |
| `saturation` | ~1..2 | vibrancy of what shows through |
| `noise` | 0..0.05 | grain; also dithers the output so wide areas do not band |
| `highlight` | colour | legacy top-edge stroke (0.4 materials leave it transparent; the shader rim replaces it) |
| `border` | colour | hairline outline |
| `fadeBottom` | 0..1 | fraction of the height over which the material fades out at the bottom |
| `bezelWidth` | pt, 0 = flat | width of the lens zone (clamped per shape) |
| `refraction` | pt | peak displacement at the rim |
| `rimStrength` | 0..1 | intensity of the specular rim line |
| `toneLow`, `toneHigh`, `toneCurve` | 0..1, 0..1, >0 | backdrop luminance is remapped into `[low, high]` before the tint. Identity (0, 1, 1) for Liquid Glass; the classic material uses it to compress contrast |
| `dispersion` | 0..1 | chromatic split at the rim (0.12 for panels, 0.2 for knobs) |
| `magnify` | 0..0.15 | interior zoom towards the centre (fraction) |
| `glow` | 0..1 | soft inner glow along the edges |
| `adaptive` | 0..1 | strength of the local legibility adjustment (Regular 0.35, Clear 0) |
| `legibleLow`, `legibleHigh` | 0..1 | luminance window for `adaptive`: backdrop darker than `legibleLow` is lifted, brighter than `legibleHigh` is dimmed. Light glass uses `legibleLow` 0.5, dark glass `legibleHigh` 0.55: text stays readable with no grey veil |
| `dim` | 0..1 | black dimming layer (Clear over bright content) |
| `interaction` | 0..1 | pressed/hover: brightens the glass, +30 % refraction, +15 % bezel, stronger rim and shadow. Animate it from `hoverAmount()` / `pressAmount()` |
| `shadowOpacity`, `shadowBlur`, `shadowOffsetY` | 0..1, pt, pt | outer drop shadow drawn by `drawMaterial`: after the glass (it never darkens the backdrop) and with the interior cut out (it never shows through the glass) |

All 0.4 fields default to 0 (off), so a `MaterialStyle` built by older code looks as before. `theme.material(m)` returns
the tuned values for both appearances; start from it and override fields:

```cpp
MaterialStyle m = theme().material(Material::Glass);
m.refraction = 20;
m.interaction = press;        // 0..1
painter.drawMaterial(r, r.height / 2, m);
```

Widgets draw their own shadows with `shadowOpacity`; do not add another `drawShadow` around a material.

## Look (0.4.1)

Tuned against the Control Center panel: the interior is almost clear (gentle 8-12 pt blur, tint of 10-14 %, saturation 1.1),
colours come from the backdrop, legibility from the local lift/dim, the rim is thin and bright, the lens bends the backdrop
in a 14 pt band (peak 20 pt), small controls are beads of glass (`Knob`: whole width is bezel, 8 % zoom) with soft shadows.
Light = milky clear glass with a white rim; dark = clear smoked glass with a little dimming.

## Performance

- Each material runs one regional blur (dual-Kawase, scissored to the shape plus its lens footprint and kernel margin).
  There are no full-screen passes. The blur radius picks the chain length (4 pt: one level, 24 pt: four). The lens,
  dispersion, rim and shadow are a few ALU operations and three taps of the blurred texture in the shape's own fragments.
- Backdrops are drawn immediately so a later material can blur the earlier one; batching is not possible by design.
- Nothing animates by itself; an idle window costs nothing.
- Keep many tiny glass controls cheap by leaving `blurRadius` at 1 (as `Knob` does).

## Reduce transparency

`UIKIT_NO_TRANSPARENCY=1` makes `Theme::material()` return opaque solid fills (no blur, lens, rim), keeping shadows and
borders.

## Testing the look

`UIKIT_APPEARANCE=light|dark`, `UIKIT_SCALE=1|2` and `UIKIT_SCREENSHOT=file.png UIKIT_SCREENSHOT_FRAMES=10` render a
window headlessly. A good test scene has colour gradients, text, sharp lines and a checkerboard behind each material
(refraction is invisible over flat colour). Check light and dark at scale 1 and 2, on OpenGL and Vulkan
(`UIKIT_RENDERER=opengl|vulkan`).

## Using glass in your app

Most of the time you do nothing: stock widgets (`Sidebar`, `Toolbar`, `Popover`, `Menu`, glass buttons, toggles) draw
their glass themselves and follow the user's Liquid Glass setting.

```cpp
// A card with glass behind it, and a glass button.
auto card = VStack({Label("Now playing").font(TextStyle::Headline), Label("Track name").secondary()})
                .padding(16)
                .background(Material::Glass)             // any WidgetHandle accepts a Material as background
                .cornerRadius(20);
auto fab = Button(Icon::Plus).style(ButtonStyle::Glass);

// Your own drawing:
Canvas([](Painter& p, const Rect& r) { p.drawMaterial(r, r.height / 2, Material::GlassClear); });
```

* Put glass over **content** (a picture, scrolling rows, video); over a flat background there is nothing to refract.
* Do not stack glass on glass; use `Material::Glass` for the container and plain fills inside.
* React to the user switching glass on/off with `onGlassChanged()` only if you draw something special; materials
  re-resolve on their own.
* A whole-window blur of the desktop behind your app (a translucent window) is a separate request:
  `WindowOptions{.backgroundBlur = true, .backgroundOpacity = 0.6}`; the compositor does it where supported.
* Test both states: `UIKIT_LIQUID_GLASS=on` and `off`, and `UIKIT_NO_TRANSPARENCY=1`.
