#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-canvas", "es.example.Canvas");
    auto& window = app.createWindow({.title = "Canvas", .width = 460, .height = 320});
    auto dot = std::make_shared<Point>(120, 80);  // state captured by the draw callback
    auto canvas = std::make_shared<Canvas>(Canvas([dot](Painter& p, const Rect& r) {
        const Theme& t = theme();  // always take colours from the theme: light/dark and accent follow the user
        p.fillRoundedRect(r, 12, t.colors.contentBackground);
        p.strokeRoundedRect(r, 12, t.colors.separator);
        p.drawMaterial({r.x + 20, r.y + 20, 160, 60}, 30, Material::Glass);
        p.drawText("Click or drag", {r.x + 36, r.y + 20, 140, 60}, t.font(TextStyle::Headline), t.colors.label);
        p.fillCircle({r.x + dot->x, r.y + dot->y}, 14, t.colors.accent);
        p.drawIcon(Icon::Star, {r.x + dot->x - 8, r.y + dot->y - 8, 16, 16}, t.colors.onAccent);
    }));
    canvas->onClick([dot, canvas](Point p) { *dot = p; canvas->redraw(); });
    canvas->onDrag([dot, canvas](Point p) { *dot = p; canvas->redraw(); });
    window.setContent(VStack({*canvas}).padding(16));
    return app.run();
}
