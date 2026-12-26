# `progress_bar`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/progress_bar-dark.png"><img alt="progress_bar in the UIKit Gallery" src="../images/components/progress_bar.png"></picture>

Header: `#include <uikit/widgets/progress_bar.hpp>`

## `ProgressStyle`

| Value | Meaning |
|---|---|

## `ProgressBarView` (the node)

## `ProgressBar` (the builder you use in application code)

Determinate (`ProgressBar(0.4f)`) or indeterminate (`ProgressBar()`) progress.

```cpp
ProgressBar()
explicit ProgressBar(float value)
ProgressBar& style(ProgressStyle s)
void setValue(std::optional<float> v)
```


## Example

![progress_bar example](../examples/screenshots/progress_bar.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/progress_bar.cpp`](../examples/progress_bar.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-progress", "es.example.Progress");
    auto& window = app.createWindow({.title = "Progress", .width = 400, .height = 220});
    auto bar = ProgressBar(0.0f);
    window.setContent(VStack({Label("Downloading…"), bar, Label("Waiting").secondary(),
                              HStack({ProgressSpinner().frame(20, 20), Label("Indeterminate spinner")}).spacing(8),
                              ProgressBar()})  // no value: indeterminate bar
                          .spacing(12)
                          .padding(24));
    // Drive the bar from a timer on the UI thread (App::after is safe to call from anywhere).
    auto tick = std::make_shared<std::function<void(float)>>();
    *tick = [&app, bar, tick](float v) mutable {
        bar.setValue(v);
        if (v < 1.0f) app.after(0.1, [tick, v] { (*tick)(v + 0.05f); });
    };
    (*tick)(0.0f);
    return app.run();
}
```
