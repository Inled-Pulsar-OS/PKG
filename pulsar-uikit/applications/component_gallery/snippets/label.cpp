#include <uikit/uikit.hpp>
using namespace uikit;

// Text styles, colour roles and weights; text wraps to the width it is given.
Element demo() {
    return VStack({Label("Large title").font(TextStyle::LargeTitle),
                   Label("Headline").font(TextStyle::Headline),
                   Label("Body text is the default and wraps to the width it is offered, so long paragraphs just work."),
                   Label("Secondary").secondary(),
                   Label("Accent bold").color(LabelColor::Accent).weight(FontWeight::Bold),
                   Label("Typed by the user or a file name? Use .verbatim() so it is never translated.").verbatim().tertiary()})
        .spacing(8)
        .fillWidth();
}
