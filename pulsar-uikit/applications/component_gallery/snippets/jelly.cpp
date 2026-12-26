#include <uikit/uikit.hpp>
using namespace uikit;

// Jelly resolves per widget: reduce-motion wins, then the widget's own setting (inherited by what is inside), then
// the global setting. Press and drag the controls to feel it.
Element demo() {
    auto group = HStack({Slider(0.4f).width(180), Checkbox("Checkbox", true), Button("Button"), Toggle("Switch", true)}).spacing(14);
    group.jelly(true);  // on for this container even if the desktop switch is off (never when motion is reduced)
    auto intensity = Slider(1.0f, 0.0f, 1.5f).step(0.1f).width(200).onChange([group](float v) {
        group.node()->setJellyIntensity(v);  // 0 = flat, 1 = designed, 1.5 = extra gelatin
    });
    const char* state = reducedMotion() ? "Reduce motion is on: controls stay flat"
                        : jellyActive() ? "Jelly is on (global)" : "Jelly is off (global)";
    return VStack({HStack({Button("Follows the setting"), Button("Always flat").jelly(false),
                           Button("Extra gelatin").jelly().jellyIntensity(1.5f)})
                       .spacing(12),
                   group,
                   HStack({Label("Intensity"), intensity}).spacing(10),
                   Label(state).verbatim().secondary()})
        .spacing(16);
}
