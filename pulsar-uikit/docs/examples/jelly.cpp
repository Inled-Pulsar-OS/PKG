#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-jelly", "es.example.Jelly");
    auto& window = app.createWindow({.title = "Jelly", .width = 560, .height = 260});
    // The global state: what the user chose, and whether the desktop asks for less motion.
    auto state = Label(reducedMotion() ? "Reduce motion is on: controls stay flat"
                                       : jellyActive() ? "Jelly is on" : "Jelly is off")
                     .secondary();
    window.setContent(
        VStack({HStack({Button("Follows the setting"),
                        Button("Always flat").jelly(false),
                        Button("Extra gelatin").jelly().jellyIntensity(1.5f),
                        Toggle("Switch", true)})
                    .spacing(12),
                // A container's setting is inherited by everything inside it.
                HStack({Slider(0.4f).width(200), Checkbox("Flat group", true), Button("Flat")})
                    .spacing(12)
                    .jelly(false),
                state})
            .spacing(20)
            .padding(24));
    return app.run();
}
