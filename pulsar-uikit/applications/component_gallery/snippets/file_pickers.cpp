#include <uikit/uikit.hpp>
using namespace uikit;

// Native dialogs; the callback gets the chosen paths (empty when cancelled).
Element demo() {
    auto chosen = Label("Nothing chosen yet").secondary().verbatim();
    auto show = [chosen](std::vector<std::string> paths) {
        chosen.node()->setText(paths.empty() ? "Cancelled" : std::to_string(paths.size()) + " chosen: " + paths.front());
    };
    auto images = [show] {
        App::current().openFiles({{"Images", "png;jpg;jpeg"}, {"All files", "*"}}, true, show);
    };
    auto folder = [show] { App::current().openFolder(show); };
    return VStack({HStack({Button("Choose images…").onClick(images), Button("Choose a folder…").onClick(folder)}).spacing(8),
                   chosen})
        .spacing(12);
}
