#include <uikit/uikit.hpp>
using namespace uikit;

// Give a ScrollView a height (or let its parent size it) and put any tall content inside.
Element demo() {
    std::vector<Element> rows;
    for (int i = 1; i <= 30; ++i)
        rows.push_back(HStack({Label("Row " + std::to_string(i)).verbatim(), Spacer(),
                               Label(std::to_string(i * 3) + " KB").verbatim().secondary()})
                           .padding(8, 12));
    return ScrollView(VStack(rows).spacing(0).fillWidth()).scrollEdge(ScrollEdgeStyle::Soft, 28).height(220).fillWidth();
}
