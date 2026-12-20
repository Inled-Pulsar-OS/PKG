#include <doctest/doctest.h>

#include <cmath>
#include <uikit/theme.hpp>

#include "render/glass_math.hpp"

using namespace uikit;
using namespace uikit::render;

TEST_CASE("glass lens profile: strongest at the rim, zero past the bezel, monotonic and finite") {
    for (float bezel : {0.5f, 4.0f, 14.0f, 40.0f, 300.0f}) {
        CHECK(glassLens(0.0f, bezel) == doctest::Approx(1.0f).epsilon(0.02));
        CHECK(glassLens(bezel, bezel) == 0.0f);
        CHECK(glassLens(bezel * 3, bezel) == 0.0f);
        CHECK(glassLens(-1.0f, bezel) <= 1.0001f);  // outside the outline: clamped to the rim value
        float previous = 2.0f;
        for (int i = 0; i <= 200; ++i) {
            const float v = glassLens(bezel * static_cast<float>(i) / 200.0f, bezel);
            CHECK(std::isfinite(v));
            CHECK(v >= 0.0f);
            CHECK(v <= previous + 1e-4f);
            previous = v;
        }
    }
    CHECK(glassLens(1.0f, 0.0f) == 0.0f);  // bezel 0 = flat material
}

TEST_CASE("glass lens geometry is stable for capsules and circles") {
    CHECK(effectiveBezel(100, 40, 15) == 15);  // never wider than the smaller half side
    CHECK(effectiveBezel(10, 40, 15) == 10);
    CHECK(effectiveBezel(-3, 40, 15) == 0);
    CHECK(lensRadius(2, 14, 100, 60) == 14);   // radius raised to the bezel ...
    CHECK(lensRadius(80, 14, 100, 60) == 60);  // ... but never past the smaller half side
}

TEST_CASE("glass displacement has no crease across corner diagonals") {
    // Small corner radius, wide bezel: the old exact-SDF normal flipped between axes along the diagonal.
    const float hw = 120, hh = 70, radius = 4, bezel = 18, refraction = 14;
    float worst = 0;
    for (float t = 0.5f; t < 18.0f; t += 0.25f) {
        // Two points mirrored about the corner diagonal (inside the bezel zone).
        const float x0 = hw - t, y0 = hh - t - 1.0f;  // slightly off the diagonal
        const float x1 = hw - t - 1.0f, y1 = hh - t;
        const LensVec a = lensShift(x0, y0, hw, hh, radius, refraction, bezel);
        const LensVec b = lensShift(x1, y1, hw, hh, radius, refraction, bezel);
        worst = std::max(worst, std::hypot(a.x - b.x, a.y - b.y));
    }
    CHECK(worst < 3.0f);  // neighbouring pixels differ by a couple of pixels at most, never by the full 14
    // The displacement never exceeds the requested refraction.
    for (float x = -hw; x <= hw; x += 3)
        for (float y = -hh; y <= hh; y += 3) {
            const LensVec v = lensShift(x, y, hw, hh, 30, refraction, bezel);
            CHECK(std::hypot(v.x, v.y) <= refraction + 1e-3f);
        }
    // Capsule: the displacement dies out smoothly at the centre line.
    const LensVec mid = lensShift(0, 0, 60, 20, 20, refraction, 100);
    CHECK(std::hypot(mid.x, mid.y) < 0.01f);
    const LensVec rim = lensShift(0, 19.5f, 60, 20, 20, refraction, 100);
    CHECK(rim.y < -0.5f * refraction);  // at the bottom rim the image is pulled upwards (inwards)
}

TEST_CASE("glass blur footprint covers the displaced samples") {
    MaterialStyle s;
    s.refraction = 10;
    s.dispersion = 0.4f;
    s.magnify = 0.05f;
    const float footprint = lensFootprint(s.refraction, s.dispersion, s.magnify, 100, 40);
    CHECK(footprint >= 10 * 1.2f);                                // red channel bends 20 % more
    CHECK(footprint >= 0.05f * std::hypot(100.0f, 40.0f));        // plus the zoom at the farthest corner
    s.interaction = 1;
    CHECK(interactionRefraction(s) == doctest::Approx(13.0f));
    CHECK(interactionBezel(s) == 0.0f);
}

TEST_CASE("stock materials: new fields are sane in both appearances") {
    for (auto appearance : {Appearance::Light, Appearance::Dark}) {
        const auto t = Theme::make(appearance);
        for (auto m : {Material::Sidebar, Material::Titlebar, Material::Popover, Material::Menu, Material::Glass,
                       Material::GlassClear, Material::Knob}) {
            const auto s = t.material(m);
            CHECK(s.bezelWidth > 0);
            CHECK(s.refraction > 0);
            CHECK(s.dispersion >= 0);
            CHECK(s.dispersion <= 1);
            CHECK(s.rimStrength > 0);
            CHECK(s.rimStrength <= 1);
            CHECK(s.adaptive >= 0);
            CHECK(s.adaptive <= 1);
            CHECK(s.toneHigh > s.toneLow);
            CHECK(s.interaction == 0);
        }
        // Clear stays clearer than Regular: no tone compression, less blur.
        CHECK(t.material(Material::GlassClear).blurRadius < t.material(Material::Glass).blurRadius);
        CHECK(t.material(Material::GlassClear).toneLow < t.material(Material::Glass).toneLow);
        CHECK(t.material(Material::Titlebar).shadowOpacity == 0);
        CHECK(t.material(Material::Glass).shadowOpacity > 0);
    }
    // Light-mode rim is not weaker than dark-mode rim on pale backdrops.
    CHECK(Theme::make(Appearance::Light).material(Material::Glass).rimStrength >=
          Theme::make(Appearance::Dark).material(Material::Glass).rimStrength);
    // A hand-built MaterialStyle keeps its pre-0.4 look.
    MaterialStyle plain;
    CHECK(plain.dispersion == 0);
    CHECK(plain.magnify == 0);
    CHECK(plain.glow == 0);
    CHECK(plain.adaptive == 0);
    CHECK(plain.dim == 0);
    CHECK(plain.shadowOpacity == 0);
}
