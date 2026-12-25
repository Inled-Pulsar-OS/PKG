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
