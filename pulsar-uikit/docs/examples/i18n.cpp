#include <uikit/uikit.hpp>
#include <cstdio>
using namespace uikit;

int main() {
    App app("example-i18n", "es.example.I18n");
    i18n::addDomain("example-i18n");          // before the first widget is created
    auto& window = app.createWindow({.title = i18n::tr("Translated window"), .width = 420, .height = 280});

    const int files = 3;
    char count[128];                          // ntr() picks the plural form; you fill in the number
    std::snprintf(count, sizeof count, i18n::ntr("%d file selected", "%d files selected", files).c_str(), files);

    window.setContent(
        VStack({Label("Welcome").font(TextStyle::Title1),                       // widget text translates by itself
                Label("Open a document to start.").secondary().lineLimit(2),
                Button("Open…").style(ButtonStyle::Prominent),
                Label(count).verbatim(),                                         // already translated: .verbatim()
                Label(i18n::message("Hello, {name}!", {{"name", "Ada"}})).verbatim(),   // named placeholders
                Label(i18n::trc("verb", "Post") + " / " + i18n::trc("noun", "Post")).verbatim()})  // same word, two meanings
            .spacing(10)
            .padding(24));
    return app.run();
}
