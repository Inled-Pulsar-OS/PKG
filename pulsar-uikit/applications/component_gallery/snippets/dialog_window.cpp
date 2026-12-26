#include <uikit/uikit.hpp>
using namespace uikit;

// A dialog window has no title bar: you provide the buttons, and close() ends it.
Element demo() {
    auto answer = Label("No answer yet").secondary();

    auto ask = [answer] {
        auto& d = App::current().createWindow(
            {.title = "Question", .width = 320, .height = 150, .resizable = false, .dialog = true});
        auto reply = [&d, answer](const char* text) {
            answer.node()->setText(text);
            d.close();
        };
        d.setContent(VStack({Label("Delete this document?").font(TextStyle::Headline),
                             Label("You can not undo this.").secondary(),
                             HStack({Spacer(), Button("Cancel").onClick([=] { reply("Cancelled"); }),
                                     Button("Delete").style(ButtonStyle::Destructive).onClick([=] { reply("Deleted"); })})
                                 .spacing(8)})
                         .spacing(10)
                         .padding(20));
    };
    return VStack({Button("Ask a question…").onClick(ask), answer}).spacing(12);
}
