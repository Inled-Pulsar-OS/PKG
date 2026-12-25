#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-popover", "es.example.Popover");
    auto& window = app.createWindow({.title = "Popover", .width = 360, .height = 240});
    auto pop = Popover(VStack({Label("Brightness").font(TextStyle::Headline), Slider(0.7f),
                               Toggle("Night shift", true)})
                           .spacing(10)
                           .padding(16)
                           .width(240));
    auto button = Button(Icon::Sun, "Display");
    button.onClick([pop, button]() mutable { pop.show(button); });  // anchored below the button
    window.setContent(VStack({button}).padding(24));
    return app.run();
}
