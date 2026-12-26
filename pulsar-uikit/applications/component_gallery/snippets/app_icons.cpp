#include <uikit/app_icons.hpp>
#include <uikit/uikit.hpp>
using namespace uikit;

// Icons come from the user's icon theme, so they match the desktop. They can be missing: keep a fallback.
Element demo() {
    std::vector<Element> tiles;
    for (const char* name : {"folder", "text-x-generic", "utilities-terminal", "preferences-system", "web-browser"}) {
        auto icon = themedIcon(name, 64);
        tiles.push_back(VStack({icon ? Element(Image(icon).frame(48, 48)) : Element(Label("(none)").secondary().frame(48, 48)),
                                Label(name).verbatim().font(TextStyle::Caption).tertiary().lineLimit(1)})
                            .spacing(4)
                            .align(Alignment::Center)
                            .width(112));
    }
    return VStack({HStack(tiles).spacing(8),
                   Label("themedIcon(name), appIconForName(\"Files\") and appIconForProcess(\"firefox\") return nullptr when the theme has no such icon.")
                       .verbatim()
                       .secondary()
                       .font(TextStyle::Footnote)
                       .lineLimit(3)})
        .spacing(10);
}
