#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-slider", "es.example.Slider");
    auto& window = app.createWindow({.title = "Slider", .width = 400, .height = 180});
    auto value = Label("Volume: 40").verbatim();
    window.setContent(VStack({Slider(40, 0, 100).step(1).onChange([value](float v) {
                                  value.node()->setText("Volume: " + std::to_string(static_cast<int>(v)));
                              }),
                              value})
                          .spacing(12)
                          .padding(24));
    return app.run();
}
