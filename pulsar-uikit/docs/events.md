# Events and input

## Who receives what

* **Pointer events** go to the deepest widget under the pointer (`Widget::hitTest`). A widget that returns `true`
  from `onPointerDown` keeps the pointer until the button is released (`onPointerMove` and `onPointerUp` are
  delivered to it even outside its frame).
* **Scroll** (`onScroll`) goes to the widget under the pointer and bubbles up while handlers return `false`
  (scroll chaining).
* **Keyboard** events go to the focused widget; if no widget handles the key, `Window::onKey` gets it
  (app-wide shortcuts). Return `true` to consume.
* **Text input** (`onTextInput`, `onTextEditing` for input-method composition) goes to the focused widget that
  announced text input (a `TextField`).

## Event structs (`<uikit/events.hpp>`)

| Struct | Fields |
|---|---|
| `PointerEvent` | `position` (window points), `button` (`MouseButton::Left/Middle/Right`), `clickCount` (2 = double click), `modifiers` |
| `ScrollEvent` | `position`, `delta` (points; positive y scrolls towards the end), `precise` (touchpad) , `modifiers`, `phase`, `reportsEnd` |
| `MagnifyEvent` | `position`, `scale` (change since the last event, >1 zooms in) |
| `KeyEvent` | `key` (`Key::A…Z`, `Num0…9`, `F1…F12`, arrows, `Enter`, `Escape`, …), `modifiers`, `repeat`; helpers `shift()`, `primary()`, `alt()` |
| `TextInputEvent` | `text` (UTF-8) |

`Modifiers` is a bit set (`Shift`, `Ctrl`, `Alt`, `Super`); combine with `|` and test with `hasModifier(set, m)`.
`KeyEvent::primary()` is true for the main shortcut modifier: **Ctrl** on Linux. (With Pulsar OS's macOS-style key
remap the desktop swaps Super and Ctrl before the app sees the keys, so `primary()` is the physical Cmd key there.)

## Shortcuts

```cpp
window.onKey([&](const KeyEvent& e) {
    if (e.primary() && e.key == Key::N) { newDocument(); return true; }
    if (e.key == Key::Escape)           { window.close(); return true; }
    return false;                        // not ours: let the default handling continue
});
```

Menus show shortcuts as text only (`MenuItem::withShortcut("Ctrl+N")`): you handle the key yourself, as above.

## Focus

Controls (`ControlView` subclasses: button, toggle, slider, text field, segmented control, picker…) accept keyboard
focus. Tab moves between them; the focus ring is drawn only for keyboard focus, as on macOS. Text fields take focus
on click. `Widget::isFocused()` and `host()->setFocus(widget, visible)` query and change it; `isEnabled()` is false
for disabled widgets and their descendants, which then ignore all input.

## Cursors

`Widget::setCursor(CursorShape::PointingHand)` sets the cursor shown over a widget (it inherits from the parent);
controls pick sensible ones themselves. Shapes: `Arrow, IBeam, PointingHand, ResizeHorizontal, ResizeVertical,
NotAllowed, Crosshair, Move, ResizeNWSE, ResizeNESW`.

## Drag and drop

* Drop **files into** your window: `window.onFilesDropped([](const std::vector<std::string>& paths) {...})`, or
  `onFilesDroppedAt(fn(paths, Point))` when the target depends on the drop position. The window draws the drop
  highlight itself.
* Drag **files out of** your window to other apps (Wayland): from `onPointerMove`, while the button is held, call
  `host()->startFileDrag(paths)`; it returns `false` where the platform cannot do it. Finder uses this.
* Reordering rows inside a `Sidebar`: `SidebarView::setOnMoveItem`.

## Handling events in a custom widget

Override the virtuals you need (`onPointerDown/Move/Up`, `onKeyDown`, `onScroll`, `onTextInput`,
`onHoverChanged`, `onFocusChanged`, `onThemeChanged`…). Return `true` from a handler to say "handled". A widget
that handles clicks should return `true` from `isInteractive()` (so title-bar drag regions do not swallow them); one
that wants keyboard focus returns `true` from `acceptsFocus()`.
Details and an example are in [custom widgets](drawing.md).

## Canvas callbacks

For one-off interaction you do not need a subclass: `Canvas(...).onClick(fn(Point))`, `.onDrag(fn(Point))`,
`.onHover(fn(Point))` give positions relative to the canvas.

```cpp
auto pad = Canvas(draw).onDrag([](Point p) { /* p.x, p.y inside the canvas */ });
```
