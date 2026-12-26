#pragma once

#include <optional>

namespace uikit::motion {

/// Re-reads the environment and uikit.conf (the conf watcher calls this when the file changes).
void reloadFromConf();
/// The desktop's "enable-animations" changed (watcher thread).
void setSystemAnimations(bool enabled);
/// Reads `enable-animations` once; false when it is off. True without GIO or the schema.
bool readSystemAnimations();

/// Writes `jelly=` / `jelly-intensity=` into uikit.conf and reloads (the public setters).
void writeJellyConf(bool on);
void writeJellyIntensityConf(float intensity);

/// Tests: forget cached state, re-read env/conf and pretend the desktop's animations setting is `fake`.
void reloadForTesting(std::optional<bool> fakeSystemAnimations = std::nullopt);

}  // namespace uikit::motion
