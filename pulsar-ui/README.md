# PulsarUI

PulsarUI is the native, declarative UI runtime of Pulsar OS. It brings the
SwiftUI programming model to every language: your app describes a view tree,
the runtime renders it with Forma's Liquid Glass widgets, and your process owns
the state.

It is **language-agnostic by design**. The runtime is a normal executable that
speaks newline-delimited JSON over stdin/stdout, so a Python, Rust, Go, C++,
Node, Ruby or shell app can drive the same native UI. A reference Python SDK is
included.

```python
from pulsarui import App, Button, Label, NavigationSplitView, Sidebar, SidebarItem, VStack

app = App("Hola", width=720, height=460)

def view():
    return NavigationSplitView(
        Sidebar([SidebarItem("Inicio", "home", "house")]),
        VStack([
            Label("Hola, Pulsar", font="largeTitle"),
            Button("Continuar", id="ok", role="prominent"),
        ], spacing=16, padding=(24, 28)),
    )

@app.on("ok")
def _ok(_value):
    app.close()

app.run(view)
```

## Liquid Glass (visionOS / macOS Tahoe)

PulsarUI includes native support for Apple-grade **Liquid Glass** translucent materials, specular refraction, and vibrancy. In accordance with Apple's Human Interface Guidelines:
- **Glass navigation & toolbars** (`LiquidGlassBar`): Floating capsules and pill bars with backdrop blur and dynamic light refraction.
- **Glass navigation buttons** (`BackButton`, `ForwardButton`, `NavButtons`): Liquid Glass back and forward navigation controls with chevron icons.
- **Glass sidebars** (`Sidebar`, `NavigationSplitView` with `glass=True`): Floating sidebars with refractive lens borders and translucent backdrop vibrancy matching the Liquid Glass system extension.
- **Glass cards** (`GlassCard`): Translucent depth containers for modals, HUDs, and panels (`material="glass"`).
- **Glass buttons** (`GlassButton`): Interactive controls with translucent specular highlight (`role="glass"`).
- **Glass frame modifier** (`glass=True` or `glass="clear"`): Applied to any container to enable real-time backdrop blur and refractive borders.

```python
from pulsarui import App, GlassCard, LiquidGlassBar, GlassButton, Label, VStack

app = App("Liquid Glass Demo", width=640, height=420)

def view():
    return VStack([
        # Floating Liquid Glass toolbar
        LiquidGlassBar([
            Label("Sayri Intelligence", font="headline"),
            GlassButton("Comenzar", id="start"),
        ]),
        # Glass card content layer
        GlassCard([
            Label("Material Translúcido", font="title"),
            Label("Efecto de refracción y vibrancia integrado con el compositor."),
        ], inset=20, radius=20),
    ], spacing=20, padding=24)

app.run(view)
```

## What it covers

PulsarUI implements the parts of SwiftUI that map to a desktop window and a
JSON protocol: layout containers, navigation, lists/grids, controls, menus,
shapes, progress, typography and the common frame/style modifiers. The client
owns state; after an event it re-renders a new tree. This is the same
"state drives the view" model as `@State` + `body`, without requiring Swift.

| SwiftUI | PulsarUI node | Notes |
| --- | --- | --- |
| `VStack` / `HStack` / `ZStack` | `vstack` / `hstack` / `zstack` | spacing, alignment, flex |
| `LazyVStack` / `LazyHStack` | `lazyvstack` / `lazyhstack` | same layout contract |
| `ScrollView` | `scroll` | vertical, horizontal, both |
| `Grid` / `LazyVGrid` | `grid` | fixed rows of equal columns |
| `List` | `list` | rows, separators, selection events |
| `Form` / `Group` / `Section` | `form` / `group` / `section` | grouped macOS style |
| `NavigationStack` | `navigationstack` | title + container (path is client state) |
| `NavigationLink` | `navigationlink` | emits `click` with its value |
| `NavigationSplitView` | `split` + `sidebar` | draggable, collapsible source list |
| `TabView` | `tabs` / `tabview` | segmented selector + selected content |
| `Button` | `button` | default, prominent, borderless, destructive, glass |
| `Toggle` | `toggle` | |
| `Checkbox` (macOS) | `checkbox` | or `toggle` with `style: "checkbox"` |
| `Slider` | `slider` | min/max/step |
| `Stepper` | `stepper` | min/max/step |
| `DisclosureGroup` | `disclosuregroup` | `expanded` comes from the client |
| `LabeledContent` | `labeledcontent` | |
| `TextField` / `SecureField` | `textfield` | `secure: true` |
| Search field | `searchfield` | |
| `Picker` | `picker` | segmented or `style: "menu"` |
| `Menu` | `menu` | items, separators, checkmarks, submenus |
| `ProgressView` | `progress` | determinate, bar or spinner |
| `Gauge` | `gauge` | label + progress |
| `Text` / `Label` | `label` / `text` | styles, weight, wrapping, SF icon |
| `Image` | `image` | file path or `systemName` |
| `Shape` | `shape` | rectangle, rounded, capsule, circle, gradients |
| `Spacer` / `Divider` | `spacer` / `divider` | |
| `.padding` / `.frame` | `padding`, `width`, `height`, `min*`, `max*`, `fill*` | |
| `.background` / `.cornerRadius` / `.opacity` / `.hidden` | `background`, `radius`, `opacity`, `hidden` | |

Stateful, client-side concepts (`@State`, `@Binding`, `@Environment`, animations,
gestures, scene lifecycle, document APIs, SwiftUI previews) stay in the app
language. PulsarUI deliberately does not embed a Swift interpreter.

See [PROTOCOL.md](PROTOCOL.md) for the full wire format and each node's fields.

## Build and install

```bash
cmake -S . -B build -DMAYONNAISE_BUILD_APPS=ON -DMAYONNAISE_USE_SYSTEM_DEPS=ON
cmake --build build --target pulsar-ui
sudo cmake --install build --component pulsar_ui
```

The package script `prepare-assets.sh <staging-dir>` does the same in a clean
staging tree and also installs the Python SDK, examples and this documentation.
