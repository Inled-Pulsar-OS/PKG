// Liquid Glass on/off: user setting (env or uikit.conf), desktop state (GNOME shell extension) and live updates.
#include "uikit/glass.hpp"

#include <atomic>
#include <chrono>
#include <optional>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#include "glass_internal.hpp"
#include "motion_internal.hpp"

#ifdef UIKIT_HAVE_GIO
#include <gio/gio.h>
#endif

namespace uikit {
namespace glass {
namespace {

struct State {
    std::mutex mutex;
    bool initialized = false;
    GlassMode mode = GlassMode::Auto;
    DesktopState desktop;
    std::optional<DesktopState> fakeDesktop;
    std::atomic<bool> active{true};
    std::map<int, std::function<void()>> listeners;
    int nextId = 1;
    std::function<void(std::function<void()>)> poster;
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

GlassMode readMode() {
    if (const char* env = std::getenv("UIKIT_LIQUID_GLASS"); env && *env) {
        if (auto m = parseMode(env)) return *m;
    }
    return modeFromConf(readFile(confPath())).value_or(GlassMode::Auto);
}

bool isGnome() {
    const char* d = std::getenv("XDG_CURRENT_DESKTOP");
    return d && lower(d).find("gnome") != std::string::npos;
}

#ifdef UIKIT_HAVE_GIO
GSettingsSchema* lookupSchema(const char* id) {
    GSettingsSchemaSource* source = g_settings_schema_source_get_default();
    return source ? g_settings_schema_source_lookup(source, id, TRUE) : nullptr;
}

bool listHasExtension(GSettings* shell) {
    bool found = false;
    gchar** list = g_settings_get_strv(shell, "enabled-extensions");
    for (gchar** it = list; it && *it; ++it) found = found || std::string(*it) == kExtensionUuid;
    g_strfreev(list);
    return found;
}

/// Reads the desktop state from GSettings objects (owned by the caller; may be null when the schema is missing).
DesktopState readDesktop(GSettings* shell, GSettings* extension) {
    DesktopState d;
    d.gnome = isGnome();
    d.schemaInstalled = extension != nullptr;
    if (shell) d.extensionEnabled = listHasExtension(shell);
    if (extension) d.menuGlass = g_settings_get_boolean(extension, "enable-menu-glass");
    return d;
}

/// A GSettings for `id` only when the schema exists and has `key` (a missing schema must never abort).
GSettings* openSettings(const char* id, const char* key) {
    GSettingsSchema* schema = lookupSchema(id);
    if (!schema) return nullptr;
    GSettings* s = g_settings_schema_has_key(schema, key) ? g_settings_new_full(schema, nullptr, nullptr) : nullptr;
    g_settings_schema_unref(schema);
    return s;
}

DesktopState readDesktopOnce() {
    if (!isGnome()) return DesktopState{};
    GSettings* shell = openSettings("org.gnome.shell", "enabled-extensions");
    GSettings* ext = openSettings(kExtensionSchema, "enable-menu-glass");
    DesktopState d = readDesktop(shell, ext);
    if (shell) g_object_unref(shell);
    if (ext) g_object_unref(ext);
    return d;
}
#else
DesktopState readDesktopOnce() { return DesktopState{}; }
#endif

void ensureInit() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (s.initialized) return;
    s.initialized = true;
    s.mode = readMode();
    s.desktop = s.fakeDesktop ? *s.fakeDesktop : readDesktopOnce();
    s.active = resolve(s.mode, s.desktop);
}

/// Recompute from the conf and `desktop` (or the cached one). Returns true when mode or resolved state changed.
bool refresh(const DesktopState* desktop) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    const GlassMode mode = readMode();
    if (desktop) s.desktop = *desktop;
    const bool active = resolve(mode, s.desktop);
    const bool changed = mode != s.mode || active != s.active.load();
    s.mode = mode;
    s.active = active;
    s.initialized = true;
    return changed;
}

void notify() {
    State& s = state();
    std::vector<std::function<void()>> fns;
    std::function<void(std::function<void()>)> poster;
    {
        std::lock_guard lock(s.mutex);
        for (auto& [id, fn] : s.listeners) fns.push_back(fn);
        poster = s.poster;
    }
    auto run = [fns = std::move(fns)] {
        for (auto& fn : fns) fn();
    };
    if (poster) poster(run);
    else run();
}

#ifdef UIKIT_HAVE_GIO
struct Watcher {
    std::thread thread;
    GMainContext* context = nullptr;
    GMainLoop* loop = nullptr;
    std::atomic<bool> running{false};
    GSettings* shell = nullptr;
    GSettings* extension = nullptr;
    GSettings* iface = nullptr;  // org.gnome.desktop.interface: enable-animations (reduce motion)
    GFileMonitor* monitor = nullptr;
};
Watcher* g_watcher = nullptr;

void onSettingsChanged() {
    DesktopState d = readDesktop(g_watcher ? g_watcher->shell : nullptr, g_watcher ? g_watcher->extension : nullptr);
    if (refresh(&d)) notify();
}

void onFileChanged() {
    motion::reloadFromConf();  // jelly / jelly-intensity live in the same file
    if (refresh(nullptr)) notify();
}

void onAnimationsChanged() {
    if (g_watcher && g_watcher->iface) motion::setSystemAnimations(g_settings_get_boolean(g_watcher->iface, "enable-animations") != FALSE);
}
#endif

}  // namespace

std::string confPath() {
    std::string base;
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) base = xdg;
    else if (const char* home = std::getenv("HOME"); home && *home) base = std::string(home) + "/.config";
    else base = ".config";
    return base + "/pulsar/uikit.conf";
}

void setPoster(std::function<void(std::function<void()>)> poster) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.poster = std::move(poster);
}

void reloadForTesting(const DesktopState* fake) {
    State& s = state();
    {
        std::lock_guard lock(s.mutex);
        s.fakeDesktop = fake ? std::optional<DesktopState>(*fake) : std::nullopt;
        s.initialized = false;
    }
    ensureInit();
}

void startWatching() {
#ifdef UIKIT_HAVE_GIO
    if (g_watcher) return;
    ensureInit();
    auto* w = new Watcher;
    g_watcher = w;
    w->running = true;
    w->thread = std::thread([w] {
        w->context = g_main_context_new();
        g_main_context_push_thread_default(w->context);
        w->loop = g_main_loop_new(w->context, FALSE);
        const std::string path = confPath();
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
        GFile* dir = g_file_new_for_path(std::filesystem::path(path).parent_path().c_str());
        w->monitor = g_file_monitor_directory(dir, G_FILE_MONITOR_WATCH_MOVES, nullptr, nullptr);
        g_object_unref(dir);
        if (w->monitor) g_signal_connect(w->monitor, "changed", G_CALLBACK(+[](GFileMonitor*, GFile*, GFile*, GFileMonitorEvent, gpointer) { onFileChanged(); }), nullptr);
        if (isGnome()) {
            w->shell = openSettings("org.gnome.shell", "enabled-extensions");
            w->extension = openSettings(kExtensionSchema, "enable-menu-glass");
            for (GSettings* s : {w->shell, w->extension})
                if (s) g_signal_connect(s, "changed", G_CALLBACK(+[](GSettings*, gchar*, gpointer) { onSettingsChanged(); }), nullptr);
        }
        w->iface = openSettings("org.gnome.desktop.interface", "enable-animations");
        if (w->iface)
            g_signal_connect(w->iface, "changed::enable-animations", G_CALLBACK(+[](GSettings*, gchar*, gpointer) { onAnimationsChanged(); }), nullptr);
        w->running = true;
        g_main_loop_run(w->loop);
        if (w->monitor) g_object_unref(w->monitor);
        if (w->shell) g_object_unref(w->shell);
        if (w->extension) g_object_unref(w->extension);
        if (w->iface) g_object_unref(w->iface);
        g_main_context_pop_thread_default(w->context);
        g_main_loop_unref(w->loop);
        g_main_context_unref(w->context);
    });
#endif
}

void stopWatching() {
#ifdef UIKIT_HAVE_GIO
    Watcher* w = g_watcher;
    if (!w) return;
    // The loop may not be running yet; wait for the thread to create it.
    for (int i = 0; i < 200 && !(w->loop && g_main_loop_is_running(w->loop)); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    if (w->loop) g_main_loop_quit(w->loop);
    if (w->thread.joinable()) w->thread.join();
    g_watcher = nullptr;
    delete w;
#endif
}

}  // namespace glass

GlassMode glassMode() {
    glass::ensureInit();
    auto& s = glass::state();
    std::lock_guard lock(s.mutex);
    return s.mode;
}

bool liquidGlassActive() {
    glass::ensureInit();
    return glass::state().active.load(std::memory_order_relaxed);
}

void setGlassMode(GlassMode mode) {
    namespace fs = std::filesystem;
    const std::string path = glass::confPath();
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    const std::string text = glass::confWithMode(glass::readFile(path), mode);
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
    glass::ensureInit();
    if (glass::refresh(nullptr)) glass::notify();
}

int onGlassChanged(std::function<void()> fn) {
    auto& s = glass::state();
    std::lock_guard lock(s.mutex);
    const int id = s.nextId++;
    s.listeners[id] = std::move(fn);
    return id;
}

void removeGlassListener(int id) {
    auto& s = glass::state();
    std::lock_guard lock(s.mutex);
    s.listeners.erase(id);
}

}  // namespace uikit
