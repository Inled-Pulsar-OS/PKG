// Jelly (elastic control deformation): settings, per-widget resolution, reduce-motion and the spring maths.
// Pure logic and widget state only - nothing here opens a window.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unistd.h>

#include <uikit/uikit.hpp>

#include "core/glass_internal.hpp"
#include "core/motion_internal.hpp"
#include "core/motion_logic.hpp"
#include "test_support.hpp"

using namespace uikit;
using namespace uikit::motion;

namespace {
/// Runs a block with a private config dir, no jelly env overrides and the desktop's animations on/off.
struct JellyEnv {
    std::filesystem::path dir;
    explicit JellyEnv(bool systemAnimations = true) {
        dir = std::filesystem::temp_directory_path() / ("uikit-jelly-test-" + std::to_string(::getpid()));
        std::filesystem::create_directories(dir);
        setenv("XDG_CONFIG_HOME", dir.c_str(), 1);
        unsetenv("UIKIT_JELLY");
        unsetenv("UIKIT_JELLY_INTENSITY");
        unsetenv("UIKIT_REDUCE_MOTION");
        std::filesystem::remove_all(dir / "pulsar");
        reloadForTesting(systemAnimations);
    }
    ~JellyEnv() {
        unsetenv("UIKIT_JELLY");
        unsetenv("UIKIT_JELLY_INTENSITY");
        unsetenv("UIKIT_REDUCE_MOTION");
        reloadForTesting(std::nullopt);
        std::filesystem::remove_all(dir);
    }
};

/// Steps `j` at 60 Hz for up to `seconds`; returns how long it took to settle (or `seconds`).
float settleTime(detail::JellyDeform& j, float seconds = 3.0f) {
    const float dt = 1.0f / 60.0f;
    float t = 0;
    for (; t < seconds; t += dt) {
        j.step(dt);
        if (j.settled()) return t;
    }
    return t;
}
}  // namespace

TEST_CASE("jelly parsing: on/off, intensity (clamped, decimal comma), conf read and write") {
    CHECK(parseOnOff(" On ") == true);
    CHECK(parseOnOff("0") == false);
    CHECK(parseOnOff("FALSE") == false);
    CHECK_FALSE(parseOnOff("maybe").has_value());
    CHECK(*parseIntensity("0.8") == doctest::Approx(0.8f));
    CHECK(*parseIntensity("0,8") == doctest::Approx(0.8f));
    CHECK(*parseIntensity("9") == doctest::Approx(1.5f));
    CHECK(*parseIntensity("-2") == doctest::Approx(0.0f));
    CHECK_FALSE(parseIntensity("fast").has_value());
    CHECK_FALSE(parseIntensity("1.0x").has_value());
    CHECK_FALSE(parseIntensity("").has_value());
    CHECK_FALSE(parseIntensity("nan").has_value());
    CHECK(formatIntensity(0.8f) == "0.80");
    CHECK(formatIntensity(1.5f) == "1.50");

    const std::string conf = "# comment\n[uikit]\nliquid-glass=off\n; x\nJelly = OFF\njelly-intensity=0.5\n";
    CHECK(*confValue(conf, "jelly") == "OFF");
    CHECK(*confValue(conf, "jelly-intensity") == "0.5");
    CHECK_FALSE(confValue(conf, "missing").has_value());
    // Editing keeps everything else and never duplicates the key.
    const std::string edited = confWith(conf, "jelly", "on");
    CHECK(*confValue(edited, "jelly") == "on");
    CHECK(*confValue(edited, "liquid-glass") == "off");
    CHECK(*confValue(edited, "jelly-intensity") == "0.5");
    CHECK(edited.find("# comment") != std::string::npos);
    CHECK(confWith("", "jelly", "off") == "[uikit]\njelly=off\n");
    CHECK(confWith("[uikit]\nliquid-glass=on\n", "jelly", "off") == "[uikit]\njelly=off\nliquid-glass=on\n");
}

TEST_CASE("jelly resolution: env over conf over default, reduce motion from the desktop or the env") {
    Inputs in;
    CHECK(resolve(in).enabled);
    CHECK(resolve(in).intensity == 1.0f);
    CHECK_FALSE(resolve(in).reducedMotion);
    in.confJelly = false;
    CHECK_FALSE(resolve(in).enabled);
    in.envJelly = true;
    CHECK(resolve(in).enabled);  // the environment wins
    in.confIntensity = 0.4f;
    CHECK(resolve(in).intensity == doctest::Approx(0.4f));
    in.envIntensity = 1.2f;
    CHECK(resolve(in).intensity == doctest::Approx(1.2f));
    in.systemAnimations = false;  // GNOME "enable-animations" off
    CHECK(resolve(in).reducedMotion);
    in.envReduceMotion = false;   // explicit override, e.g. for tests
    CHECK_FALSE(resolve(in).reducedMotion);
}

TEST_CASE("jelly runtime: defaults, conf written and re-read, env wins, reduce motion switches it off") {
    JellyEnv env;
    CHECK(jellyMode() == JellyMode::On);
    CHECK(jellyIntensity() == doctest::Approx(1.0f));
    CHECK(jellyActive());
    CHECK_FALSE(reducedMotion());

    setJellyMode(JellyMode::Off);
    CHECK(jellyMode() == JellyMode::Off);
    CHECK_FALSE(jellyActive());
    setJellyMode(JellyMode::On);
    setJellyIntensity(0.6f);
    CHECK(jellyIntensity() == doctest::Approx(0.6f));
    setJellyIntensity(7.0f);  // clamped
    CHECK(jellyIntensity() == doctest::Approx(1.5f));
    {
        std::ifstream f(glass::confPath());
        const std::string text((std::istreambuf_iterator<char>(f)), {});
        CHECK(*confValue(text, "jelly") == "on");
        CHECK(*confValue(text, "jelly-intensity") == "1.50");
    }
    setJellyIntensity(0.0f);
    CHECK_FALSE(jellyActive());  // intensity 0 is flat
    setJellyIntensity(1.0f);

    // Environment beats the file.
    setenv("UIKIT_JELLY", "off", 1);
    reloadFromConf();
    CHECK(jellyMode() == JellyMode::Off);
    unsetenv("UIKIT_JELLY");
    reloadFromConf();
    CHECK(jellyMode() == JellyMode::On);

    // The desktop asks for less motion.
    setSystemAnimations(false);
    CHECK(reducedMotion());
    CHECK_FALSE(jellyActive());
    setSystemAnimations(true);
    CHECK_FALSE(reducedMotion());
    CHECK(jellyActive());
}

TEST_CASE("jelly: reduce motion from the desktop is honoured at startup") {
    JellyEnv env(/*systemAnimations=*/false);
    CHECK(reducedMotion());
    CHECK_FALSE(jellyActive());
    // Not even an explicit per-widget opt-in overrides it.
    auto b = std::make_shared<ButtonView>("OK");
    b->setJelly(true);
    CHECK(b->jellyAmount() == 0.0f);
    CHECK_FALSE(b->jellyEnabled());
}

TEST_CASE("jelly per widget: override, inheritance from containers, intensity") {
    JellyEnv env;
    auto a = std::make_shared<ButtonView>("A");
    auto b = std::make_shared<ButtonView>("B");
    auto stack = std::make_shared<StackView>(Axis::Vertical);
    stack->addChild(a);
    stack->addChild(b);
    CHECK(a->jellyAmount() == doctest::Approx(1.0f));  // follows the global setting

    stack->setJelly(false);  // a container switches off everything inside
    CHECK(a->jellyAmount() == 0.0f);
    CHECK(b->jellyAmount() == 0.0f);
    b->setJelly(true);  // a widget overrides its container
    CHECK(a->jellyAmount() == 0.0f);
    CHECK(b->jellyAmount() == doctest::Approx(1.0f));
    b->setJellyIntensity(0.5f);
    CHECK(b->jellyAmount() == doctest::Approx(0.5f));
    b->setJellyIntensity(9.0f);  // clamped
    CHECK(b->jellyAmount() == doctest::Approx(1.5f));
    b->setJellyIntensity(0.0f);
    CHECK_FALSE(b->jellyEnabled());
    b->setJelly(std::nullopt);
    b->setJellyIntensity(std::nullopt);
    CHECK(b->jellyAmount() == 0.0f);  // back to following the container

    // Global off: only an explicit opt-in deforms.
    stack->setJelly(std::nullopt);
    setJellyMode(JellyMode::Off);
    CHECK(a->jellyAmount() == 0.0f);
    a->setJelly(true);
    CHECK(a->jellyAmount() == doctest::Approx(1.0f));
    setJellyMode(JellyMode::On);

    // The fluent API on handles.
    auto handle = Button("Save").jelly(false).jellyIntensity(0.7f);
    CHECK(handle->jellyAmount() == 0.0f);
    auto on = Button("Save").jelly().jellyIntensity(0.7f);
    CHECK(on->jellyAmount() == doctest::Approx(0.7f));
}

TEST_CASE("jelly spring: press squashes, release overshoots and settles, nothing moves at rest") {
    detail::JellyDeform j;
    CHECK(j.settled());
    CHECK_FALSE(j.active());
    CHECK(j.affine({0, 0, 100, 30}).isIdentity());

    j.pull(0.93f, 0.93f, 1100.0f, 20.0f);  // button press
    CHECK_FALSE(j.settled());
    float minX = 2;
    for (int i = 0; i < 60; ++i) {
        j.step(1.0f / 60.0f);
        minX = std::min(minX, j.x);
    }
    CHECK(j.x == doctest::Approx(0.93f).epsilon(0.02));
    CHECK(minX >= 0.85f);
    CHECK(j.settled());  // held: it reaches the target and stops

    j.pull(1.0f, 1.0f, 520.0f, 12.0f);  // release
    float maxX = 0;
    for (int i = 0; i < 90; ++i) {
        j.step(1.0f / 60.0f);
        maxX = std::max(maxX, j.x);
    }
    CHECK(maxX > 1.0f);   // a little overshoot: the jelly wobble
    CHECK(maxX < 1.12f);  // bounded
    CHECK(j.settled());
    CHECK_FALSE(j.active());
    CHECK(j.affine({0, 0, 100, 30}).isIdentity());
    CHECK(settleTime(j) == 0.0f);  // a settled spring needs no more frames
}

TEST_CASE("jelly spring: settles within two seconds for every gesture the widgets use") {
    struct Gesture {
        float sx, sy, k, c;
    };
    // button press, button release, switch press, switch release, traffic-light press/release, drag end
    const Gesture gestures[] = {{0.93f, 0.93f, 1100, 20}, {1, 1, 520, 12},  {1.20f, 1.32f, 700, 8},
                                {1, 1, 620, 11},          {1.12f, 1.12f, 950, 18}, {1, 1, 300, 8}};
    for (const auto& g : gestures) {
        detail::JellyDeform j;
        j.pull(g.sx, g.sy, g.k, g.c);
        const float t = settleTime(j);
        INFO("k=" << g.k << " c=" << g.c << " settled after " << t << " s");
        CHECK(t < 2.0f);  // the loosest one (drag release, 300/8) wobbles for about 1.5 s by design
        CHECK(std::isfinite(j.x));
        CHECK(std::isfinite(j.y));
    }
    // A huge frame (system suspended, window hidden) must not blow the integration up.
    detail::JellyDeform j;
    j.pull(1.20f, 1.32f, 700, 8);
    j.step(5.0f);
    CHECK(std::isfinite(j.x));
    CHECK(j.x <= 2.8f);
    CHECK(j.x >= 0.3f);
}

TEST_CASE("jelly intensity scales every deformation and zero is perfectly flat") {
    detail::JellyDeform full, half, strong, flat;
    half.setAmount(0.5f);
    strong.setAmount(1.5f);
    flat.setAmount(0.0f);
    for (auto* j : {&full, &half, &strong, &flat}) {
        j->pull(0.93f, 0.93f, 1100, 20);
        settleTime(*j);
    }
    CHECK(full.x == doctest::Approx(0.93f).epsilon(0.02));
    CHECK(1.0f - half.x == doctest::Approx((1.0f - full.x) * 0.5f).epsilon(0.1));
    CHECK(1.0f - strong.x == doctest::Approx((1.0f - full.x) * 1.5f).epsilon(0.1));
    CHECK(flat.x == 1.0f);
    CHECK_FALSE(flat.active());
    CHECK(flat.affine({0, 0, 100, 30}).isIdentity());
    // A drag at zero intensity neither stretches nor slides.
    flat.pullDir(1.2f, 0.9f, 0.7f, 6.0f, 0.2f, 0.5f, 300, 26);
    settleTime(flat);
    CHECK(flat.affine({0, 0, 100, 30}).isIdentity());
    // The amount is clamped.
    detail::JellyDeform c;
    c.setAmount(99.0f);
    CHECK(c.amount == doctest::Approx(1.5f));
    c.setAmount(-3.0f);
    CHECK(c.amount == 0.0f);
}

TEST_CASE("jelly spring: the render transform is area-bounded and keeps the anchor fixed") {
    detail::JellyDeform j;
    j.pullDir(1.12f, 0.92f, 0.0f, 0.0f, 1.0f, 0.5f, 300, 26);  // stretched to the right, anchored on the right rim
    const Rect frame{10, 10, 80, 30};
    const Affine2D xf = j.affine(frame);
    CHECK_FALSE(xf.isIdentity());
    const Point anchor = xf.apply({frame.right(), frame.center().y});
    CHECK(anchor.x == doctest::Approx(frame.right()).epsilon(0.01));  // the pivot does not move
    const Point far = xf.apply({frame.left(), frame.center().y});
    CHECK(far.x < frame.left());  // the opposite side moved away: the shape stretched
    CHECK((frame.right() - far.x) / frame.width < 1.27f);  // render clamp
}

TEST_CASE("jelly: bouncy transitions are only used while jelly is on") {
    struct CheckProbe : CheckboxView {
        using CheckboxView::CheckboxView;
        using CheckboxView::transition;
    };
    {
        JellyEnv env;
        auto cb = std::make_shared<CheckProbe>("x", false);
        CHECK(cb->transition().curve == Curve::Bouncy);
        cb->setJelly(false);
        CHECK(cb->transition().curve == Curve::EaseOut);
    }
    {
        JellyEnv env(/*systemAnimations=*/false);  // reduce motion: no overshoot anywhere
        auto cb = std::make_shared<CheckProbe>("x", false);
        CHECK(cb->transition().curve == Curve::EaseOut);
    }
}

TEST_CASE("jelly widgets: a press, drag and release leave the control idle (no pending frames)") {
    JellyEnv env;
    test::TestHost host;
    auto button = std::make_shared<ButtonView>("OK");
    host.attach(button, {120, 30});
    const int before = host.redraws;
    PointerEvent e{{20, 15}, MouseButton::Left, 1, Modifiers::None};
    host.dispatcher.pointerMove(e);
    host.dispatcher.pointerDown(e);
    PointerEvent far = e;
    far.position = {90, 15};
    host.dispatcher.pointerMove(far);  // elastic drag
    host.dispatcher.pointerUp(far);
    CHECK(host.redraws > before);  // it asked to repaint ...
    // ... and a repaint with nothing changing asks for nothing more: invalidate() is a one-shot request.
    const int settled = host.redraws;
    host.clock += 5.0;
    CHECK(host.redraws == settled);
}
