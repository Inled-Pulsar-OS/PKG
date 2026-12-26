#include <uikit/uikit.hpp>
using namespace uikit;

// Grouped settings: sections of rows with a title, optional subtitle and a trailing control.
Element demo() {
    return Form({FormSection("Network",
                             {FormRow("Wi-Fi", Toggle("", true)),
                              FormRow("Hotspot", Toggle(), "Share this connection with other devices")},
                             "Changes apply immediately."),
                 FormSection("Display",
                             {FormRow("Brightness", Slider(0.6f).width(160)),
                              FormRow("Resolution", Picker({"1920 x 1080", "2560 x 1440"}, 0))})})
        .fillWidth();
}
