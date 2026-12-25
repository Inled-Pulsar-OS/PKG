#include <uikit/uikit.hpp>
#include <cmath>
using namespace uikit;

// A custom container that wraps its children into rows (a "tag cloud").
class FlowView : public Widget {
public:
    Size measureContent(Size available) override {
        float x = 0, y = 0, rowH = 0, maxW = std::isfinite(available.width) ? available.width : 400;
        for (auto& c : children()) {
            Size s = c->measure({kInfinity, kInfinity});
            if (x + s.width > maxW && x > 0) { x = 0; y += rowH + 8; rowH = 0; }
            x += s.width + 8;
            rowH = std::max(rowH, s.height);
        }
        return {maxW, y + rowH};
    }
    void arrangeContent(const Rect& r) override {
        float x = r.x, y = r.y, rowH = 0;
        for (auto& c : children()) {
            Size s = c->measure({kInfinity, kInfinity});
            if (x + s.width > r.right() && x > r.x) { x = r.x; y += rowH + 8; rowH = 0; }
            c->arrange({x, y, s.width, s.height});
            x += s.width + 8;
            rowH = std::max(rowH, s.height);
        }
    }
    [[nodiscard]] bool expandsContent(Axis axis) const override { return axis == Axis::Horizontal; }
};

int main() {
    App app("example-flow", "es.example.Flow");
    auto& window = app.createWindow({.title = "Flow layout", .width = 360, .height = 240});
    auto flow = Custom<FlowView>();
    for (const char* tag : {"swift", "c++", "rust", "linux", "wayland", "glass", "toolkit", "gnome", "pulsar", "design"})
        flow->addChild(Label(tag).verbatim().padding(4, 10).background(theme().colors.fill).cornerRadius(10).node());
    window.setContent(VStack({Label("Tags").font(TextStyle::Headline), flow.fillWidth()}).spacing(10).padding(24));
    return app.run();
}
