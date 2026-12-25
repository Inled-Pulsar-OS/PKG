#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-scroll", "es.example.Scroll");
    auto& window = app.createWindow({.title = "Scroll view", .width = 360, .height = 320});
    std::vector<Element> rows;
    for (int i = 1; i <= 40; ++i)
        rows.push_back(HStack({Label("Row " + std::to_string(i)).verbatim(), Spacer(), Label("…").tertiary()})
                           .padding(8, 12));
    // The child is measured at its natural height and the view scrolls it (touchpad momentum, rubber band).
    window.setContent(ScrollView(VStack(rows).spacing(0)).scrollEdge(ScrollEdgeStyle::Soft, 32));
    return app.run();
}
