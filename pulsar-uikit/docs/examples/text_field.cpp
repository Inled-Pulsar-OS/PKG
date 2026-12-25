#include <uikit/uikit.hpp>
using namespace uikit;

int main() {
    App app("example-text-field", "es.example.TextField");
    auto& window = app.createWindow({.title = "Text field", .width = 420, .height = 260});
    auto echo = Label("Type something and press Return").secondary().verbatim();
    window.setContent(
        VStack({SearchField("Search"),
                TextField("Name").onChange([echo](const std::string& t) { echo.node()->setText("You typed: " + t); }),
                TextField("Password").secure(),
                TextField("Press Return to submit").onSubmit([echo](const std::string& t) {
                    echo.node()->setText("Submitted: " + t);
                }),
                echo})
            .spacing(10)
            .padding(24));
    return app.run();
}
