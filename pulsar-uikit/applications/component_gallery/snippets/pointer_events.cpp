#include <uikit/uikit.hpp>
using namespace uikit;

// What a widget receives: move, down/up with button and click count, wheel, modifiers.
class EventLog : public Widget {
public:
    Size measureContent(Size) override { return {420, 120}; }
    bool isInteractive() const override { return true; }
    void onPointerMove(const PointerEvent& e) override { note("move", e); }
    bool onPointerDown(const PointerEvent& e) override { note("down", e); return true; }
    void onPointerUp(const PointerEvent& e) override { note("up", e); }
    bool onScroll(const ScrollEvent& e) override {
        m_line = "scroll dx=" + std::to_string(static_cast<int>(e.delta.x)) + " dy=" + std::to_string(static_cast<int>(e.delta.y)) +
                 (e.precise ? " (touchpad)" : " (wheel)");
        invalidate();
        return true;
    }
    void draw(Painter& p) override {
        const Theme& t = theme();
        p.fillRoundedRect(contentRect(), 12, t.colors.fill);
        p.drawText(m_line.empty() ? "Move, click and scroll here" : m_line, contentRect(), t.font(TextStyle::Body),
                   t.colors.label, TextAlign::Center);
    }

private:
    void note(const char* what, const PointerEvent& e) {
        const char* buttons[] = {"none", "left", "middle", "right"};
        m_line = std::string(what) + " at " + std::to_string(static_cast<int>(e.position.x)) + "," +
                 std::to_string(static_cast<int>(e.position.y)) + "  button " + buttons[static_cast<int>(e.button)] +
                 "  clicks " + std::to_string(e.clickCount) + (hasModifier(e.modifiers, Modifiers::Shift) ? "  +Shift" : "");
        invalidate();
    }
    std::string m_line;
};

Element demo() { return Custom<EventLog>(); }
