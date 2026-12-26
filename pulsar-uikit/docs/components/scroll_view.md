# `scroll_view`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/scroll_view-dark.png"><img alt="scroll_view in the UIKit Gallery" src="../images/components/scroll_view.png"></picture>

Header: `#include <uikit/widgets/scroll_view.hpp>`

## `ScrollAxes`

| Value | Meaning |
|---|---|

## `ScrollViewView` (the node)

Clips a single child and scrolls it. Wheel notches glide, touchpads track 1:1 with rubber-band overscroll and momentum, and overlay scrollbars fade out when idle.

## `ScrollView` (the node)

## Example

![scroll_view example](../examples/screenshots/scroll_view.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/scroll_view.cpp`](../examples/scroll_view.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-scroll", "es.example.Scroll");
    auto& window = app.createWindow({.title = "Scroll view", .width = 360, .height = 320});
    std::vector<Element> rows;
    for (int i = 1; i <= 40; ++i)
        rows.push_back(HStack({Label("Row " + std::to_string(i)).verbatim(), Spacer(), Label("…").tertiary()})
                           .padding(8, 12));
    // The child is measured at its natural height and the view scrolls it (touchpad momentum, rubber band).
    window.setContent(ScrollView(VStack(rows).spacing(0)).scrollEdge(ScrollEdgeStyle::Soft, 32));
    return app.run();
}
```
