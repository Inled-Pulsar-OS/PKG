#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-toggle", "es.example.Toggle");
    auto& window = app.createWindow({.title = "Toggle", .width = 360, .height = 160});
    auto status = Label("Wi-Fi is on").secondary();
    window.setContent(VStack({Toggle("Wi-Fi", true).onChange([status](bool on) {
                                  status.node()->setText(on ? "Wi-Fi is on" : "Wi-Fi is off");
                              }),
                              status})
                          .spacing(12)
                          .padding(24));
    return app.run();
}
