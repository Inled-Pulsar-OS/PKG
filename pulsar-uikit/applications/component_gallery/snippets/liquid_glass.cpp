#include <uikit/uikit.hpp>
using namespace uikit;

// Liquid Glass follows the desktop (GlassMode::Auto). setGlassMode() writes the user's uikit.conf, so it changes
// every uikit app; use it from a settings window, not as a casual toggle.
Element demo() {
    auto state = Label(liquidGlassActive() ? "Materials are drawn as Liquid Glass" : "Materials are drawn flat").verbatim().secondary();
    const int listener = onGlassChanged([state] {
        state.node()->setText(liquidGlassActive() ? "Materials are drawn as Liquid Glass" : "Materials are drawn flat");
    });
    (void)listener;  // removeGlassListener(listener) when the owner goes away
    auto backdrop = Canvas([](Painter& p, const Rect& r) {
                        const Theme& t = theme();
                        p.fillVerticalGradient(r, 14, t.colors.blue, t.colors.pink);
                        p.drawMaterial({r.x + 30, r.y + 24, 140, 60}, 30, Material::Glass);
                        p.drawMaterial({r.x + 190, r.y + 16, 76, 76}, 38, Material::GlassClear);
                    })
                        .height(108)
                        .fillWidth();
    return VStack({backdrop,
                   HStack({Button("Glass button").style(ButtonStyle::Glass),
                           SegmentedControl({"Auto", "On", "Off"}, static_cast<int>(glassMode())).onChange([](int i) {
                               setGlassMode(static_cast<GlassMode>(i));  // saved for all uikit apps
                           })})
                       .spacing(12),
                   state})
        .spacing(12);
}
