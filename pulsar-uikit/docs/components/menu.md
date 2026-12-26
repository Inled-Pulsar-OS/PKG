# `menu`

<picture><source media="(prefers-color-scheme: dark)" srcset="../images/components/menu-dark.png"><img alt="menu in the UIKit Gallery" src="../images/components/menu.png"></picture>

Header: `#include <uikit/widgets/menu.hpp>`

## `MenuItem` (the builder you use in application code)

```cpp
std::function<void()> action
std::string detail;    ///< second text column after the title ("推荐"), unlike the shortcut it isn't pushed right
MenuItem() = default
MenuItem(std::string t, std::function<void()> a = {})
static MenuItem separator()
MenuItem& withIcon(Icon i)
MenuItem& withDot(Color d)
MenuItem& withShortcut(std::string s)
shortcut = std::move(s)
MenuItem& withDetail(std::string d)
detail = std::move(d)
MenuItem& withImage(std::shared_ptr<ImageData> i)
image = std::move(i)
MenuItem& withSubmenu(std::vector<MenuItem> items)
subitems = std::move(items)
[[nodiscard]] bool hasSubmenu() const
MenuItem& disabled(bool d = true)
MenuItem& asDestructive()
MenuItem& setChecked(bool c = true)
```

- `withImage` — A themed icon image shown before the title (an application's icon, as macOS does in "Open With").

## `MenuView` (the node)

The floating menu panel itself.

## `MenuButtonView` (the node)

Pull-down menu button: a button with a chevron that opens a list of actions.

## `PickerView` (the node)

Pop-up button: shows the current choice and a checkmarked menu of alternatives.

## `Menu` (the builder you use in application code)

```cpp
Menu(std::string title, std::vector<MenuItem> items)
Menu& borderless(bool b = true)
Menu& icon(Icon i)
Menu& chevron(bool show)
void setItems(std::vector<MenuItem> items)
```


## `Picker` (the builder you use in application code)

```cpp
explicit Picker(std::vector<std::string> options, int selected = 0)
Picker& onChange(std::function<void(int)> fn)
Picker& selected(int index)
[[nodiscard]] int selectedIndex() const
```


## Example

![menu example](../examples/screenshots/menu.png)

Complete program, built and screenshotted by `docs/examples/check.sh`: [`examples/menu.cpp`](../examples/menu.cpp)

```cpp
#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-menu", "es.example.Menu");
    auto& window = app.createWindow({.title = "Menu and Picker", .width = 460, .height = 220});
    auto status = Label("Choose something").secondary();
    auto say = [status](std::string s) { status.node()->setText(std::move(s)); };

    // A pull-down menu button. Items may carry icons, shortcuts (display only), checkmarks and submenus.
    auto file = Menu("File", {MenuItem("New", [=] { say("New"); }).withIcon(Icon::Plus).withShortcut("Ctrl+N"),
                              MenuItem("Open…", [=] { say("Open"); }).withShortcut("Ctrl+O"),
                              MenuItem("Recent").withSubmenu({MenuItem("notes.txt", [=] { say("notes.txt"); }),
                                                               MenuItem("todo.md", [=] { say("todo.md"); })}),
                              MenuItem::separator(),
                              MenuItem("Auto-save", [=] { say("Auto-save"); }).setChecked(),
                              MenuItem("Delete", [=] { say("Delete"); }).asDestructive().withIcon(Icon::Trash)});

    // A pop-up button: shows the current option and a checkmarked list.
    auto size = Picker({"Small", "Medium", "Large"}, 1).onChange([=](int i) { say("Size #" + std::to_string(i)); });

    window.setContent(VStack({HStack({file, size}).spacing(10), status}).spacing(16).padding(24));
    return app.run();
}
```
