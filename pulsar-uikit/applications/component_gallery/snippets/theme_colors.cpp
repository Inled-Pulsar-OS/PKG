#include <uikit/uikit.hpp>
using namespace uikit;

// Ask theme() for colours at draw time: they follow light/dark and the accent without any extra code.
Element demo() {
    auto strip = Canvas([](Painter& p, const Rect& r) {
                     const Theme& t = theme();
                     const Color colors[] = {t.colors.accent, t.colors.red,  t.colors.orange, t.colors.yellow, t.colors.green,
                                             t.colors.mint,   t.colors.teal, t.colors.blue,   t.colors.purple, t.colors.pink};
                     const float w = r.width / 10;
                     for (int i = 0; i < 10; ++i)
                         p.fillRoundedRect({r.x + w * static_cast<float>(i) + 2, r.y, w - 4, 36}, 8, colors[i]);
                     p.drawText("label / secondary / tertiary", {r.x, r.y + 48, r.width, 20}, t.font(TextStyle::Body), t.colors.label);
                     p.drawText("secondaryLabel", {r.x, r.y + 70, r.width, 20}, t.font(TextStyle::Body), t.colors.secondaryLabel);
                     p.drawText("tertiaryLabel", {r.x, r.y + 92, r.width, 20}, t.font(TextStyle::Body), t.colors.tertiaryLabel);
                 })
                     .height(118)
                     .fillWidth();
    std::vector<Element> accents;  // the macOS accent palette
    for (const AccentChoice& a : accentChoices())
        accents.push_back(Button(a.name).controlSize(ControlSize::Small).onClick([c = a.color] { App::current().setAccentColor(c); }));
    return VStack({strip, HStack(accents).spacing(6),
                   Button("Follow the desktop accent").onClick([] { App::current().setAccentFollowsSystem(true); })})
        .spacing(12);
}
