#include <uikit/uikit.hpp>
using namespace uikit;

// A focusable widget gets onKeyDown while it has focus (click it or Tab to it). For app-wide shortcuts use
// window.onKey([](const KeyEvent& e) { ...; return true; }), which receives the keys no control handled.
class KeyPad : public Widget {
public:
    std::function<void(const std::string&)> report;
    Size measureContent(Size) override { return {360, 80}; }
    bool acceptsFocus() const override { return true; }
    bool focusOnClick() const override { return true; }
    bool isInteractive() const override { return true; }
    void draw(Painter& p) override {
        const Theme& t = theme();
        p.fillRoundedRect(contentRect(), 12, t.colors.fill);
        p.drawText(isFocused() ? "Press a key combination" : "Click here, then press keys", contentRect(),
                   t.font(TextStyle::Headline), t.colors.secondaryLabel, TextAlign::Center);
    }
    bool onKeyDown(const KeyEvent& e) override {
        std::string text;
        if (e.primary()) text += "Ctrl+";
        if (e.alt()) text += "Alt+";
        if (e.shift()) text += "Shift+";
        text += e.key >= Key::A && e.key <= Key::Z ? std::string(1, static_cast<char>('A' + static_cast<int>(e.key) - static_cast<int>(Key::A)))
                                                   : "key #" + std::to_string(static_cast<int>(e.key));
        if (e.key == Key::Enter) text = "Enter";
        if (e.key == Key::Escape) text = "Escape";
        if (e.key == Key::Space) text = "Space";
        if (report) report(text);
        return true;
    }
};

Element demo() {
    auto last = Label("No key yet").verbatim().font(TextStyle::Title2);
    auto pad = Custom<KeyPad>();
    pad->report = [last](const std::string& s) { last.node()->setText(s); };
    return VStack({pad, last}).spacing(12);
}
