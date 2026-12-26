#include <uikit/uikit.hpp>
using namespace uikit;

// Items may have icons, shortcuts (display only), checkmarks, submenus and a destructive style.
Element demo() {
    auto status = Label("Choose something").secondary();
    auto say = [status](std::string s) { status.node()->setText(std::move(s)); };
    auto file = Menu("File", {MenuItem("New", [=] { say("New"); }).withIcon(Icon::Plus).withShortcut("Ctrl+N"),
                              MenuItem("Open…", [=] { say("Open"); }).withShortcut("Ctrl+O"),
                              MenuItem("Recent").withSubmenu({MenuItem("notes.txt", [=] { say("notes.txt"); }),
                                                               MenuItem("todo.md", [=] { say("todo.md"); })}),
                              MenuItem::separator(),
                              MenuItem("Auto-save", [=] { say("Auto-save"); }).setChecked(),
                              MenuItem("Delete", [=] { say("Delete"); }).asDestructive().withIcon(Icon::Trash)});
    return VStack({file, status}).spacing(12);
}
