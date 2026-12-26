#pragma once

#include <functional>

namespace uikit {

/// "Jelly": the elastic, gelatin-like deformation of controls (buttons squash under the pointer, switches
/// swell and stretch while dragged, sliders grow a glass capsule, the window's traffic lights stretch towards
/// the pointer and spring back). Designed by Angelo Mario Pavia for the Pulsar OS GTK theme (pulsaros-gtk-jelly)
/// and ported to uikit; see docs/jelly.md.
///
/// The effect costs nothing at rest: widgets only ask for frames while a spring is still moving, and they stop
/// the moment it settles.
///
/// Three things decide whether a widget deforms, in this order:
///   1. The desktop's "reduce motion" preference always wins (reducedMotion()): no deformation, no bounce.
///   2. A per-widget override: `Button("OK").jelly(false)`, or `.jelly(true)` to force it on a widget (and the
///      widgets inside a container) while the global switch is off.
///   3. The global setting: jellyMode() / jellyIntensity(), from the environment or uikit.conf.
enum class JellyMode {
    On,   ///< controls deform (the default)
    Off,  ///< flat controls, no bounce
};

/// The effective global mode: `UIKIT_JELLY` (on|off|1|0) if set, otherwise `jelly=` in
/// `~/.config/pulsar/uikit.conf`, otherwise On.
JellyMode jellyMode();

/// Stores the choice in `~/.config/pulsar/uikit.conf` (`jelly=on|off`). Running uikit apps pick it up on the next
/// interaction without restarting. `UIKIT_JELLY`, when set, still takes precedence.
void setJellyMode(JellyMode mode);

/// How strongly controls deform: 0 = not at all, 1 = the designed amount (default), up to 1.5 = extra gelatin.
/// `UIKIT_JELLY_INTENSITY` or `jelly-intensity=` in uikit.conf.
float jellyIntensity();
void setJellyIntensity(float intensity);

/// True when the desktop asks for less motion (GNOME "enable-animations" off, or `UIKIT_REDUCE_MOTION=1`).
/// Applications with their own animations should honour it too.
bool reducedMotion();

/// The global state resolved: jellyMode() is On, the intensity is above zero and motion is not reduced.
bool jellyActive();

}  // namespace uikit
