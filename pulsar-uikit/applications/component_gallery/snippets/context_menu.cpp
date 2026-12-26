#include <uikit/uikit.hpp>
using namespace uikit;

// Right-click anywhere in this widget to open a menu at the pointer.
class ContextArea : public Widget {
public:
    std::function<std::vector<MenuItem>()> items;
    Size measureContent(Size) override { return {320, 110}; }
    [[nodiscard]] bool isInteractive() const override { return true; }
    void draw(Painter& p) override {
        const Theme& t = theme();
        p.fillRoundedRect(contentRect(), 12, t.colors.fill);
        p.drawText("Right-click here", contentRect(), t.font(TextStyle::Headline), t.colors.secondaryLabel, TextAlign::Center);
    }
    bool onPointerDown(const PointerEvent& e) override {
        if (e.button != MouseButton::Right) return false;
        auto menu = std::make_shared<MenuView>(items());
        menu->setAnchorRect({e.position.x, e.position.y, 1, 1});
        menu->showFrom(*this, PopupEdge::Below);
        m_menu = menu;  // keep it alive while shown
        return true;
    }

private:
    std::shared_ptr<MenuView> m_menu;
};

Element demo() {
    auto area = Custom<ContextArea>();
    auto note = Label("Nothing chosen").secondary();
    area->items = [note] {
        return std::vector<MenuItem>{MenuItem("Copy", [note] { note.node()->setText("Copy"); }).withShortcut("Ctrl+C"),
                                     MenuItem("Paste", [note] { note.node()->setText("Paste"); }).withShortcut("Ctrl+V"),
                                     MenuItem::separator(),
                                     MenuItem("Delete", [note] { note.node()->setText("Delete"); }).asDestructive()};
    };
    return VStack({area, note}).spacing(10);
}
