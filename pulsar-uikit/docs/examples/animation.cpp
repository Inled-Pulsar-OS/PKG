#include <uikit/uikit.hpp>
using namespace uikit;

// A custom widget animating a value with Animated<T>. Hover grows the dot; the accent colour crossfades.
class PulseView : public Widget {
public:
    Size measureContent(Size) override { return {120, 80}; }
    void onHoverChanged(bool hovered) override {
        m_radius.animateTo(hovered ? 30.0f : 18.0f, now(), Transition::spring());
        m_color.animateTo(hovered ? theme().colors.green : theme().colors.accent, now(), Transition::standard());
        requestAnimationFrame();
    }
    bool isInteractive() const override { return true; }
    void draw(Painter& p) override {
        // sample() returns the current value and keeps frames coming while the animation runs.
        p.fillCircle(contentRect().center(), sample(m_radius), sample(m_color));
    }

private:
    Animated<float> m_radius{18.0f};
    Animated<Color> m_color{theme().colors.accent};
};

int main() {
    App app("example-animation", "es.example.Animation");
    auto& window = app.createWindow({.title = "Animation", .width = 300, .height = 200});
    window.setContent(VStack({Label("Hover the dot"), Custom<PulseView>()}).spacing(12).padding(24));
    return app.run();
}
