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
