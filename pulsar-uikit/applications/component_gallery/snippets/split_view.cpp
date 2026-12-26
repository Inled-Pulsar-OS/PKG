#include <uikit/uikit.hpp>
using namespace uikit;

// Sidebar + detail. In a real window it is the window content (window.setContent(split)) and a toolbar button calls
// split.toggleSidebar(); here it lives in a card.
Element demo() {
    auto detail = Label("Detail pane").verbatim().font(TextStyle::Title2);
    auto split = std::make_shared<SplitView>(
        Sidebar({SidebarItem("a", Icon::Folder, "Folder A"), SidebarItem("b", Icon::Folder, "Folder B")})
            .selection("a")
            .onSelect([detail](const std::string& id) { detail.node()->setText("Folder " + id); }),
        VStack({detail}).padding(24));
    split->sidebarWidth(190).sidebarLimits(150, 260).height(260);
    return VStack({Button("Show or hide the sidebar").onClick([split] { split->toggleSidebar(); }), *split}).spacing(10);
}
