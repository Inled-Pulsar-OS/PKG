# Custom drawing and widgets

Programs: [`examples/canvas.cpp`](examples/canvas.cpp), [`examples/custom_widget.cpp`](examples/custom_widget.cpp),
[`examples/animation.cpp`](examples/animation.cpp).

## `Canvas`: draw without subclassing

```cpp
auto c = Canvas([](Painter& p, const Rect& r) {
             p.fillRoundedRect(r, 12, theme().colors.contentBackground);
             p.drawText("Hello", r, theme().font(TextStyle::Title2), theme().colors.label, TextAlign::Center);
         })
             .height(160)
             .fillWidth()
             .onClick([](Point p) { /* position relative to the canvas */ });
c.redraw();     // after changing state captured by the draw function
```

The callback receives the `Painter` and the canvas' content rect in **window points**. A Canvas expands to fill the
available space unless you give it a size. `onClick`, `onDrag`, `onHover` get positions relative to the canvas.
Capture state by `shared_ptr` or by reference to something that outlives the window.

## `Painter`

All drawing goes through `Painter` (`<uikit/painter.hpp>`), valid only during a draw call. Coordinates are points;
`snap(v)` rounds to the device pixel grid (crisp 1-pixel lines), `scale()` is the UI scale.

| Group | Calls |
|---|---|
| Shapes | `fillRect`, `fillRoundedRect(r, radii, color [, border, width])`, `strokeRoundedRect`, `fillCircle`, `strokeCircle`, `drawLine`, `fillTriangle`, `drawArc(center, radius, start, sweep, color, width)` |
| Gradients | `fillLinearGradient`, `fillVerticalGradient(r, radii, top, bottom)` |
| Shadows | `drawShadow(r, radius, color, blur, offset, spread, exterior)` |
| Glass | `drawMaterial(r, radii, Material)` or with a custom `MaterialStyle` (see [Liquid Glass](liquid-glass.md)) |
| Images | `drawImage(r, ImageData, radii, opacity, source)`, `drawVideo(r, VideoTexture)` |
| Icons | `drawIcon(Icon, r, color)` (SF Symbols, tinted) |
| Text | `drawText(text, baseline, font, color)` one line at a baseline; `drawText(text, rect, font, color, TextAlign)` vertically centred in `rect`; `measureText(text, font)` |
| State | `pushClip(rect, radius)` / `popClip()`, `pushOpacity` / `popOpacity` |
| Focus | `drawFocusRing(r, radii, progress)` |

`CornerRadii` converts from a single number (all corners) or four values; use `r.height / 2` for a capsule.
Draw text with `theme().font(TextStyle::X)` and colours from `theme().colors`. Text is **one line** per call: wrap
with a `Label`, or break lines yourself with `measureText`.

## Writing a widget

Subclass `Widget` (a *node*) and wrap it with `Custom<W>` to get the modifier API:

```cpp
class RatingView : public Widget {
public:
    Size measureContent(Size available) override { return {140, 28}; }   // wanted size, without padding
    void draw(Painter& p) override { /* draw inside contentRect() */ }
    bool acceptsFocus() const override { return true; }
    bool onPointerDown(const PointerEvent& e) override { /* … */ return true; }
};
auto rating = Custom<RatingView>().frame(140, 28);        // forwards constructor arguments to RatingView
rating->someSetter(…);                                      // operator-> reaches the node
```

Things you can override (all in `<uikit/widget.hpp>`):

| Group | Virtuals |
|---|---|
| Layout | `measureContent(available)`, `arrangeContent(content)` (place children), `expandsContent(axis)` |
| Paint | `draw(painter)`, `drawOverlay(painter)` (after children: focus rings), `hitTest(point)` |
| Pointer | `onPointerDown/Move/Up/Enter/Leave`, `onScroll`, `onMagnify` |
| Keyboard | `onKeyDown`, `onTextInput`, `onTextEditing`; `acceptsFocus()`, `focusOnClick()` |
| State | `onFocusChanged`, `onHoverChanged`, `onPressedChanged`, `onEnabledChanged`, `onThemeChanged` |

Useful members: `contentRect()` (frame minus padding), `frame()`, `isHovered()`, `isPressed()`, `isFocused()`,
`isEnabled()`, `invalidate()` (redraw), `invalidateLayout()` (re-measure), `host()` (window services: clipboard,
cursor, overlays, redraw scheduling), `children()`, `addChild()`, `paintChildren(painter)`.

Rules:

* Change visible state, then call `invalidate()`; change size-affecting state, then `invalidateLayout()`.
* Subclass `ControlView` (`<uikit/control.hpp>`) for focusable controls: it gives you animated `hoverAmount()`,
  `pressAmount()`, `focusAmount()` and draws the keyboard focus ring (override `focusRingShape` to change it).
* Read colours and metrics from `theme()` in `draw`, so light/dark and accent work.
* Animate with `Animated<T>` and `sample()` ([animation](animation.md)).
* Scrolling widgets can reuse `ScrollPhysics` (`<uikit/scroll_physics.hpp>`): feed events to `handle()`, call
  `step(now)` each frame while `isAnimating()`, lay content out at `offset()`.
* Popups (menus, popovers) derive from `PopupView` (`<uikit/popup.hpp>`): `showFrom(anchor, PopupEdge)`, `dismiss()`.

## A custom container

Override `measureContent` (size you want, given the space offered) and `arrangeContent` (place each child with
`child->arrange(rect)`). A complete wrapping "tag cloud" is in [`examples/flow_layout.cpp`](examples/flow_layout.cpp):

```cpp
class FlowView : public Widget {                      // wraps children into rows
public:
    Size measureContent(Size available) override;     // lay the children out virtually, return the total size
    void arrangeContent(const Rect& r) override;      // call c->arrange({x, y, w, h}) for each child
    bool expandsContent(Axis axis) const override { return axis == Axis::Horizontal; }
};
auto flow = Custom<FlowView>();
flow->addChild(Label("swift").verbatim().node());     // children are widget nodes
```
