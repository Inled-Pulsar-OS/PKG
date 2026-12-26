#include <uikit/uikit.hpp>
using namespace uikit;

// .tooltip() works on any widget; it appears after the pointer rests on it.
Element demo() {
    return HStack({Button(Icon::Share).style(ButtonStyle::Borderless).tooltip("Share this document"),
                   Button(Icon::Trash).style(ButtonStyle::Borderless).tooltip("Move to the bin"),
                   Button(Icon::Gear).style(ButtonStyle::Borderless).tooltip("Settings"),
                   Label("Hover the icons").secondary()})
        .spacing(10);
}
