#include <uikit/uikit.hpp>
using namespace uikit;

// Ten semantic text styles; theme().font(style) gives the Font if you need to draw text yourself.
Element demo() {
    return VStack({Label("Large Title").font(TextStyle::LargeTitle), Label("Title 1").font(TextStyle::Title1),
                   Label("Title 2").font(TextStyle::Title2), Label("Title 3").font(TextStyle::Title3),
                   Label("Headline").font(TextStyle::Headline), Label("Body").font(TextStyle::Body),
                   Label("Callout").font(TextStyle::Callout), Label("Subheadline").font(TextStyle::Subheadline),
                   Label("Footnote").font(TextStyle::Footnote), Label("Caption").font(TextStyle::Caption)})
        .spacing(4);
}
