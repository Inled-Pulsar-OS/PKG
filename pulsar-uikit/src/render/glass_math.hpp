#pragma once

#include <algorithm>
#include <cmath>

#include "uikit/theme.hpp"

// CPU side of the Liquid Glass lens. glassLens() mirrors the GLSL function of the same name in
// shaders/ui.frag (keep them in sync); lensFootprint() is what Renderer2D uses to size the blur region so the
// displaced samples never read outside it. tests/test_glass.cpp checks the invariants the shader relies on.
namespace uikit::render {

/// Normalised refraction through a convex squircle bezel (n = 1.5, Snell's law). `depth` is the distance
/// inside the outline and `bezel` the lens width, both in the same unit. Returns 0..1: 1 at the rim, 0 at depth >= bezel.
inline float glassLens(float depth, float bezel) {
    if (bezel <= 0.0f || depth >= bezel) return 0.0f;
    const float u = 1.0f - std::clamp(depth / bezel, 0.0f, 1.0f);
    const float v = std::max(1.0f - u * u * u * u, 0.0f);
    const float a = std::sqrt(v * std::sqrt(v));
    const float b = u * u * u;
    const float n = std::max(std::hypot(a, b), 0.0001f);
    const float sn = b / n, cs = a / n;
    const float st = sn / 1.5f, ct = std::sqrt(std::max(1.0f - st * st, 0.0f));
    return (sn * ct - cs * st) / std::max(cs * ct + sn * st, 0.0001f) / 1.118034f;
}

/// Bezel width actually used for a shape with the given half extents: never wider than the smaller half-side, so
/// capsules and circles stay stable (the profile reaches zero exactly at the centre line).
inline float effectiveBezel(float bezel, float halfWidth, float halfHeight) {
    return std::clamp(bezel, 0.0f, std::min(halfWidth, halfHeight));
}

/// Corner radius used for the lens geometry: at least the bezel, so iso-depth lines are circular arcs.
inline float lensRadius(float radius, float bezel, float halfWidth, float halfHeight) {
    return std::min(std::max(radius, bezel), std::min(halfWidth, halfHeight));
}

/// How far (in the same unit as the inputs) the shader may read beyond the shape: the rim displacement, widened by
/// chromatic dispersion, plus the interior magnification evaluated at the farthest corner.
inline float lensFootprint(float refraction, float dispersion, float magnify, float halfWidth, float halfHeight) {
    const float rim = std::max(0.0f, refraction) * (1.0f + std::max(0.0f, dispersion) * 0.5f);
    const float zoom = std::max(0.0f, magnify) * std::hypot(halfWidth, halfHeight);
    return rim + zoom;
}

struct LensVec {
    float x = 0, y = 0;
};

/// Rim displacement (the shader's `-normal * refraction * glassLens(depth, bezel)` term) at `p`, relative to the shape
/// centre, for a shape with half extents (hw, hh) and one corner radius. Y grows downwards like the screen.
inline LensVec lensShift(float px, float py, float hw, float hh, float radius, float refraction, float bezelWidth) {
    const float bezel = effectiveBezel(bezelWidth, hw, hh);
    const float r = lensRadius(radius, bezel, hw, hh);
    const float qx = std::abs(px) - hw + r, qy = std::abs(py) - hh + r;
    const float cx = std::max(qx, 0.0f), cy = std::max(qy, 0.0f);
    const float sdf = std::min(std::max(qx, qy), 0.0f) + std::hypot(cx, cy) - r;
    const float depth = std::max(-sdf, 0.0f);
    float nx = 0, ny = 0;
    const float sx = px < 0 ? -1.0f : 1.0f, sy = py < 0 ? -1.0f : 1.0f;
    if (cx * cx + cy * cy > 0.0001f) {
        const float n = std::hypot(cx, cy);
        nx = sx * cx / n;
        ny = sy * cy / n;
    } else if (qx > qy) {
        nx = sx;
    } else {
        ny = sy;
    }
    const float d = refraction * glassLens(depth, bezel);
    return {-nx * d, -ny * d};
}

/// Interaction (0..1) makes the lens a little stronger: 1 -> +30 % displacement, +15 % bezel.
inline float interactionRefraction(const MaterialStyle& s) {
    return s.refraction * (1.0f + 0.3f * std::clamp(s.interaction, 0.0f, 1.0f));
}
inline float interactionBezel(const MaterialStyle& s) {
    return s.bezelWidth * (1.0f + 0.15f * std::clamp(s.interaction, 0.0f, 1.0f));
}

}  // namespace uikit::render
