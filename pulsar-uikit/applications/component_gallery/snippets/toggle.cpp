#include <uikit/uikit.hpp>
using namespace uikit;

// Click it or drag the knob; setOn() changes it from code.
Element demo() {
    auto state = Label("Wi-Fi is on").verbatim().secondary();
    auto wifi = Toggle("Wi-Fi", true).onChange([state](bool on) { state.node()->setText(on ? "Wi-Fi is on" : "Wi-Fi is off"); });
    return VStack({wifi, state}).spacing(10);
}
