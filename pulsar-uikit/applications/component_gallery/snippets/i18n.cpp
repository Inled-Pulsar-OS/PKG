#include <uikit/uikit.hpp>
#include <cstdio>
using namespace uikit;

// Widget text translates by itself. tr(), ntr() (plurals), trc() (context) and message() ({placeholders}) cover the
// rest; the result is already translated, so show it with .verbatim().
Element demo() {
    auto count = std::make_shared<int>(1);
    auto plural = Label("").verbatim();
    auto update = [=] {
        char text[128];
        std::snprintf(text, sizeof text, i18n::ntr("%d file selected", "%d files selected", static_cast<unsigned long>(*count)).c_str(), *count);
        plural.node()->setText(text);
    };
    update();
    return VStack({Label("Language: " + (i18n::language().empty() ? std::string("English (the source text)") : i18n::language())).verbatim().secondary(),
                   Label("Welcome").font(TextStyle::Title2),
                   Label(i18n::message("Hello, {name}!", {{"name", "Ada"}})).verbatim(),
                   Label(i18n::trc("verb", "Post") + " / " + i18n::trc("noun", "Post")).verbatim(),
                   HStack({Button(Icon::Minus).onClick([=] { *count = std::max(0, *count - 1); update(); }),
                           Button(Icon::Plus).onClick([=] { ++*count; update(); }), plural})
                       .spacing(8)})
        .spacing(10);
}
