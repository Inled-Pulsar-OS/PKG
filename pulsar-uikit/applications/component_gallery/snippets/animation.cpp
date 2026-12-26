#include <uikit/uikit.hpp>
using namespace uikit;

// Animated<T> tweens a value towards a target with a Transition (duration + curve). sample() keeps frames coming
// only while it moves, so an idle app uses no CPU.
class CurveView : public Widget {
public:
    Curve curve = Curve::Spring;
    void play() {
        m_pos.set(0.0f);
        m_pos.animateTo(1.0f, now(), {0.9f, curve});
        requestAnimationFrame();
    }
    Size measureContent(Size) override { return {420, 150}; }
    void draw(Painter& p) override {
        const Theme& t = theme();
        const Rect r = contentRect();
        p.fillRoundedRect(r, 10, t.colors.fill);
        for (int i = 0; i <= 60; ++i) {  // the curve itself: progress over time
            const float u = static_cast<float>(i) / 60;
            p.fillCircle({r.x + 20 + u * (r.width - 40), r.bottom() - 70 - applyCurve(curve, u) * 40}, 1.5f, t.colors.tertiaryLabel);
        }
        const float x = sample(m_pos);  // the animated value
        p.fillRoundedRect({r.x + 20, r.bottom() - 36, r.width - 40, 4}, 2, t.colors.tertiaryFill);
        p.fillCircle({r.x + 20 + x * (r.width - 40), r.bottom() - 34}, 11, t.colors.accent);
    }

private:
    Animated<float> m_pos{0.0f};
};

Element demo() {
    auto view = Custom<CurveView>();
    auto curves = SegmentedControl({"Linear", "EaseOut", "EaseInOut", "Spring", "Bouncy"}, 3).onChange([view](int i) {
        view->curve = static_cast<Curve>(i);
        view->play();
    });
    return VStack({curves, view, Button("Play").onClick([view] { view->play(); })}).spacing(12);
}
