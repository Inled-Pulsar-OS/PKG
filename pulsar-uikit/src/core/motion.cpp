// Jelly settings: user choice (env or uikit.conf), the desktop's reduce-motion preference, live updates.
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

#include "uikit/jelly.hpp"
#include "glass_internal.hpp"
#include "motion_internal.hpp"
#include "motion_logic.hpp"

#ifdef UIKIT_HAVE_GIO
#include <gio/gio.h>
#endif

namespace uikit {
namespace motion {
namespace {

struct State {
    std::mutex mutex;  // serialises initialisation and conf reloads; readers use the atomics
    bool initialized = false;
    std::atomic<bool> ready{false};  // set once initialised: readers skip the mutex
    std::optional<bool> fakeSystemAnimations;
    std::atomic<bool> systemAnimations{true};
    std::atomic<bool> enabled{true};
    std::atomic<float> intensity{1.0f};
    std::atomic<bool> reduced{false};
    Inputs inputs;
};

State& state() {
    static State s;
    return s;
}

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void publish(State& s) {
    const Resolved r = resolve(s.inputs);
    s.enabled = r.enabled;
    s.intensity = r.intensity;
    s.reduced = r.reducedMotion;
}

void readEnvAndConf(State& s) {
    const std::string conf = readFile(glass::confPath());
    s.inputs.envJelly.reset();
    s.inputs.envIntensity.reset();
    s.inputs.envReduceMotion.reset();
    if (const char* v = std::getenv("UIKIT_JELLY"); v && *v) s.inputs.envJelly = parseOnOff(v);
    if (const char* v = std::getenv("UIKIT_JELLY_INTENSITY"); v && *v) s.inputs.envIntensity = parseIntensity(v);
    if (const char* v = std::getenv("UIKIT_REDUCE_MOTION"); v && *v) s.inputs.envReduceMotion = parseOnOff(v);
    s.inputs.confJelly.reset();
    s.inputs.confIntensity.reset();
    if (auto v = confValue(conf, "jelly")) s.inputs.confJelly = parseOnOff(*v);
    if (auto v = confValue(conf, "jelly-intensity")) s.inputs.confIntensity = parseIntensity(*v);
}

void ensureInit() {
    State& s = state();
    if (s.ready.load(std::memory_order_acquire)) return;
    std::lock_guard lock(s.mutex);
    if (s.initialized) return;
    s.initialized = true;
    s.systemAnimations = s.fakeSystemAnimations ? *s.fakeSystemAnimations : readSystemAnimations();
    s.inputs.systemAnimations = s.systemAnimations.load();
    readEnvAndConf(s);
    publish(s);
    s.ready.store(true, std::memory_order_release);
}

}  // namespace

bool readSystemAnimations() {
#ifdef UIKIT_HAVE_GIO
    GSettingsSchemaSource* source = g_settings_schema_source_get_default();
    GSettingsSchema* schema = source ? g_settings_schema_source_lookup(source, "org.gnome.desktop.interface", TRUE) : nullptr;
    if (!schema) return true;
    bool on = true;
    if (g_settings_schema_has_key(schema, "enable-animations")) {
        GSettings* gs = g_settings_new_full(schema, nullptr, nullptr);
        on = g_settings_get_boolean(gs, "enable-animations") != FALSE;
        g_object_unref(gs);
    }
    g_settings_schema_unref(schema);
    return on;
#else
    return true;
#endif
}

void reloadFromConf() {
    ensureInit();
    State& s = state();
    std::lock_guard lock(s.mutex);
    readEnvAndConf(s);
    publish(s);
}

void setSystemAnimations(bool enabled) {
    ensureInit();
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.systemAnimations = enabled;
    s.inputs.systemAnimations = enabled;
    publish(s);
}

void reloadForTesting(std::optional<bool> fake) {
    State& s = state();
    {
        std::lock_guard lock(s.mutex);
        s.fakeSystemAnimations = fake;
        s.initialized = false;
        s.ready = false;
    }
    ensureInit();
}

namespace {
void writeConf(std::string_view key, const std::string& value) {
    namespace fs = std::filesystem;
    const std::string path = glass::confPath();
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    const std::string text = confWith(readFile(path), key, value);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << text;
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        std::ofstream out(path, std::ios::trunc);
        out << text;
    }
    reloadFromConf();
}
}  // namespace

void writeJellyConf(bool on) { writeConf("jelly", on ? "on" : "off"); }
void writeJellyIntensityConf(float v) { writeConf("jelly-intensity", formatIntensity(v)); }

}  // namespace motion

JellyMode jellyMode() {
    motion::ensureInit();
    return motion::state().enabled.load(std::memory_order_relaxed) ? JellyMode::On : JellyMode::Off;
}

void setJellyMode(JellyMode mode) { motion::writeJellyConf(mode == JellyMode::On); }

float jellyIntensity() {
    motion::ensureInit();
    return motion::state().intensity.load(std::memory_order_relaxed);
}

void setJellyIntensity(float intensity) {
    motion::writeJellyIntensityConf(motion::parseIntensity(motion::formatIntensity(intensity)).value_or(1.0f));
}

bool reducedMotion() {
    motion::ensureInit();
    return motion::state().reduced.load(std::memory_order_relaxed);
}

bool jellyActive() {
    motion::ensureInit();
    auto& s = motion::state();
    return s.enabled.load(std::memory_order_relaxed) && s.intensity.load(std::memory_order_relaxed) > 0.0f &&
           !s.reduced.load(std::memory_order_relaxed);
}

}  // namespace uikit
