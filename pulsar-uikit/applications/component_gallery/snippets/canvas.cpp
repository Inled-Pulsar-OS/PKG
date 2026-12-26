#include <uikit/uikit.hpp>
using namespace uikit;

// Draw with the Painter inside a Canvas; take colours from theme(). Click or drag to move the dot, then call redraw().
Element demo() {
    auto dot = std::make_shared<Point>(150, 90);  // state captured by the draw callback
    auto canvas = std::make_shared<Canvas>(Canvas([dot](Painter& p, const Rect& r) {
        const Theme& t = theme();
        p.fillRoundedRect(r, 12, t.colors.contentBackground, t.colors.separator, 0.5f);
        p.fillLinearGradient({r.x + 16, r.y + 16, 120, 40}, 10, t.colors.blue, t.colors.purple, {0, 0}, {120, 40});
        p.drawArc({r.right() - 60, r.y + 50}, 28, 0.5f, 4.2f, t.colors.orange, 6);
        p.fillTriangle({r.x + 20, r.bottom() - 16}, {r.x + 70, r.bottom() - 16}, {r.x + 45, r.bottom() - 56}, t.colors.green, 4);
        p.drawMaterial({r.x + 170, r.bottom() - 62, 150, 46}, 23, Material::Glass);
        p.drawText("Click or drag", {r.x + 170, r.bottom() - 62, 150, 46}, t.font(TextStyle::Headline), t.colors.label, TextAlign::Center);
        p.fillCircle({r.x + dot->x, r.y + dot->y}, 14, t.colors.accent);
        p.drawIcon(Icon::Star, {r.x + dot->x - 8, r.y + dot->y - 8, 16, 16}, t.colors.onAccent);
    }));
    canvas->onClick([dot, canvas](Point p) { *dot = p; canvas->redraw(); });
    canvas->onDrag([dot, canvas](Point p) { *dot = p; canvas->redraw(); });
    return canvas->height(190).fillWidth();
}
