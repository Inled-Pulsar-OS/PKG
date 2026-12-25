#pragma once

// A small macOS-style spinner (twelve fading spokes) for the Quick Look preview, which draws itself instead of
// using widgets. The caller keeps requesting animation frames while something is loading.

#include <uikit/uikit.hpp>

namespace finder {

/// `time` is the widget's now(); the head of the spinner advances 12 spokes per second.
void drawSpinner(uikit::Painter& p, uikit::Point center, float radius, const uikit::Color& color, double time);

}  // namespace finder
