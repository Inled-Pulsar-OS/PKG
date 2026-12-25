#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-form", "es.example.Form");
    auto& window = app.createWindow({.title = "Form", .width = 520, .height = 460});
    window.setContent(ScrollView(
        Form({FormSection("General",
                          {FormRow("Device name", TextField().text("My computer").width(180)),
                           FormRow("Language", Picker({"English", "Español", "Français"}, 0)),
                           FormRow("Notifications", Toggle("", true), "Show alerts on the lock screen")},
                          "These options apply to this device only."),
              FormSection("Sound",
                          {FormRow("Volume", Slider(0.6f).width(160)), FormRow("Mute", Checkbox("", false))})})
            .padding(24)));
    return app.run();
}
