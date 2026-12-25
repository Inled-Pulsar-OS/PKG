# Shared services

Besides widgets, `libuikit` provides what several apps used to duplicate. Each has its own page:

| Header | What | Page |
|---|---|---|
| `<uikit/app_icons.hpp>` | icons of installed apps and themed icons (GIO + gdk-pixbuf) | [icons](icons.md) |
| `<uikit/icon.hpp>` | SF Symbols enum drawn by `Painter::drawIcon` | [icons](icons.md) |
| `<uikit/i18n.hpp>` | gettext translations, plurals, contexts | [translating](translating.md) |
| `<uikit/media_player.hpp>`, `<uikit/audio.hpp>`, `<uikit/video.hpp>` | FFmpeg player, audio sink, GPU video texture (link `uikit::media`) | [media](media.md) |
| `<uikit/glass.hpp>` | Liquid Glass on/off and change notifications | [liquid-glass](liquid-glass.md) |
| `<uikit/font.hpp>` | font families, fallbacks, metrics | [theming](theming.md#type-scale) |
| `<uikit/settings.hpp>` (via `App::settings()`) | persistent preferences | [windows](windows.md#settings) |
| `<uikit/scroll_physics.hpp>` | momentum and rubber-band scrolling for custom scrollers | [drawing](drawing.md) |
| `<uikit/json.hpp>` | small JSON reader | below |

## JSON (`<uikit/json.hpp>`)

`uikit::json::Value` is a minimal, lenient **reader** (no writer), meant for tool output and small API replies.
Malformed input yields null values, never exceptions; missing keys give a null value too.

```cpp
auto doc = uikit::json::Value::parse(text);
std::string name = doc["name"].str("unknown");          // string with fallback
double size      = doc["size"].number(0);
for (const auto& item : doc["items"].array()) { /* … */ }  // array() / object() are empty for other types
```

## Maintaining the SF Symbols table

The symbol for each `Icon` enumerator is declared in `tools/gen_sf_symbols.py`. To add one, append it to `icon.hpp` and
to that table, then run `tools/gen_sf_symbols.py <SF-Symbols-repo>/light` and commit the regenerated
`src/widgets/sf_symbols_data.inc`. The `weight` argument of `drawIcon` is ignored (regular weight only).
