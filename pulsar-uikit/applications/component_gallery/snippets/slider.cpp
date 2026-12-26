#include <uikit/uikit.hpp>
using namespace uikit;

// A slider reports its value while it moves; step() snaps it.
Element demo() {
    auto value = Label("Volume: 40").verbatim();
    auto volume = Slider(40, 0, 100).step(1).onChange([value](float v) {
        value.node()->setText("Volume: " + std::to_string(static_cast<int>(v)));
    });
    return VStack({value, volume, Slider(0.3f).disabled()}).spacing(14);
}
