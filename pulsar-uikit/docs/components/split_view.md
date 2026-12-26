# `split_view`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/split_view-dark.png"><img alt="split_view in the UIKit Gallery" src="../images/components/split_view.png"></picture>

Header: `#include <uikit/widgets/split_view.hpp>`

## `SplitViewView` (the node)

Sidebar + detail layout. The sidebar floats on a translucent glass panel that runs under the traffic lights; the divider can be dragged and the sidebar collapsed (animated).

## `SplitView` (the node)

## Example

![split_view example](../examples/screenshots/split_view.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/split_view.cpp`](../examples/split_view.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-split", "es.example.Split");
    auto& window = app.createWindow({.title = "Split view", .width = 640, .height = 380});
    auto split = std::make_shared<SplitView>(Sidebar({SidebarItem("a", Icon::Folder, "Folder A"),
                                                      SidebarItem("b", Icon::Folder, "Folder B")})
                                                 .selection("a"),
                                             VStack({Label("Detail pane").font(TextStyle::Title2)}).padding(24));
    split->sidebarWidth(200).sidebarLimits(160, 320);
    // The sidebar button in the title bar collapses and restores the sidebar (animated).
    window.setToolbar(Toolbar({Button(Icon::Sidebar).style(ButtonStyle::Borderless).onClick([split] {
        split->toggleSidebar();
    })}));
    window.setContent(*split);
    return app.run();
}
```
