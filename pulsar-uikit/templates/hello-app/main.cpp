#include <uikit/uikit.hpp>

#include <cstdio>
#include <string>

using namespace uikit;

int main() {
    // UIKIT_DESKTOP_ID comes from uikit_app(); it must equal StartupWMClass in the .desktop file.
    App app("hello-app", UIKIT_DESKTOP_ID);
    i18n::addDomain("hello-app");                      // loads hello-app.mo for the user's language

    auto& window = app.createWindow({.title = i18n::tr("Hello"), .width = 420, .height = 240, .minWidth = 320, .minHeight = 200,
                                     .autosaveName = "main"});

    int count = 0;
    auto label = Label("Button not pressed yet").font(TextStyle::Title2);
    auto button = Button("Press me").style(ButtonStyle::Prominent).onClick([&count, label] {
        // Text built at run time is not a catalogue entry: use ntr() for plurals, then keep it from being looked up.
        char text[128];
        std::snprintf(text, sizeof text, i18n::ntr("Pressed %d time", "Pressed %d times", count + 1).c_str(), ++count);
        label.node()->setText(text);
    });

    window.setContent(VStack({Label("Hello, Pulsar").font(TextStyle::LargeTitle), label, button})
                          .spacing(14)
                          .align(Alignment::Center)
                          .padding(32));
    window.onKey([&window](const KeyEvent& e) {
        if (e.primary() && e.key == Key::W) { window.close(); return true; }
        return false;
    });
    return app.run();
}
