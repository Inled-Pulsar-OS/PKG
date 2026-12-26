# `sidebar`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/sidebar-dark.png"><img alt="sidebar in the UIKit Gallery" src="../images/components/sidebar.png"></picture>

Header: `#include <uikit/widgets/sidebar.hpp>`

## `SidebarItem` (the builder you use in application code)

```cpp
SidebarItem(std::string id_, Icon icon_, std::string title_)
SidebarItem(std::string id_, std::string title_)
static SidebarItem header(std::string title)
SidebarItem s({}, std::move(title))
SidebarItem& withTile(Color c)
SidebarItem& withDot(Color c)
SidebarItem& withBadge(std::string b)
badge = std::move(b)
```


## `SidebarSelectionStyle`

| Value | Meaning |
|---|---|

## `SidebarView` (the node)

## `Sidebar` (the builder you use in application code)

Source list for the leading column of a SplitView.

```cpp
Sidebar(std::initializer_list<SidebarItem> items)  // NOLINT(google-explicit-constructor)
explicit Sidebar(std::vector<SidebarItem> items)
Sidebar& selection(const std::string& id)
Sidebar& onSelect(std::function<void(const std::string&)> fn)
Sidebar& onContextMenu(std::function<void(const std::string&, Point)> fn)
Sidebar& selectionStyle(SidebarSelectionStyle s)
Sidebar& rowHeight(float points)
Sidebar& header(const Element& e)
Sidebar& scrollingHeader(const Element& e)
void select(const std::string& id)
void setItems(std::vector<SidebarItem> items)
[[nodiscard]] const std::string& selected() const
```


## Example

![sidebar example](../examples/screenshots/sidebar.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/sidebar.cpp`](../examples/sidebar.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-sidebar", "es.example.Sidebar");
    auto& window = app.createWindow({.title = "Sidebar", .width = 640, .height = 400});
    auto detail = Label("Select an item").font(TextStyle::Title2).verbatim();
    const auto& c = theme().colors;
    auto sidebar =
        Sidebar({SidebarItem::header("Library"),
                 SidebarItem("music", Icon::MusicNote, "Music").withTile(c.red),
                 SidebarItem("photos", Icon::Photo, "Photos").withTile(c.orange).withBadge("12"),
                 SidebarItem::header("Tags"),
                 SidebarItem("work", "Work").withDot(c.blue),
                 SidebarItem("home", "Home").withDot(c.green)})
            .selection("music")
            .onSelect([detail](const std::string& id) { detail.node()->setText("Selected: " + id); });
    window.setContent(SplitView(sidebar, VStack({detail}).padding(24)));
    return app.run();
}
```
