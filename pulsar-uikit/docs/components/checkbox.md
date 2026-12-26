# `checkbox`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/checkbox-dark.png"><img alt="checkbox in the UIKit Gallery" src="../images/components/checkbox.png"></picture>

Header: `#include <uikit/widgets/checkbox.hpp>`

## `CheckboxView` (the node)

## `Checkbox` (the builder you use in application code)

```cpp
explicit Checkbox(std::string label = {}, bool checked = false)
Checkbox& isOn(bool on)
Checkbox& onChange(std::function<void(bool)> fn)
void setOn(bool on)
[[nodiscard]] bool on() const
```


## Example

![checkbox example](../examples/screenshots/checkbox.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/checkbox.cpp`](../examples/checkbox.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-checkbox", "es.example.Checkbox");
    auto& window = app.createWindow({.title = "Checkbox", .width = 360, .height = 180});
    auto agree = Checkbox("I accept the terms");
    auto go = Button("Continue").style(ButtonStyle::Prominent).disabled();
    agree.onChange([go](bool on) mutable { go.setDisabled(!on); });
    window.setContent(VStack({agree, go}).spacing(12).padding(24));
    return app.run();
}
```
