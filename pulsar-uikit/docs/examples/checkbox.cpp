#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-checkbox", "es.example.Checkbox");
    auto& window = app.createWindow({.title = "Checkbox", .width = 360, .height = 180});
    auto agree = Checkbox("I accept the terms");
    auto go = Button("Continue").style(ButtonStyle::Prominent).disabled();
    agree.onChange([go](bool on) mutable { go.setDisabled(!on); });
    window.setContent(VStack({agree, go}).spacing(12).padding(24));
    return app.run();
}
