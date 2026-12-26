#include <uikit/uikit.hpp>
using namespace uikit;

// A source list: headers, icons, coloured tiles, badges. Selecting a row reports its id.
Element demo() {
    auto detail = Label("Select a place").verbatim().font(TextStyle::Title2);
    auto sidebar = Sidebar({SidebarItem::header("Favourites"),
                            SidebarItem("home", Icon::House, "Home").withTile(theme().colors.blue),
                            SidebarItem("docs", Icon::Document, "Documents").withTile(theme().colors.orange).withBadge("12"),
                            SidebarItem("photos", Icon::Photo, "Photos").withTile(theme().colors.pink),
                            SidebarItem::header("Tags"),
                            SidebarItem("red", "Important").withDot(theme().colors.red),
                            SidebarItem("green", "Done").withDot(theme().colors.green)})
                       .selection("home")
                       .onSelect([detail](const std::string& id) { detail.node()->setText("You chose " + id); });
    return HStack({sidebar.width(230).height(300), VStack({detail}).padding(20)}).spacing(0);
}
