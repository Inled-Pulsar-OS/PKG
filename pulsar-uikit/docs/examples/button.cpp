#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-button", "es.example.Button");
    auto& window = app.createWindow({.title = "Button", .width = 520, .height = 220});
    auto status = Label("Nothing clicked yet").secondary();
    auto say = [status](const char* what) { status.node()->setText(what); };
    window.setContent(
        VStack({HStack({Button("Default").onClick([=] { say("Default"); }),
                        Button("Prominent").style(ButtonStyle::Prominent).onClick([=] { say("Prominent"); }),
                        Button("Destructive").style(ButtonStyle::Destructive).onClick([=] { say("Destructive"); }),
                        Button("Borderless").style(ButtonStyle::Borderless).onClick([=] { say("Borderless"); }),
                        Button("Glass").style(ButtonStyle::Glass).onClick([=] { say("Glass"); })})
                    .spacing(8),
                HStack({Button(Icon::Plus, "With icon").onClick([=] { say("Icon"); }),
                        Button(Icon::Gear).style(ButtonStyle::Borderless).tooltip("Icon only"),
                        Button("Disabled").disabled(),
                        Button("Small").controlSize(ControlSize::Small),
                        Button("Large").controlSize(ControlSize::Large)})
                    .spacing(8),
                status})
            .spacing(16)
            .padding(24));
    return app.run();
}
