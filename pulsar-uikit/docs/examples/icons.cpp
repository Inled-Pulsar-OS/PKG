#include <uikit/uikit.hpp>
using namespace uikit;

// Draws every built-in icon in a grid, tinted with theme colours.
int main() {
    App app("example-icons", "es.example.Icons");
    auto& window = app.createWindow({.title = "Icons", .width = 560, .height = 480});
    constexpr int kLast = static_cast<int>(Icon::PersonCircleFill);
    window.setContent(Canvas([](Painter& p, const Rect& r) {
                          const Theme& t = theme();
                          const int cols = std::max(1, static_cast<int>(r.width / 44));
                          for (int i = 1; i <= kLast; ++i) {
                              const int c = (i - 1) % cols, row = (i - 1) / cols;
                              p.drawIcon(static_cast<Icon>(i), {r.x + c * 44.0f + 10, r.y + row * 44.0f + 10, 24, 24},
                                         i % 2 ? t.colors.label : t.colors.accent);
                          }
                      }).padding(8));
    return app.run();
}
