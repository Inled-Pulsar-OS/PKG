#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-toolbar", "es.example.Toolbar");
    auto& window = app.createWindow({.title = "Toolbar", .width = 560, .height = 300});
    window.setTitleVisible(false);  // the toolbar shows its own title
    auto status = Label("Use the toolbar").secondary();
    auto act = [status](const char* s) { status.node()->setText(s); };
    window.setToolbar(
        Toolbar({Label("Documents").font(TextStyle::Headline), Spacer(),
                 ToolbarGroup({Button(Icon::Import, "Import").style(ButtonStyle::Borderless).onClick([=] { act("Import"); }),
                               Button(Icon::Share, "Share").style(ButtonStyle::Borderless).onClick([=] { act("Share"); })}),
                 SegmentedControl({"List", "Grid"}), SearchField("Search").width(160)}));
    window.setContent(VStack({status}).padding(24));
    return app.run();
}
