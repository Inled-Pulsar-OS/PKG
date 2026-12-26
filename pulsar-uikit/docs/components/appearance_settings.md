# `appearance_settings`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/appearance_settings-dark.png"><img alt="appearance_settings in the UIKit Gallery" src="../images/components/appearance_settings.png"></picture>

Header: `#include <uikit/widgets/appearance_settings.hpp>`

## `AppearancePickerView` (the node)

Auto / Light / Dark choice drawn as three small window previews (System Settings style). Applies and saves the choice through the App immediately.

## `AccentPickerView` (the node)

Accent colour dots: the desktop's colour ("System") followed by the macOS palette, with the selected colour's name underneath.

## `AppearancePicker` (the builder you use in application code)

```cpp
explicit AppearancePicker(App& app)
```


## `AccentPicker` (the builder you use in application code)

```cpp
explicit AccentPicker(App& app)
```


## Example

![appearance_settings example](../examples/screenshots/appearance_settings.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/appearance_settings.cpp`](../examples/appearance_settings.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-appearance", "es.example.Appearance");
    auto& window = app.createWindow({.title = "Settings", .width = 520, .height = 360});
    // Ready-made "Appearance" section (Auto/Light/Dark + accent colour). Choices are applied and saved by App.
    window.setContent(ScrollView(Form({AppearanceSettings(app)}).padding(24)));
    return app.run();
}
```
