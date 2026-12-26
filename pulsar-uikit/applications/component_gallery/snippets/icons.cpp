#include <uikit/uikit.hpp>
using namespace uikit;

// Icons are drawn with the Painter (tinted with any colour) or through Button(Icon, ...). IconStyle::Filled is the
// variant for selected or active states.
Element demo() {
    auto glyph = [](Icon icon, IconStyle style, bool accent) {
        return Canvas([=](Painter& p, const Rect& r) {
                   const Theme& t = theme();
                   p.drawIcon(icon, {r.x + 4, r.y + 4, 24, 24}, accent ? t.colors.accent : t.colors.label, style);
               })
            .frame(32, 32);
    };
    std::vector<Element> outline, filled;
    for (Icon icon : {Icon::House, Icon::Heart, Icon::Star, Icon::Gear, Icon::Bell, Icon::Photo, Icon::Folder, Icon::Cloud}) {
        outline.push_back(glyph(icon, IconStyle::Outline, false));
        filled.push_back(glyph(icon, IconStyle::Filled, true));
    }
    return VStack({HStack(outline).spacing(8), HStack(filled).spacing(8),
                   HStack({Button(Icon::Plus, "New"), Button(Icon::Trash).style(ButtonStyle::Borderless)}).spacing(8)})
        .spacing(10);
}
