#include <uikit/uikit.hpp>
using namespace uikit;

// A floating glass panel anchored to a control; any widgets can go inside.
Element demo() {
    auto pop = Popover(VStack({Label("Brightness").font(TextStyle::Headline), Slider(0.7f), Toggle("Night shift", true)})
                           .spacing(10)
                           .padding(16)
                           .width(240));
    auto button = Button(Icon::Sun, "Display");
    button.onClick([pop, button]() mutable { pop.show(button); });  // PopupEdge::Below by default
    return button;
}
