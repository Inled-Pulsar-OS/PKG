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
