#include <doctest/doctest.h>

#include <cmath>
#include <uikit/theme.hpp>

#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <unistd.h>
#include <fstream>
#include <uikit/glass.hpp>

#include "core/glass_internal.hpp"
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
    setenv("UIKIT_LIQUID_GLASS", "on", 1);
    glass::reloadForTesting();
    for (auto appearance : {Appearance::Light, Appearance::Dark}) {
        const auto t = Theme::make(appearance);
        for (auto m : {Material::Sidebar, Material::Titlebar, Material::Popover, Material::Menu, Material::Glass,
                       Material::GlassClear, Material::Knob}) {
            const auto s = t.material(m);
            if (m != Material::Titlebar) {  // the title bar is a flat frosted bar
                CHECK(s.bezelWidth > 0);
                CHECK(s.refraction > 0);
                CHECK(s.rimStrength > 0);
            }
            CHECK(s.dispersion >= 0);
            CHECK(s.dispersion <= 1);
            CHECK(s.rimStrength <= 1);
            CHECK(s.adaptive >= 0);
            CHECK(s.adaptive <= 1);
            CHECK(s.toneHigh > s.toneLow);
            CHECK(s.legibleHigh >= s.legibleLow);
            CHECK(s.interaction == 0);
        }
        // Clear stays clearer than Regular: no tone compression, less blur.
        CHECK(t.material(Material::GlassClear).blurRadius < t.material(Material::Glass).blurRadius);
        CHECK(t.material(Material::GlassClear).adaptive < t.material(Material::Glass).adaptive);
        // Liquid Glass keeps colours: no tone compression.
        CHECK(t.material(Material::Glass).toneLow == 0);
        CHECK(t.material(Material::Glass).toneHigh == 1);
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

TEST_CASE("glass mode parsing") {
    using glass::parseMode;
    CHECK(*parseMode("auto") == GlassMode::Auto);
    CHECK(*parseMode(" ON ") == GlassMode::On);
    CHECK(*parseMode("1") == GlassMode::On);
    CHECK(*parseMode("Off") == GlassMode::Off);
    CHECK(*parseMode("0") == GlassMode::Off);
    CHECK_FALSE(parseMode("maybe").has_value());
    CHECK_FALSE(parseMode("").has_value());
}

TEST_CASE("glass conf parsing and editing") {
    using namespace glass;
    CHECK_FALSE(modeFromConf("").has_value());
    CHECK(*modeFromConf("[uikit]\nliquid-glass=off\n") == GlassMode::Off);
    CHECK(*modeFromConf("a=b\n  liquid-glass = On  \n") == GlassMode::On);
    CHECK_FALSE(modeFromConf("# liquid-glass=off\n; liquid-glass=on\n").has_value());
    CHECK_FALSE(modeFromConf("liquid-glass=banana\n").has_value());
    CHECK(*modeFromConf("liquid-glass=off\nliquid-glass=auto\n") == GlassMode::Auto);  // last wins
    // Editing keeps everything else.
    CHECK(confWithMode("", GlassMode::Off) == "[uikit]\nliquid-glass=off\n");
    CHECK(confWithMode("[other]\nx=1\n", GlassMode::On) == "[other]\nx=1\n\n[uikit]\nliquid-glass=on\n");
    CHECK(confWithMode("[uikit]\nfoo=1\n", GlassMode::Auto) == "[uikit]\nliquid-glass=auto\nfoo=1\n");
    CHECK(confWithMode("[uikit]\nliquid-glass=on\nfoo=1\n", GlassMode::Off) == "[uikit]\nliquid-glass=off\nfoo=1\n");
    CHECK(*modeFromConf(confWithMode("x=1", GlassMode::Off)) == GlassMode::Off);
}

TEST_CASE("glass mode resolution against the desktop") {
    using namespace glass;
    DesktopState plain;  // KDE, tests, bare Wayland
    CHECK(resolve(GlassMode::Auto, plain));
    CHECK(resolve(GlassMode::On, plain));
    CHECK_FALSE(resolve(GlassMode::Off, plain));
    DesktopState gnomeNoExt{true, false, false, true};  // GNOME without the extension's schema: nothing to follow
    CHECK(resolve(GlassMode::Auto, gnomeNoExt));
    DesktopState gnomeOff{true, true, false, true};  // installed but not enabled
    CHECK_FALSE(resolve(GlassMode::Auto, gnomeOff));
    CHECK(resolve(GlassMode::On, gnomeOff));  // an explicit choice always wins
    DesktopState gnomeOn{true, true, true, true};
    CHECK(resolve(GlassMode::Auto, gnomeOn));
    CHECK_FALSE(resolve(GlassMode::Off, gnomeOn));
    DesktopState gnomeNoMenu{true, true, true, false};  // enable-menu-glass = false
    CHECK_FALSE(resolve(GlassMode::Auto, gnomeNoMenu));
    DesktopState notGnome{false, true, true, false};  // schema left behind on another desktop
    CHECK(resolve(GlassMode::Auto, notGnome));
}

TEST_CASE("glass runtime: env wins, conf is read and written, listeners fire") {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("uikit-glass-test-" + std::to_string(::getpid()));
    fs::create_directories(dir);
    setenv("XDG_CONFIG_HOME", dir.c_str(), 1);
    unsetenv("UIKIT_LIQUID_GLASS");
    glass::reloadForTesting();
    CHECK(glassMode() == GlassMode::Auto);
    CHECK(liquidGlassActive());
    int fired = 0;
    const int id = onGlassChanged([&] { ++fired; });
    setGlassMode(GlassMode::Off);
    CHECK(glassMode() == GlassMode::Off);
    CHECK_FALSE(liquidGlassActive());
    CHECK(fired == 1);
    CHECK(*glass::modeFromConf([&] { std::ifstream f(glass::confPath()); std::string s((std::istreambuf_iterator<char>(f)), {}); return s; }()) == GlassMode::Off);
    // The Off material is the classic one: no lens.
    const auto classic = Theme::make(Appearance::Light).material(Material::Glass);
    CHECK(classic.bezelWidth == 0);
    CHECK(classic.refraction == 0);
    CHECK(classic.dispersion == 0);
    CHECK(classic.glow == 0);
    // The environment overrides the file.
    setenv("UIKIT_LIQUID_GLASS", "on", 1);
    glass::reloadForTesting();
    CHECK(glassMode() == GlassMode::On);
    CHECK(liquidGlassActive());
    CHECK(Theme::make(Appearance::Light).material(Material::Glass).bezelWidth > 0);
    setGlassMode(GlassMode::Auto);  // writes the conf; env still wins
    CHECK(liquidGlassActive());
    removeGlassListener(id);
    unsetenv("UIKIT_LIQUID_GLASS");
    unsetenv("XDG_CONFIG_HOME");
    fs::remove_all(dir);
    glass::reloadForTesting();
}
