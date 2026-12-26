#include <uikit/uikit.hpp>
using namespace uikit;

// Files dropped on the window arrive in onFilesDropped; sidebar rows can be dragged to reorder.
Element demo(Window& window) {
    auto dropped = Label("Drop files from your file manager onto this window").secondary().lineLimit(3);
    window.onFilesDropped([dropped](const std::vector<std::string>& paths) {
        dropped.node()->setText("Dropped " + std::to_string(paths.size()) + " file(s): " + paths.front());
    });
    auto order = std::make_shared<std::vector<std::string>>(std::vector<std::string>{"One", "Two", "Three", "Four"});
    auto list = std::make_shared<Sidebar>(Sidebar(std::vector<SidebarItem>{}));
    auto refresh = [order, list] {
        std::vector<SidebarItem> items;
        for (const auto& s : *order) items.emplace_back(s, Icon::Document, s);
        list->setItems(std::move(items));
    };
    refresh();
    list->node()->setOnMoveItem([=](const std::string& moved, const std::string& before) {
        order->erase(std::find(order->begin(), order->end(), moved));
        order->insert(before.empty() ? order->end() : std::find(order->begin(), order->end(), before), moved);
        refresh();
    });
    return VStack({dropped, list->height(180).width(240)}).spacing(12);
}
