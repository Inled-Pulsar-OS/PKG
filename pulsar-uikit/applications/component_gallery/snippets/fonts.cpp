#include <uikit/uikit.hpp>
using namespace uikit;

// Inter is built in; other families come from the desktop (fontconfig patterns) or from files.
Element demo() {
    const Font body = theme().font(TextStyle::Title3);
    Font mono = body;
    if (auto family = systemFontFamily("monospace")) mono = body.withFamily(*family);
    return VStack({Label("Bold and italic Inter").font(body.withWeight(FontWeight::Bold).withItalic()),
                   Label("let answer = 42;  // monospace from the desktop").verbatim().font(mono),
                   Label("Custom size 28").font(body.withSize(28)),
                   // Characters Inter lacks (CJK, Arabic...) fall back to installed fonts; addFallbackFontFamily() adds more.
                   Label("Ελληνικά · Русский · Türkçe · Tiếng Việt").font(body)})
        .spacing(8);
}
