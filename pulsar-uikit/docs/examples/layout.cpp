#include <uikit/uikit.hpp>
using namespace uikit;

static Label tile(const char* text, Color c) {
    return Label(text).verbatim().foreground(Color::white()).background(c).cornerRadius(8).padding(10, 16);
}

int main() {
    App app("example-layout", "es.example.Layout");
    auto& window = app.createWindow({.title = "Layout", .width = 520, .height = 440});
    const auto& c = theme().colors;
    window.setContent(
        VStack({Label("VStack / HStack with spacing").font(TextStyle::Headline),
                HStack({tile("A", c.blue), tile("B", c.green), tile("C", c.orange)}).spacing(8),
                Divider(),
                Label("Spacer pushes the rest to the edge").font(TextStyle::Headline),
                HStack({tile("left", c.indigo), Spacer(), tile("right", c.pink)}),
                Label("flex: share free space 1:2").font(TextStyle::Headline),
                HStack({tile("1", c.teal).flex(1).fillWidth(), tile("2", c.purple).flex(2).fillWidth()}).spacing(8),
                Label("ZStack overlays").font(TextStyle::Headline),
                ZStack({tile("back", c.gray).frame(140, 60), tile("front", c.red)}).align(Alignment::Center)})
            .spacing(12)
            .padding(24));
    return app.run();
}
