#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-shortcuts", "es.example.Shortcuts");
    auto& window = app.createWindow({.title = "Shortcuts", .width = 420, .height = 200});
    auto status = Label("Press Ctrl+N, Ctrl+Shift+S or Esc").verbatim();
    window.setContent(VStack({status}).padding(24));
    // Keys that no focused widget handled arrive here. Return true to consume them.
    window.onKey([&window, status](const KeyEvent& e) {
        if (e.primary() && e.shift() && e.key == Key::S) { status.node()->setText("Save as…"); return true; }
        if (e.primary() && e.key == Key::N)               { status.node()->setText("New document"); return true; }
        if (e.key == Key::Escape)                         { window.close(); return true; }
        return false;
    });
    window.onFilesDropped([status](const std::vector<std::string>& paths) {
        status.node()->setText("Dropped " + std::to_string(paths.size()) + " file(s)");
    });
    return app.run();
}
