# Concepts

## The widget tree is retained

A uikit window owns a **tree of widgets** (`uikit::Widget`). You build it once and keep it; there is no
"render function" that runs on every change. When something changes you call a setter (`label.node()->setText(...)`) and the
widget invalidates itself; the window re-measures and repaints in the next frame. An idle window costs nothing.

```
Window ── content ── VStack ── Label
                           └─ Button
```

## Handles, nodes and `Element`

Each widget has two classes:

| Class | Role |
|---|---|
| `LabelView`, `ButtonView`, `StackView`… (the **node**) | the real `Widget` subclass: state, layout, drawing, events. Held in a `std::shared_ptr`. |
| `Label`, `Button`, `VStack`… (the **handle**) | a thin value type returned by the constructor. It shares ownership of the node and offers the fluent builder API (`.font(...)`, `.onClick(...)`, `.padding(...)`). |

* Use **handles** in application code. `node()` (or `->`) gives the node when you need a node method that the
  handle does not forward: `label.node()->setText("…")`, `toolbar.node()->children()`.
* Handles are cheap to copy; capture them **by value** in callbacks (`[=]`, `[label]`). The node lives as long as
  any handle or the tree holds it.
* `uikit::Element` is the type containers accept as children. Every handle converts to it implicitly, so
  `VStack({Label("a"), Button("b")})` just works, and so does a `std::shared_ptr<Widget>`.
* Modifiers return the handle by reference, so a configured widget can be stored:
  `auto title = Label("Hello").font(TextStyle::Title1);` and used later: `title.node()->setText("Bye")`.

Do not capture the *window* or a handle in a callback that outlives it: windows are destroyed when closed and the
`Window&` returned by `createWindow()` is only valid until then.

## Threads

Everything runs on the **UI thread** that called `App::run()`. Widgets and `Window` are not thread-safe.
From other threads use `App::post(fn)` to run `fn` on the UI thread at the next loop iteration; `App::after(seconds, fn)`
schedules a call on the UI thread. Typical pattern for background work:

```cpp
std::thread([&app, label] {
    std::string result = doSlowThing();                   // worker thread
    app.post([label, result] { label.node()->setText(result); });   // back on the UI thread
}).detach();
```

(Keep the thread joinable and join it before the `App` is destroyed if the work can outlive the window.)

## State and callbacks

There is no binding layer: state is a variable and the callback sets the widget.

```cpp
int count = 0;                                   // captured by reference only if it outlives run()
auto label = Label("0").verbatim();
Button("+1").onClick([&count, label] { label.node()->setText(std::to_string(++count)); });
```

`.verbatim()` marks text that is *data* (numbers, file names, user text): it is never passed through translation.
Literal English strings you pass to `Label`, `Button`, `MenuItem`, `SidebarItem`… are translated automatically, see
[translating](translating.md).

## Lifecycle of a frame

1. Input events arrive (pointer, scroll, key, text) and go to the widget under the pointer or the focused widget.
2. Handlers change state and call setters, which mark widgets dirty (`invalidate()` redraw, `invalidateLayout()`
   re-measure).
3. If layout is dirty the tree is **measured** (`measure(available)` → wanted size) and **arranged**
   (`arrange(frame)`), see [layout](layout.md).
4. The tree is **painted** (`draw(Painter&)`): background modifier, the widget, children, then `drawOverlay`
   (focus rings).
5. Widgets with running animations ask for the next frame; otherwise rendering stops.

## Directory of the public headers

`<uikit/uikit.hpp>` includes everything below except the media and app-icon helpers.

| Header | Contents |
|---|---|
| `app.hpp`, `window.hpp` | `App`, `Window`, `WindowOptions`, `AppearanceMode`, `FileFilter` |
| `widget.hpp`, `layout.hpp` | `Widget`, `Element`, `WidgetHandle`, `Custom<W>`, `VStack`/`HStack`/`ZStack`/`Spacer`/`Divider` |
| `widgets/*.hpp` | the components, one header each |
| `theme.hpp`, `color.hpp`, `font.hpp` | `Theme`, `Color`, `Font`, `Material`, font registration |
| `painter.hpp`, `canvas.hpp` | 2D drawing and `Canvas` |
| `events.hpp`, `control.hpp` | event structs, `Key`, `Modifiers`, `ControlView` |
| `animation.hpp`, `scroll_physics.hpp` | `Animated<T>`, `Transition`, `ScrollPhysics` |
| `popup.hpp` | `PopupView` for menus and popovers |
| `glass.hpp`, `icon.hpp`, `settings.hpp`, `i18n.hpp` | glass mode, `Icon`, `Settings`, translation |
| `audio.hpp`, `video.hpp`, `media_player.hpp` | media (the last one needs `uikit::media`) |
| `app_icons.hpp`, `json.hpp` | application/themed icons, JSON reader |
