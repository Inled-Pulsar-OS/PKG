#include <uikit/uikit.hpp>
using namespace uikit;

// A toolbar normally goes in the title bar with window.setToolbar(toolbar). Groups share one glass capsule and
// trailing actions fold into a "more" menu when the window is too narrow.
Element demo() {
    auto status = Label("Use the toolbar").secondary();
    auto act = [status](const char* s) { status.node()->setText(s); };
    auto toolbar = Toolbar({Label("Documents").font(TextStyle::Headline), Spacer(),
                            ToolbarGroup({Button(Icon::Import, "Import").style(ButtonStyle::Borderless).onClick([=] { act("Import"); }),
                                          Button(Icon::Share, "Share").style(ButtonStyle::Borderless).onClick([=] { act("Share"); })}),
                            SegmentedControl({"List", "Grid"}), SearchField("Search").width(150)});
    return VStack({toolbar.height(44), status}).spacing(12);
}
