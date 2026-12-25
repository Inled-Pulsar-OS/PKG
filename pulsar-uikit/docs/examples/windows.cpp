#include <uikit/uikit.hpp>
using namespace uikit;

// Two windows, a close confirmation, remembered window size, a file picker and persistent settings.
int main() {
    App app("example-windows", "es.example.Windows");
    auto& s = app.settings();                       // ~/.config/uikit/example-windows/settings.conf
    int launches = s.getInt("launches", 0) + 1;
    s.set("launches", launches);

    auto& mainWindow = app.createWindow({.title = "Main", .width = 440, .height = 240, .autosaveName = "main"});
    auto picked = Label("No file chosen").secondary().verbatim();
    mainWindow.setContent(
        VStack({Label("Launched " + std::to_string(launches) + " times").verbatim(),
                Button("Choose images…").onClick([&app, picked, &mainWindow] {
                    app.openFiles({{"Images", "png;jpg;jpeg"}, {"All files", "*"}}, true,
                                  [picked](std::vector<std::string> paths) {
                                      picked.node()->setText(paths.empty() ? "Cancelled" : paths.front());
                                  },
                                  &mainWindow);
                }),
                Button("Open a dialog window").onClick([&app] {
                    // dialog = no title bar or traffic lights, rounded and clipped; you provide the buttons.
                    auto& d = app.createWindow({.title = "Dialog", .width = 300, .height = 140, .resizable = false, .dialog = true});
                    d.setContent(VStack({Label("Are you sure?").font(TextStyle::Headline),
                                         HStack({Spacer(), Button("Cancel").onClick([&d] { d.close(); }),
                                                 Button("OK").style(ButtonStyle::Prominent).onClick([&d] { d.close(); })})
                                             .spacing(8)})
                                     .spacing(16)
                                     .padding(20));
                }),
                picked})
            .spacing(12)
            .padding(24));
    bool unsaved = false;                                              // set it when the document changes
    mainWindow.onCloseRequested([&unsaved] { return !unsaved; });      // return false to veto the close
    mainWindow.onClosed([&app] { app.quit(); });
    return app.run();
}
