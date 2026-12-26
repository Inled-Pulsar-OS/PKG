# `toolbar`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/toolbar-dark.png"><img alt="toolbar in the UIKit Gallery" src="../images/components/toolbar.png"></picture>

Header: `#include <uikit/widgets/toolbar.hpp>`

## `ToolbarView` (the node)

Row of toolbar items living in the window's unified title bar. Empty space stays draggable.

## `ToolbarGroupView` (the node)

Items grouped on one Liquid Glass capsule (macOS 26 toolbar style).

## `NavPillView` (the node)

Back / forward navigation capsule (Pulsar toolbar): one 72 x 36pt (2:1) Liquid Glass pill, two halves, a hairline divider and bold chevrons. Used by Settings, Files and any other app with history, so the control is identical everywhere.

## `NavPill` (the builder you use in application code)

```cpp
explicit NavPill(bool showForward = true)
m_node->setForwardVisible(showForward)
NavPill& onBack(std::function<void()> fn)
NavPill& onForward(std::function<void()> fn)
NavPill& forwardVisible(bool visible)
void setBackEnabled(bool enabled)
void setForwardEnabled(bool enabled)
[[nodiscard]] bool backEnabled() const
[[nodiscard]] bool forwardEnabled() const
```


## `Toolbar` (the builder you use in application code)

```cpp
Toolbar(std::initializer_list<Element> items = {})  // NOLINT(google-explicit-constructor)
addAll(items)
Toolbar& spacing(float s)
Toolbar& overflow(bool enabled = true)
```

- `overflow` — Move trailing actions into a menu when space runs out; custom inputs stay in the toolbar.

## `ToolbarGroup` (the builder you use in application code)

```cpp
ToolbarGroup(std::initializer_list<Element> items = {})  // NOLINT(google-explicit-constructor)
addAll(items)
```


## Example

![toolbar example](../examples/screenshots/toolbar.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/toolbar.cpp`](../examples/toolbar.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-toolbar", "es.example.Toolbar");
    auto& window = app.createWindow({.title = "Toolbar", .width = 560, .height = 300});
    window.setTitleVisible(false);  // the toolbar shows its own title
    auto status = Label("Use the toolbar").secondary();
    auto act = [status](const char* s) { status.node()->setText(s); };
    window.setToolbar(
        Toolbar({Label("Documents").font(TextStyle::Headline), Spacer(),
                 ToolbarGroup({Button(Icon::Import, "Import").style(ButtonStyle::Borderless).onClick([=] { act("Import"); }),
                               Button(Icon::Share, "Share").style(ButtonStyle::Borderless).onClick([=] { act("Share"); })}),
                 SegmentedControl({"List", "Grid"}), SearchField("Search").width(160)}));
    window.setContent(VStack({status}).padding(24));
    return app.run();
}
```
