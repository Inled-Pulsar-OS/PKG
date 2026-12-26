#include <uikit/uikit.hpp>
using namespace uikit;

// Every widget takes the same modifiers; chain them in any order.
Element demo() {
    return VStack({Label("Padded and rounded").padding(10, 16).background(theme().colors.accent)
                       .foreground(theme().colors.onAccent).cornerRadius(12),
                   Button("Fixed size").frame(180, 40),
                   HStack({Button("flex 1").flex(1).fillWidth(), Button("flex 3").flex(3).fillWidth()}).spacing(8),
                   Label("Half transparent").opacity(0.5),
                   Button("Hidden buttons take no space").hidden(),
                   Button("With a tooltip").tooltip("Hover for a moment")})
        .spacing(10)
        .width(380);
}
