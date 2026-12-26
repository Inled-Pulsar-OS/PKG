#include <uikit/uikit.hpp>
#include <cstdlib>
#include <cstring>
using namespace uikit;

// Small preferences persisted in ~/.config/uikit/<app>/settings.conf. set() saves shortly after (atomic write).
Element demo() {
    Settings& s = App::current().settings();
    std::string path = s.filePath();  // shown with ~ for the home directory
    if (const char* home = std::getenv("HOME"); home && path.rfind(home, 0) == 0) path = "~" + path.substr(std::strlen(home));
    auto count = Label("Button pressed " + std::to_string(s.getInt("demo.presses")) + " times (saved)").verbatim();
    return VStack({count,
                   HStack({Button("Press me").onClick([count] {
                               Settings& st = App::current().settings();
                               st.set("demo.presses", st.getInt("demo.presses") + 1);
                               count.node()->setText("Button pressed " + std::to_string(st.getInt("demo.presses")) + " times (saved)");
                           }),
                           Button("Forget").onClick([count] {
                               App::current().settings().remove("demo.presses");
                               count.node()->setText("Button pressed 0 times (saved)");
                           })})
                       .spacing(8),
                   Label(path).verbatim().tertiary().font(TextStyle::Footnote).lineLimit(2)})
        .spacing(10);
}
