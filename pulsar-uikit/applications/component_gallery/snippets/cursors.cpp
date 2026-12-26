#include <uikit/uikit.hpp>
using namespace uikit;

// setCursor() on any widget; it is inherited by what is inside. Move the pointer over each label.
Element demo() {
    auto tile = [](const char* name, CursorShape shape) {
        auto l = Label(name).verbatim().textAlign(TextAlign::Center).padding(12, 18);
        l->setCursor(shape);
        return l.background(theme().colors.fill).cornerRadius(10);
    };
    return HStack({tile("Hand", CursorShape::PointingHand), tile("Text", CursorShape::IBeam), tile("Move", CursorShape::Move),
                   tile("Crosshair", CursorShape::Crosshair), tile("Not allowed", CursorShape::NotAllowed)})
        .spacing(8);
}
