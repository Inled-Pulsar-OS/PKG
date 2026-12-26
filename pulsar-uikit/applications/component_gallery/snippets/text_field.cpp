#include <uikit/uikit.hpp>
using namespace uikit;

// onChange runs on every edit, onSubmit when Enter is pressed.
Element demo() {
    auto echo = Label("Type something").secondary().verbatim();
    return VStack({TextField("Name").onChange([echo](const std::string& s) { echo.node()->setText("You typed: " + s); }),
                   SearchField("Search").onSubmit([echo](const std::string& s) { echo.node()->setText("Search for: " + s); }),
                   TextField("Password").secure(),
                   echo})
        .spacing(10)
        .width(320);
}
