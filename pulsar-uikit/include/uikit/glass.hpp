#pragma once

#include <functional>

namespace uikit {

/// Whether materials are drawn as Liquid Glass (lens, rim light, dispersion) or in the classic look
/// (plain translucent blur + tint, what uikit 0.3 drew). See docs/liquid-glass.md.
enum class GlassMode {
    Auto,  ///< follow the desktop: on, unless the Pulsar glass shell extension is installed but disabled
    On,
    Off,
};

/// The effective choice: `UIKIT_LIQUID_GLASS` (auto|on|off|1|0) if set, otherwise `liquid-glass=` in
/// `~/.config/pulsar/uikit.conf`, otherwise Auto.
GlassMode glassMode();

/// Stores the user's choice in `~/.config/pulsar/uikit.conf`. Every running uikit app notices the change
/// and repaints without restarting. `UIKIT_LIQUID_GLASS`, when set, still takes precedence.
void setGlassMode(GlassMode mode);

/// The resolved state: true when materials should be drawn as Liquid Glass.
bool liquidGlassActive();

/// Registers `fn` to run on the UI thread after the resolved state or the mode changed (conf file edited, desktop
/// extension toggled, setGlassMode()). Returns an id for removeGlassListener().
int onGlassChanged(std::function<void()> fn);
void removeGlassListener(int id);

}  // namespace uikit
