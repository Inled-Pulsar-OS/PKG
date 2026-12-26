# uikit documentation

uikit is the UI toolkit of Pulsar OS: a C++20 library (`libuikit`) that draws every Pulsar application with the
Liquid Glass look. Applications link the shared library; none of them carries its own copy. This documentation is
for people who want to **write apps with it**. Every code sample in these pages is a real program in
[`examples/`](examples/) that is compiled and run by [`examples/check.sh`](examples/check.sh).

> New here? Read [Getting started](getting-started.md), then [Concepts](concepts.md), then copy
> [`../templates/hello-app`](../templates/hello-app) and start changing it.

## Guides

| Page | What it covers |
|---|---|
| [Getting started](getting-started.md) | Install, build and run Hello World, the project layout, testing headless |
| [Concepts](concepts.md) | Retained widget tree, handles and `Element`, the UI thread, ownership rules |
| [Layout](layout.md) | Stacks, spacers, sizing, flex, the modifier API every widget has |
| [Windows and the App](windows.md) | `App`, `Window`, `WindowOptions`, dialogs, file pickers, settings, shortcuts |
| [Events and input](events.md) | Pointer, keyboard, scroll, text input, focus, cursors, drag and drop |
| [Theme, colours and fonts](theming.md) | `Theme`, light/dark, accent colour, type scale, custom fonts |
| [Animation](animation.md) | `Animated<T>`, transitions, curves |
| [Jelly](jelly.md) | Elastic controls: per-widget and global switches, intensity, reduce motion, writing your own |
| [Custom drawing and widgets](drawing.md) | `Canvas`, `Painter`, writing your own `Widget` |
| [Liquid Glass](liquid-glass.md) | Materials, the lens model, switching glass on and off |
| [Icons](icons.md) | Built-in Ionicons icons, application icons, themed icons |
| [Media](media.md) | `AudioOutput`, `VideoTexture`, `MediaPlayer` |
| [Translating your app](translating.md) | gettext catalogues, `i18n::tr`, plurals, how widgets translate by themselves |
| [App identity](app-identity.md) | App id, `.desktop` file and icon: how the dock recognises your app |
| [Packaging](packaging.md) | `uikit_app()`, a PKGBUILD and a Debian `control` for an app, SONAME rules |
| [Environment variables](environment.md) | `UIKIT_*` switches for debugging, screenshots, language |
| [Shared services](services.md) | JSON reader, application icons, media player, gettext translations |
| [Components](components/README.md) | Every widget: header, builder API, enums, a working example |
| [Other languages](bindings/README.md) | The stable C API and the Python and Rust bindings, ABI policy, coverage |

## Reference at a glance

* One include: `#include <uikit/uikit.hpp>` (media and the individual app-icon/JSON headers are separate, see
  [services](services.md)). Everything lives in `namespace uikit`.
* One link target: `uikit::uikit` (and `uikit::media` for `MediaPlayer`), found with `find_package(uikit REQUIRED)`.
* Coordinates are **points**, not pixels; the library scales for HiDPI.
* Widgets are built with value-like **handles** (`Label`, `Button`, `VStack`…) that share ownership of the node
  they create; handles are cheap to copy into callbacks.
* Everything runs on **one UI thread**. `App::post()` is the only call that is safe from other threads.

Run `uikit-gallery` (built with `-DUIKIT_BUILD_APPS=ON`) to see every component live: a page per component with an
interactive demo, its variants, a plain-language "when to use it" and the C++ snippet (copyable; each snippet is compiled
by the tests). Headless: `uikit-gallery --page button --screenshot button.png [--appearance dark] [--bare]`;
`tools/gallery-screenshots.sh` regenerates `docs/images/components/*.png` in a private Xvfb. The snippets live in
`applications/component_gallery/snippets/`.

## Licence

`libuikit` is derived from the Forma / Mayonnaise C++ UI toolkit and stays under **GPL-3.0** (see
[`../LICENSE.txt`](../LICENSE.txt) and [`../NOTICE`](../NOTICE)). Linking your application against it makes your
application subject to the GPL-3.0 (or a compatible licence). The built-in icons are [Ionicons](https://ionic.io/ionicons)
(MIT licence): keep the notice in `NOTICE` and `third_party/ionicons/LICENSE` when you redistribute. The licence of this documentation text is
**TBD by the maintainer**.
