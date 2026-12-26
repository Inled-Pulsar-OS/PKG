#include <uikit/uikit.hpp>
using namespace uikit;

// More windows, full screen, and a close request you can veto (return false to keep the window open).
Element demo(Window& window) {
    auto veto = std::make_shared<bool>(false);
    auto note = Label("").secondary();

    auto openAnother = [veto, note] {
        auto& w = App::current().createWindow({.title = "Another window", .width = 360, .height = 200});
        w.setContent(VStack({Label("A second window").font(TextStyle::Title2),
                             Label("Closing it asks first when the box is ticked.").secondary()})
                         .spacing(8)
                         .padding(24));
        w.onCloseRequested([veto] { return !*veto; });
        w.onClosed([note] { note.node()->setText("The other window was closed"); });
    };
    auto toggleFullscreen = [&window] { window.setFullscreen(!window.isFullscreen()); };

    return VStack({HStack({Button("Open another window").onClick(openAnother),
                           Button("Toggle full screen").onClick(toggleFullscreen)})
                       .spacing(8),
                   Checkbox("Veto closing the other window", false).onChange([veto](bool on) { *veto = on; }),
                   note})
        .spacing(10);
}
