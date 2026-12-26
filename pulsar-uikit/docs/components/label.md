# `label`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/label-dark.png"><img alt="label in the UIKit Gallery" src="../images/components/label.png"></picture>

Header: `#include <uikit/widgets/label.hpp>`

## `LabelColor`

Semantic text colours that follow the appearance.

| Value | Meaning |
|---|---|

## `LabelView` (the node)

## `Label` (the builder you use in application code)

Static text. Wraps to the available width unless `.lineLimit(1)`.

```cpp
explicit Label(std::string text = {})
Label& verbatim()
Label& font(TextStyle style)
Label& font(const Font& f)
Label& weight(FontWeight w)
Label& textAlign(TextAlign a)
Label& lineLimit(int lines)
Label& color(LabelColor role)
Label& secondary()
Label& tertiary()
void setText(std::string text)
[[nodiscard]] const std::string& text() const
```


## Example

![label example](../examples/screenshots/label.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/label.cpp`](../examples/label.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-label", "es.example.Label");
    auto& window = app.createWindow({.title = "Label", .width = 420, .height = 300});
    auto name = Label("alice@example.org").verbatim();  // user data: never translated
    window.setContent(VStack({Label("Large title").font(TextStyle::LargeTitle),
                              Label("Headline in bold").font(TextStyle::Headline),
                              Label("Body text that wraps to the width it is given, over as many lines as it needs.")
                                  .lineLimit(2),
                              Label("Secondary text").secondary(),
                              Label("Accent text").color(LabelColor::Accent),
                              Label("Centered, semibold").weight(FontWeight::Semibold).textAlign(TextAlign::Center).fillWidth(),
                              name})
                          .spacing(8)
                          .padding(24));
    return app.run();
}
```
