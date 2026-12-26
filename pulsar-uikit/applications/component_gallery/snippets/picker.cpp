#include <uikit/uikit.hpp>
using namespace uikit;

// A pop-up button: shows the current option, opens a checkmarked list.
Element demo() {
    auto choice = Label("Size: Medium").verbatim().secondary();
    return VStack({Picker({"Small", "Medium", "Large"}, 1).onChange([choice](int i) {
                       const char* names[] = {"Small", "Medium", "Large"};
                       choice.node()->setText(std::string("Size: ") + names[i]);
                   }),
                   choice})
        .spacing(10);
}
