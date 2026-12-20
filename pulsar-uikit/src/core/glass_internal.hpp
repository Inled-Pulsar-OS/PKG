#pragma once

#include <functional>

#include "glass_logic.hpp"

namespace uikit::glass {

/// Starts/stops the thread that watches uikit.conf and the desktop (needs GIO; no-ops without it). Called by App.
void startWatching();
void stopWatching();
/// Where changes are delivered: App sets this to its thread-safe post(). Without one listeners run on the caller.
void setPoster(std::function<void(std::function<void()>)> poster);

/// Tests: forget cached state, re-read env/conf and (optionally) pretend the desktop is `fake`.
void reloadForTesting(const DesktopState* fake = nullptr);
/// Path of uikit.conf.
std::string confPath();

}  // namespace uikit::glass
