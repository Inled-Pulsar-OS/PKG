# `segmented_control`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/segmented_control-dark.png"><img alt="segmented_control in the UIKit Gallery" src="../images/components/segmented_control.png"></picture>

Header: `#include <uikit/widgets/segmented_control.hpp>`

## `Segment` (the builder you use in application code)

```cpp
Segment(std::string t)
Segment(const char* t)
Segment(Icon i)
```


## `SegmentedControlView` (the node)

## `SegmentedControl` (the builder you use in application code)

```cpp
SegmentedControl(std::initializer_list<Segment> segments, int selected = 0)  // NOLINT
SegmentedControl& onChange(std::function<void(int)> fn)
SegmentedControl& selected(int i)
[[nodiscard]] int selectedIndex() const
```


## Example

![segmented_control example](../examples/screenshots/segmented_control.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/segmented_control.cpp`](../examples/segmented_control.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-segmented", "es.example.Segmented");
    auto& window = app.createWindow({.title = "Segmented control", .width = 420, .height = 180});
    auto page = Label("Page: Day").verbatim();
    const char* names[] = {"Day", "Week", "Month"};
    window.setContent(VStack({SegmentedControl({"Day", "Week", "Month"}, 0).onChange([=](int i) {
                                  page.node()->setText(std::string("Page: ") + names[i]);
                              }),
                              SegmentedControl({Icon::List, Icon::Grid}, 1),  // icon segments
                              page})
                          .spacing(12)
                          .padding(24));
    return app.run();
}
```
