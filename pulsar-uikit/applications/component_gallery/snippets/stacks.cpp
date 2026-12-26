#include <uikit/uikit.hpp>
using namespace uikit;

// VStack/HStack/ZStack, Spacer and Divider: spacing and alignment do the rest.
Element demo() {
    auto box = [](const char* text) {
        return Label(text).verbatim().padding(6, 12).background(theme().colors.fill).cornerRadius(8);
    };
    return VStack({HStack({box("left"), Spacer(), box("right")}),
                   Divider(),
                   VStack({box("one"), box("two"), box("three")}).spacing(4).align(Alignment::Trailing).fillWidth(),
                   ZStack({box("back").frame(140, 60), box("front")}).align(Alignment::BottomTrailing)})
        .spacing(12)
        .width(360);
}
