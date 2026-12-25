#include <uikit/uikit.hpp>
using namespace uikit;

// A rating control written from scratch: measures itself, draws five stars and reacts to clicks and arrow keys.
class RatingView : public Widget {
public:
    void setOnChange(std::function<void(int)> fn) { m_onChange = std::move(fn); }
    int value() const { return m_value; }

    Size measureContent(Size) override { return {5 * kStar, kStar}; }
    bool acceptsFocus() const override { return true; }   // Tab can reach it
    bool focusOnClick() const override { return true; }
    bool isInteractive() const override { return true; }

    void draw(Painter& p) override {
        const Rect r = contentRect();
        for (int i = 0; i < 5; ++i)
            p.drawIcon(Icon::Star, {r.x + i * kStar, r.y, kStar, kStar},
                       i < m_value ? theme().colors.orange : theme().colors.tertiaryLabel);
    }
    bool onPointerDown(const PointerEvent& e) override {
        set(static_cast<int>((e.position.x - contentRect().x) / kStar) + 1);
        return true;
    }
    bool onKeyDown(const KeyEvent& e) override {
        if (e.key == Key::Right) { set(m_value + 1); return true; }
        if (e.key == Key::Left)  { set(m_value - 1); return true; }
        return false;
    }

private:
    static constexpr float kStar = 28;
    void set(int v) {
        v = std::clamp(v, 0, 5);
        if (v == m_value) return;
        m_value = v;
        invalidate();                       // repaint
        if (m_onChange) m_onChange(m_value);
    }
    int m_value = 3;
    std::function<void(int)> m_onChange;
};

int main() {
    App app("example-custom", "es.example.Custom");
    auto& window = app.createWindow({.title = "Custom widget", .width = 300, .height = 180});
    auto text = Label("3 stars").verbatim();
    auto rating = Custom<RatingView>();                 // gives the widget the fluent modifier API
    rating->setOnChange([text](int v) { text.node()->setText(std::to_string(v) + " stars"); });
    window.setContent(VStack({rating, text}).spacing(10).padding(24));
    return app.run();
}
