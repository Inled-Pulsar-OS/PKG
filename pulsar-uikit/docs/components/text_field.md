# `text_field`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/text_field-dark.png"><img alt="text_field in the UIKit Gallery" src="../images/components/text_field.png"></picture>

Header: `#include <uikit/widgets/text_field.hpp>`

## `TextFieldStyle`

| Value | Meaning |
|---|---|
| `Rounded` | standard bordered field |
| `Search` | capsule with magnifier and clear button |
| `Plain` | no bezel (inline editing) |

## `TextFieldView` (the node)

## `TextField` (the builder you use in application code)

```cpp
explicit TextField(std::string placeholder = {})
TextField& text(std::string t)
TextField& style(TextFieldStyle s)
TextField& secure(bool s = true)
TextField& selectBaseNameOnly(bool s = true)
TextField& onChange(std::function<void(const std::string&)> fn)
TextField& onSubmit(std::function<void(const std::string&)> fn)
void setText(std::string t)
[[nodiscard]] const std::string& value() const
```


## Example

![text_field example](../examples/screenshots/text_field.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/text_field.cpp`](../examples/text_field.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-text-field", "es.example.TextField");
    auto& window = app.createWindow({.title = "Text field", .width = 420, .height = 260});
    auto echo = Label("Type something and press Return").secondary().verbatim();
    window.setContent(
        VStack({SearchField("Search"),
                TextField("Name").onChange([echo](const std::string& t) { echo.node()->setText("You typed: " + t); }),
                TextField("Password").secure(),
                TextField("Press Return to submit").onSubmit([echo](const std::string& t) {
                    echo.node()->setText("Submitted: " + t);
                }),
                echo})
            .spacing(10)
            .padding(24));
    return app.run();
}
```
