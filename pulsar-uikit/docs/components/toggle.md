# `toggle`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/toggle-dark.png"><img alt="toggle in the UIKit Gallery" src="../images/components/toggle.png"></picture>

Header: `#include <uikit/widgets/toggle.hpp>`

## `BooleanControlView` (the node)

Shared base for two-state controls with an optional text label (switch, checkbox).

## `ToggleView` (the node)

macOS switch with jelly knob: solid track, knob grows and stretches while held/dragged.

## `Toggle` (the builder you use in application code)

```cpp
explicit Toggle(std::string label = {}, bool on = false)
Toggle& isOn(bool on)
Toggle& onChange(std::function<void(bool)> fn)
void setOn(bool on)
[[nodiscard]] bool on() const
```


## Example

![toggle example](../examples/screenshots/toggle.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/toggle.cpp`](../examples/toggle.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-toggle", "es.example.Toggle");
    auto& window = app.createWindow({.title = "Toggle", .width = 360, .height = 160});
    auto status = Label("Wi-Fi is on").secondary();
    window.setContent(VStack({Toggle("Wi-Fi", true).onChange([status](bool on) {
                                  status.node()->setText(on ? "Wi-Fi is on" : "Wi-Fi is off");
                              }),
                              status})
                          .spacing(12)
                          .padding(24));
    return app.run();
}
```
