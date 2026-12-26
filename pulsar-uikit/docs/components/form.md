# `form`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/form-dark.png"><img alt="form in the UIKit Gallery" src="../images/components/form.png"></picture>

Header: `#include <uikit/widgets/form.hpp>`

## `FormCardView` (the node)

Rounded card that stacks rows with inset hairline separators (System Settings grouped style).

## `FormRow` (the builder you use in application code)

One labelled row: title (and optional subtitle) leading, control trailing.

```cpp
FormRow(std::string title, const Element& control, std::string subtitle = {})
explicit FormRow(const Element& content)
```

- `FormRow` — Full-width custom row content.

## `FormSection` (the builder you use in application code)

```cpp
FormSection(std::string title, std::initializer_list<FormRow> rows, std::string footer = {})
FormSection(std::initializer_list<FormRow> rows)
```


## `Form` (the builder you use in application code)

```cpp
Form(std::initializer_list<Element> sections);  // NOLINT(google-explicit-constructor)
```


## Example

![form example](../examples/screenshots/form.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/form.cpp`](../examples/form.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-form", "es.example.Form");
    auto& window = app.createWindow({.title = "Form", .width = 520, .height = 460});
    window.setContent(ScrollView(
        Form({FormSection("General",
                          {FormRow("Device name", TextField().text("My computer").width(180)),
                           FormRow("Language", Picker({"English", "Español", "Français"}, 0)),
                           FormRow("Notifications", Toggle("", true), "Show alerts on the lock screen")},
                          "These options apply to this device only."),
              FormSection("Sound",
                          {FormRow("Volume", Slider(0.6f).width(160)), FormRow("Mute", Checkbox("", false))})})
            .padding(24)));
    return app.run();
}
```
