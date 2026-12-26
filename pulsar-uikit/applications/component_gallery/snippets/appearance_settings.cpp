#include <uikit/uikit.hpp>
using namespace uikit;

// Ready-made: appearance (automatic, light, dark) and accent colour. Both save the choice for you.
Element demo() {
    App& app = App::current();
    return VStack({Form({AppearanceSettings(app)}),
                   HStack({VStack({Label("AppearancePicker").font(TextStyle::Footnote).secondary(), AppearancePicker(app)}).spacing(6),
                           VStack({Label("AccentPicker").font(TextStyle::Footnote).secondary(), AccentPicker(app)}).spacing(6)})
                       .spacing(30)})
        .spacing(16)
        .fillWidth();
}
