#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-hello", "es.example.Hello");
    auto& window = app.createWindow({.title = "Hello", .width = 360, .height = 200});
    window.setContent(VStack({Label("Hello, Pulsar").font(TextStyle::Title1),
                              Button("Click me").style(ButtonStyle::Prominent).onClick([] {})})
                          .spacing(12)
                          .padding(24));
    return app.run();
}
