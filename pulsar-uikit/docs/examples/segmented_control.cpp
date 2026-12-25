#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-segmented", "es.example.Segmented");
    auto& window = app.createWindow({.title = "Segmented control", .width = 420, .height = 180});
    auto page = Label("Page: Day").verbatim();
    const char* names[] = {"Day", "Week", "Month"};
    window.setContent(VStack({SegmentedControl({"Day", "Week", "Month"}, 0).onChange([=](int i) {
                                  page.node()->setText(std::string("Page: ") + names[i]);
                              }),
                              SegmentedControl({Icon::List, Icon::Grid}, 1),  // icon segments
                              page})
                          .spacing(12)
                          .padding(24));
    return app.run();
}
