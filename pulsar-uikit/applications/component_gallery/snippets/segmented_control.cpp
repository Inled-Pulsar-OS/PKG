#include <uikit/uikit.hpp>
using namespace uikit;

// Segments take text, an icon or both; onChange gets the new index.
Element demo() {
    auto view = Label("Showing the list").verbatim().secondary();
    return VStack({SegmentedControl({Segment(Icon::List), Segment(Icon::Grid), Segment(Icon::Columns)})
                       .onChange([view](int i) {
                           const char* names[] = {"Showing the list", "Showing the grid", "Showing columns"};
                           view.node()->setText(names[i]);
                       }),
                   SegmentedControl({"Day", "Week", "Month"}, 1),
                   view})
        .spacing(12);
}
