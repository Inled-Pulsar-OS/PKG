#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-label", "es.example.Label");
    auto& window = app.createWindow({.title = "Label", .width = 420, .height = 300});
    auto name = Label("alice@example.org").verbatim();  // user data: never translated
    window.setContent(VStack({Label("Large title").font(TextStyle::LargeTitle),
                              Label("Headline in bold").font(TextStyle::Headline),
                              Label("Body text that wraps to the width it is given, over as many lines as it needs.")
                                  .lineLimit(2),
                              Label("Secondary text").secondary(),
                              Label("Accent text").color(LabelColor::Accent),
                              Label("Centered, semibold").weight(FontWeight::Semibold).textAlign(TextAlign::Center).fillWidth(),
                              name})
                          .spacing(8)
                          .padding(24));
    return app.run();
}
