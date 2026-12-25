# Theme, colours and fonts

Complete program: [`examples/theme.cpp`](examples/theme.cpp).

## Appearance and accent

An app follows the desktop's light/dark preference and accent colour by default and switches **live** when they
change. The user's choice is stored in the app settings.

```cpp
app.setAppearanceMode(AppearanceMode::System);   // System (default) | Light | Dark
app.setDefaultAppearanceMode(AppearanceMode::Dark);  // only until the user picks one; not saved (media players)
app.setAccentColor(accentChoices()[2].color);    // fixed accent from the macOS palette (saved)
app.setAccentFollowsSystem(true);                // the default
```

`App::appearance()` is the effective `Appearance::Light|Dark`. For tests `UIKIT_APPEARANCE=light|dark` overrides it
without saving.

`AppearanceSettings(app)` (see [components](components/appearance_settings.md)) is a ready-made settings section
with the Auto/Light/Dark and accent pickers.

## `Theme`

`uikit::theme()` returns the live `const Theme&`; fetch it when you draw or build, never cache colours across
appearance changes (override `onThemeChanged()` in a custom widget to refresh anything derived from it).

```cpp
struct Theme { Appearance appearance; ThemeColors colors; ThemeMetrics metrics;
               Font font(TextStyle) const; MaterialStyle material(Material) const; bool isDark() const; };
```

### `ThemeColors`

| Group | Fields |
|---|---|
| Accent | `accent`, `accentHover`, `accentPressed`, `onAccent` (text/glyphs on accent fills) |
| Text | `label`, `secondaryLabel`, `tertiaryLabel`, `quaternaryLabel`, `placeholder` |
| Surfaces | `windowBackground`, `contentBackground` (lists), `controlBackground` (text fields) |
| Controls | `control`, `controlHover`, `controlPressed`, `controlBorder`, `controlShadow`, `toggleOff`, `knob`, `knobBorder` |
| Fills | `fill`, `secondaryFill`, `tertiaryFill` (tracks, wells) |
| Lines & states | `separator`, `focusRing`, `textSelection`, `selection`, `unemphasizedSelection`, `hover`, `destructive` |
| Window | `shadow`, `windowBorder`, `windowHighlight` |
| Palette | `red orange yellow green mint teal cyan blue indigo purple pink brown gray` (icons, badges, charts) |

`Color` (`<uikit/color.hpp>`): `Color::hex(0x0A84FF)`, `Color::rgb8(r,g,b)`, `Color::parse("#RRGGBB")`,
`.withAlpha(a)`, `.mix(other, t)`, `.lighter(±amount)`, `.luminance()`. Components are sRGB in 0..1, straight alpha.

### `ThemeMetrics`

Standard sizes the stock widgets use, so custom widgets look native: `controlHeight` (24), `controlRadius`,
`rowHeight` (28), `sidebarWidth` (220), `menuRadius`, `popoverRadius`, `spacingSmall/spacing/spacingLarge`
(6/12/20), `toggleWidth/Height`, `titlebarHeight` (52), `animationFast` (0.15 s), `animation` (0.25 s)…

## Type scale

`TextStyle` is the macOS scale: `LargeTitle, Title1, Title2, Title3, Headline, Body, Callout, Subheadline,
Footnote, Caption`. `Label("x").font(TextStyle::Title2)`. A `Font` is `{size, weight, lineHeight, family, italic}`;
derive variants: `theme().font(TextStyle::Body).withSize(20).withWeight(FontWeight::Bold).withItalic()`.
`FontWeight` is `Thin, Light, Regular, Medium, Semibold, Bold`.

The built-in family is **Open Runde** (the Pulsar OS UI font; Inter is embedded too as `uikit::kFontInter`, the fallback and the face for dense text). For others (`<uikit/font.hpp>`):

```cpp
if (auto mono = systemFontFamily("monospace")) {            // fontconfig pattern, installed fonts
    Font f = theme().font(TextStyle::Body).withFamily(*mono);
    label.font(f);
}
auto family = registerFontFamily({.regular = {"/path/Font-Regular.ttf"}, .bold = {"/path/Font-Bold.ttf"}});
addFallbackFontFamily(*systemFontFamily("sans-serif:lang=ja"));   // glyphs the main font lacks (CJK, symbols)
std::vector<std::string> names = systemFontFamilies(/*monospaceOnly=*/true);   // for font pickers
LineMetrics m = fontMetrics(font);  float adv = glyphAdvance(U'W', font);       // terminals, code views
```

Missing bold/italic faces are synthesised. If glyphs of a script are missing (CJK, symbols), register a fallback
family with `addFallbackFontFamily()` as above.

## Materials

`Material` names the glass kinds (`Sidebar, Titlebar, Popover, Menu, Glass, GlassClear, Knob`);
`theme().material(m)` returns its tuned `MaterialStyle`. See [Liquid Glass](liquid-glass.md).

## Reduce transparency and scale

`UIKIT_NO_TRANSPARENCY=1` turns every material into an opaque fill; `UIKIT_SCALE=2` forces the UI scale. Neither
needs code in your app.
