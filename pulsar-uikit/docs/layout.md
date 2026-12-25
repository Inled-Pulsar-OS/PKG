# Layout

Layout is a two-pass, top-down/bottom-up system, like most retained toolkits:

1. **Measure**: the parent offers `available` space (`kInfinity` = unconstrained) and the child answers with the
   size it wants (`Widget::measure`). The answer includes the widget's padding and respects `frame`/`min`/`max`
   modifiers.
2. **Arrange**: the parent gives each child its final `Rect` in window points (`Widget::arrange`).

All sizes are in **points**. `Size`, `Rect`, `Point`, `Insets` and `CornerRadii` are in `<uikit/geometry.hpp>`.

## Stacks

| Container | Axis | Default alignment |
|---|---|---|
| `VStack({...})` | vertical | top-leading |
| `HStack({...})` | horizontal | children centred vertically |
| `ZStack({...})` | overlay, each child aligned inside the bounds | centre |

```cpp
VStack({Label("Title"), Label("Subtitle").secondary(), Button("OK")})
    .spacing(12)                       // gap between children (default 8)
    .align(Alignment::Center)          // cross-axis alignment, and where the group sits if there is spare room
    .padding(24);                      // space inside the stack
```

`.add(child)`, `.remove(child)` and `.clear()` change the children after construction (call them on the handle).
All the constructors also accept a `std::vector<Element>`, which is how you build lists:

```cpp
std::vector<Element> rows;
for (auto& name : names) rows.push_back(Label(name).verbatim());
auto list = VStack(rows).spacing(4);
```

`Alignment` has nine constants (`TopLeading`, `Top`, `TopTrailing`, `Leading`, `Center`, `Trailing`,
`BottomLeading`, `Bottom`, `BottomTrailing`). In a stack only the component across the axis places each child;
the other one places the whole group when there is free space.

### Free space and `flex`

Some widgets **expand**: they take free space along an axis (`Spacer`, `Slider` and `TextField` horizontally,
`ScrollView` and `SplitView` in both, a `Canvas`). A normal widget does not expand, but you can ask it to:

```cpp
Label("grows").fillWidth()           // maxWidth(kInfinity)
Button("fixed").width(120)           // exact width
HStack({a.flex(1), b.flex(2)})       // free space shared 1:2 among expanding siblings (default flex is 1)
```

`Spacer(minLength = 0)` is flexible empty space along the enclosing stack's axis. `Divider()` is a hairline,
horizontal in a `VStack` and vertical in an `HStack`.

## The modifier API

Every handle (`Label`, `Button`, `VStack`, `Canvas`, …) has the same fluent modifiers, defined once in
`WidgetHandle` (`<uikit/widget.hpp>`). They return the handle, so they chain; they run on the node immediately.

| Modifier | Effect |
|---|---|
| `padding(Insets)` / `padding(vertical, horizontal)` | space inside the widget; `Insets(all)`, `Insets(v, h)` or `Insets(top, leading, bottom, trailing)` |
| `frame(w, h)`, `width(w)`, `height(h)` | fixed size |
| `minWidth(w)`, `minHeight(h)`, `maxWidth(w)`, `maxHeight(h)` | size limits |
| `fillWidth()`, `fillHeight()` | grow to the available space (`maxWidth(kInfinity)`) |
| `flex(f)` | share of the free space among expanding siblings |
| `foreground(Color)` | foreground colour, inherited by descendants |
| `background(Color)` / `background(Material)` | solid or glass background behind the widget |
| `cornerRadius(CornerRadii)` | rounds the background (a number converts to all four corners) |
| `disabled(bool = true)`, `hidden(bool = true)` | disable (dimmed, ignores input) or hide (takes no space) |
| `opacity(float)` | 0..1 |
| `tooltip(text)` | shown after hovering |

After construction use the handle's `setDisabled(bool)` and `setHidden(bool)` to toggle; the other properties are
changed through `node()` (for example `node()->setFixedWidth(…)`, which takes a `std::optional<float>`).

A widget's own `padding` is part of its size; the background is drawn behind the padded area:

```cpp
Label("Pill").padding(6, 14).background(theme().colors.accent).foreground(theme().colors.onAccent).cornerRadius(12)
```

Take colours from `theme().colors` instead of hard-coding them, so your app follows light/dark mode, the accent
colour and high-contrast variants; see [theming](theming.md).

## Scrolling and sizing

* A `ScrollView(content)` measures its child at the child's natural height (width is the view's) and scrolls it.
  Put a `VStack` of rows inside. Give the `ScrollView` a size via its parent (it expands) or `.height(180)`.
* Text wraps to the width it is offered; limit it with `.lineLimit(n)`. In a stack a wrapping `Label` needs a
  bounded width: give the stack (or the label) `fillWidth()` or a `.width()`.
* A `Window` has a minimum size (`WindowOptions::minWidth/minHeight`); content is arranged to fill the window.

## Title bar and full-size content

The unified title bar is part of the window's chrome: `window.setToolbar(Toolbar({...}))` puts items in it.
A `SplitView` makes content extend under the title bar (`extendsIntoTitleBar()`), and the sidebar glass runs under
the traffic lights. For custom root widgets, override `extendsIntoTitleBar()` and inset your content by
`host()->titleBarHeight()`; see [custom widgets](drawing.md).

## Writing your own container

Override `measureContent(Size available)` to return the size you want and `arrangeContent(const Rect& content)` to
call `child->arrange(rect)` on each child (`children()` lists them). The base class already applies padding and the
`frame`/`min`/`max` modifiers around your methods. `StackView` in `<uikit/layout.hpp>` is the reference
implementation; [custom widgets](drawing.md) has a short example.
