#include <uikit/uikit.hpp>
using namespace uikit;

// Five styles; the callback runs on the UI thread.
Element demo() {
    auto status = Label("Nothing clicked yet").secondary();
    auto say = [status](const char* what) { status.node()->setText(what); };
    return VStack({HStack({Button("Default").onClick([=] { say("Default"); }),
                           Button("Prominent").style(ButtonStyle::Prominent).onClick([=] { say("Prominent"); }),
                           Button("Destructive").style(ButtonStyle::Destructive).onClick([=] { say("Destructive"); }),
                           Button("Borderless").style(ButtonStyle::Borderless).onClick([=] { say("Borderless"); }),
                           Button("Glass").style(ButtonStyle::Glass).onClick([=] { say("Glass"); })})
                       .spacing(8),
                   HStack({Button(Icon::Plus, "With icon"), Button(Icon::Gear).style(ButtonStyle::Borderless).tooltip("Settings"),
                           Button("Disabled").disabled()})
                       .spacing(8),
                   status})
        .spacing(14);
}
