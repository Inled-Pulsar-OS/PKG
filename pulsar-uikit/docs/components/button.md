# `button`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/button-dark.png"><img alt="button in the UIKit Gallery" src="../images/components/button.png"></picture>

Header: `#include <uikit/widgets/button.hpp>`

## `ButtonStyle`

| Value | Meaning |
|---|---|
| `Default` | white/gray push button |
| `Prominent` | accent-filled (default action) |
| `Borderless` | no bezel until hovered (toolbars, inline actions) |
| `Destructive` | red-filled |
| `Glass` | Liquid Glass capsule (floating controls over content) |

## `ButtonView` (the node)

## `Button` (the builder you use in application code)

```cpp
explicit Button(std::string title = {})
Button(Icon icon, std::string title = {})
Button& style(ButtonStyle s)
Button& icon(Icon i)
Button& controlSize(ControlSize s)
Button& onClick(std::function<void()> fn)
void setTitle(std::string title)
```


## Example

![button example](../examples/screenshots/button.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/button.cpp`](../examples/button.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-button", "es.example.Button");
    auto& window = app.createWindow({.title = "Button", .width = 520, .height = 220});
    auto status = Label("Nothing clicked yet").secondary();
    auto say = [status](const char* what) { status.node()->setText(what); };
    window.setContent(
        VStack({HStack({Button("Default").onClick([=] { say("Default"); }),
                        Button("Prominent").style(ButtonStyle::Prominent).onClick([=] { say("Prominent"); }),
                        Button("Destructive").style(ButtonStyle::Destructive).onClick([=] { say("Destructive"); }),
                        Button("Borderless").style(ButtonStyle::Borderless).onClick([=] { say("Borderless"); }),
                        Button("Glass").style(ButtonStyle::Glass).onClick([=] { say("Glass"); })})
                    .spacing(8),
                HStack({Button(Icon::Plus, "With icon").onClick([=] { say("Icon"); }),
                        Button(Icon::Gear).style(ButtonStyle::Borderless).tooltip("Icon only"),
                        Button("Disabled").disabled(),
                        Button("Small").controlSize(ControlSize::Small),
                        Button("Large").controlSize(ControlSize::Large)})
                    .spacing(8),
                status})
            .spacing(16)
            .padding(24));
    return app.run();
}
```
