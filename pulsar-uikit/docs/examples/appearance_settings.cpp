#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-appearance", "es.example.Appearance");
    auto& window = app.createWindow({.title = "Settings", .width = 520, .height = 360});
    // Ready-made "Appearance" section (Auto/Light/Dark + accent colour). Choices are applied and saved by App.
    window.setContent(ScrollView(Form({AppearanceSettings(app)}).padding(24)));
    return app.run();
}
