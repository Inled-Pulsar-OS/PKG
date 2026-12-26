# `popover`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/popover-dark.png"><img alt="popover in the UIKit Gallery" src="../images/components/popover.png"></picture>

Header: `#include <uikit/widgets/popover.hpp>`

## `PopoverView` (the node)

## `Popover` (the builder you use in application code)

A floating glass panel with arbitrary content, anchored to another widget. auto pop = uikit::Popover(uikit::VStack({...})); button.onClick([=]() mutable { pop.show(button); });

```cpp
explicit Popover(const Element& content)
void show(const Element& anchor, PopupEdge edge = PopupEdge::Below)
void dismiss()
[[nodiscard]] bool isShown() const
Popover& onDismiss(std::function<void()> fn)
```


## Example

![popover example](../examples/screenshots/popover.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/popover.cpp`](../examples/popover.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-popover", "es.example.Popover");
    auto& window = app.createWindow({.title = "Popover", .width = 360, .height = 240});
    auto pop = Popover(VStack({Label("Brightness").font(TextStyle::Headline), Slider(0.7f),
                               Toggle("Night shift", true)})
                           .spacing(10)
                           .padding(16)
                           .width(240));
    auto button = Button(Icon::Sun, "Display");
    button.onClick([pop, button]() mutable { pop.show(button); });  // anchored below the button
    window.setContent(VStack({button}).padding(24));
    return app.run();
}
```
