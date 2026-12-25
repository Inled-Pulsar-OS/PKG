# Shared services

Besides widgets, `libuikit` provides what several apps used to duplicate. Each has its own page:

| Header | What | Page |
|---|---|---|
| `<uikit/app_icons.hpp>` | icons of installed apps and themed icons (GIO + gdk-pixbuf) | [icons](icons.md) |
| `<uikit/icon.hpp>` | Ionicons icon enum drawn by `Painter::drawIcon` | [icons](icons.md) |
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

## Maintaining the icon table

The Ionicons icon behind each `Icon` enumerator is declared in `MAP` (or composed in `CUSTOM`) in `tools/gen_ionicons.py`;
the source SVGs are vendored (pinned release) in `third_party/ionicons/svg`. To add one, append it to `icon.hpp` and to
`MAP`, run `tools/gen_ionicons.py --fetch` once (needs network; refreshes the vendored SVGs) and commit the regenerated
`src/widgets/ionicons_data.inc`. Without `--fetch` the generator is offline and reproducible; `--check` fails when
the committed file is stale. It needs `shapely` and `svgelements` (`pip install`). The `weight` argument of `drawIcon`
is ignored.
