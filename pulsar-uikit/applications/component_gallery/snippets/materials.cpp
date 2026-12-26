#include <uikit/uikit.hpp>
using namespace uikit;

// Materials blur and tint whatever was painted before them, so draw something behind first.
Element demo() {
    return Canvas([](Painter& p, const Rect& r) {
               const Theme& t = theme();
               const Color bands[] = {t.colors.blue, t.colors.mint, t.colors.orange, t.colors.pink};
               for (int i = 0; i < 4; ++i)
                   p.fillVerticalGradient({r.x + r.width / 4 * static_cast<float>(i), r.y, r.width / 4 + 1, r.height}, {},
                                          bands[i], bands[(i + 1) % 4]);
               const Material materials[] = {Material::Glass, Material::GlassClear, Material::Popover, Material::Menu};
               const char* names[] = {"Glass", "GlassClear", "Popover", "Menu"};
               for (int i = 0; i < 4; ++i) {
                   const Rect cell{r.x + 12 + (r.width - 24) / 4 * static_cast<float>(i), r.y + r.height / 2 - 40, (r.width - 24) / 4 - 10, 80};
                   p.drawShadow(cell, 18, t.colors.shadow, 14, {0, 4});
                   p.drawMaterial(cell, 18, materials[i]);
                   p.drawText(names[i], cell, t.font(TextStyle::Headline), t.colors.label, TextAlign::Center);
               }
           })
        .height(180)
        .fillWidth();
}
