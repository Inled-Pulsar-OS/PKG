// C API: errors, versions, app, windows, dialogs, theme, i18n, settings, state.
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>

#include "internal.hpp"
#include "uikit/app_icons.hpp"
#include "uikit/i18n.hpp"
#include "uikit/jelly.hpp"

using namespace uikit;
using namespace uikit::capi;

// Keep the C enums in step with the C++ ones they are cast to.
static_assert(static_cast<int>(AppearanceMode::System) == UIKIT_APPEARANCE_SYSTEM);
static_assert(static_cast<int>(AppearanceMode::Light) == UIKIT_APPEARANCE_LIGHT);
static_assert(static_cast<int>(AppearanceMode::Dark) == UIKIT_APPEARANCE_DARK);
static_assert(static_cast<int>(TextStyle::Caption) == UIKIT_TEXT_CAPTION);
static_assert(static_cast<int>(ButtonStyle::Glass) == UIKIT_BUTTON_GLASS);
static_assert(static_cast<int>(TextFieldStyle::Plain) == UIKIT_TEXT_FIELD_PLAIN);
static_assert(static_cast<int>(ContentMode::Stretch) == UIKIT_CONTENT_STRETCH);
static_assert(static_cast<int>(ScrollAxes::Both) == UIKIT_SCROLL_BOTH);
static_assert(static_cast<int>(PopupEdge::Left) == UIKIT_EDGE_LEFT);
static_assert(static_cast<int>(Key::PageDown) == UIKIT_KEY_PAGE_DOWN);
static_assert(static_cast<int>(Key::Space) == UIKIT_KEY_SPACE);
static_assert(static_cast<int>(Modifiers::Super) == UIKIT_MOD_SUPER);
static_assert(static_cast<int>(LabelColor::OnAccent) == UIKIT_LABEL_ON_ACCENT);
static_assert(static_cast<int>(ControlSize::Large) == UIKIT_CONTROL_LARGE);
static_assert(static_cast<int>(SidebarSelectionStyle::Accent) == UIKIT_SIDEBAR_ACCENT);

namespace uikit::capi {
namespace {

struct ErrorState {
    UikitStatus status = UIKIT_OK;
    std::string message;
};
thread_local ErrorState t_error;
thread_local std::string t_transient;

std::mutex g_appMutex;
UikitApp* g_app = nullptr;

struct IconName {
    const char* name;
    uikit::Icon icon;
};
#include "icon_table.inc"

std::set<UikitWidget*>& liveWidgets() {
    static std::set<UikitWidget*> s;
    return s;
}
std::vector<std::weak_ptr<WinState>>& liveWindows() {
    static std::vector<std::weak_ptr<WinState>> v;
    return v;
}

}  // namespace

UikitStatus fail(UikitStatus status, const std::string& message) {
    t_error.status = status;
    t_error.message = message;
    return status;
}

const char* transient(std::string text) {
    t_transient = std::move(text);
    return t_transient.c_str();
}

UikitApp* currentApp() { return g_app; }

UikitStatus checkUi() {
    if (!g_app) return fail(UIKIT_ERR_NO_APP, "no UikitApp exists (call uikit_app_new first)");
    if (g_app->uiThread != std::this_thread::get_id())
        return fail(UIKIT_ERR_WRONG_THREAD, "uikit calls must be made on the UI thread (only uikit_post is thread-safe)");
    return UIKIT_OK;
}

UikitWidget* wrap(std::shared_ptr<Widget> node) {
    return new UikitWidget(std::move(node));
}

void orphanHandles() {
    for (UikitWidget* w : liveWidgets()) w->node.reset();
}
void registerWindow(const std::shared_ptr<WinState>& s) {
    auto& v = liveWindows();
    std::erase_if(v, [](const std::weak_ptr<WinState>& w) { return w.expired(); });
    v.push_back(s);
}
void markWindowsDead() {
    for (auto& w : liveWindows())
        if (auto s = w.lock()) {
            s->alive = false;
            s->releaseCallbacks();
        }
    liveWindows().clear();
}

// --- State ------------------------------------------------------------------------------------------------------
bool State::set(Value v, const void* origin) {
    if (v == value) return false;
    value = std::move(v);
    auto keepAlive = shared_from_this();
    std::vector<Observer> copy = observers;
    std::vector<std::uint64_t> dead;
    for (auto& o : copy) {
        if (o.owner && o.owner == origin) continue;
        if (!o.fn(value)) dead.push_back(o.id);
    }
    for (auto id : dead) unobserve(id);
    return true;
}
std::uint64_t State::observe(const void* owner, std::function<bool(const Value&)> fn) {
    observers.push_back({nextId, owner, std::move(fn)});
    return nextId++;
}
bool State::unobserve(std::uint64_t id) {
    auto it = std::find_if(observers.begin(), observers.end(), [&](const Observer& o) { return o.id == id; });
    if (it == observers.end()) return false;
    // Move out first: destroying the observer may run a user destroy callback.
    Observer gone = std::move(*it);
    observers.erase(it);
    return true;
}

}  // namespace uikit::capi

UikitWidget::UikitWidget(std::shared_ptr<uikit::Widget> n) : node(std::move(n)) { liveWidgets().insert(this); }
UikitWidget::~UikitWidget() { liveWidgets().erase(this); }
UikitWindow::UikitWindow(std::shared_ptr<WinState> s) : state(std::move(s)) {}
UikitWindow::~UikitWindow() = default;

// --- Meta ---------------------------------------------------------------------------------------------------------
extern "C" {

uint32_t uikit_c_abi_version(void) { return UIKIT_C_ABI_VERSION; }
bool uikit_c_abi_compatible(uint32_t expected) {
    return (expected >> 16) == UIKIT_C_ABI_VERSION_MAJOR && (expected & 0xffffu) <= UIKIT_C_ABI_VERSION_MINOR;
}
const char* uikit_version_string(void) {
#ifdef UIKIT_VERSION_STRING
    return UIKIT_VERSION_STRING;
#else
    return "unknown";
#endif
}
const char* uikit_last_error(void) { return t_error.message.c_str(); }
UikitStatus uikit_last_status(void) { return t_error.status; }
void uikit_clear_error(void) {
    t_error.status = UIKIT_OK;
    t_error.message.clear();
}
const char* uikit_status_name(UikitStatus s) {
    switch (s) {
        case UIKIT_OK: return "UIKIT_OK";
        case UIKIT_ERR_INVALID_ARGUMENT: return "UIKIT_ERR_INVALID_ARGUMENT";
        case UIKIT_ERR_WRONG_THREAD: return "UIKIT_ERR_WRONG_THREAD";
        case UIKIT_ERR_NO_APP: return "UIKIT_ERR_NO_APP";
        case UIKIT_ERR_APP_EXISTS: return "UIKIT_ERR_APP_EXISTS";
        case UIKIT_ERR_NO_DISPLAY: return "UIKIT_ERR_NO_DISPLAY";
        case UIKIT_ERR_TYPE_MISMATCH: return "UIKIT_ERR_TYPE_MISMATCH";
        case UIKIT_ERR_CLOSED: return "UIKIT_ERR_CLOSED";
        case UIKIT_ERR_NOT_FOUND: return "UIKIT_ERR_NOT_FOUND";
        case UIKIT_ERR_ABI_MISMATCH: return "UIKIT_ERR_ABI_MISMATCH";
        case UIKIT_ERR_FAILED: return "UIKIT_ERR_FAILED";
        case UIKIT_ERR_INTERNAL: return "UIKIT_ERR_INTERNAL";
    }
    return "UIKIT_ERR_UNKNOWN";
}

uint32_t uikit_icon_count(void) { return static_cast<uint32_t>(sizeof(kIconNames) / sizeof(kIconNames[0])); }
UikitIcon uikit_icon_from_name(const char* name) {
    if (!name) return UIKIT_ICON_NONE;
    for (const IconName& i : kIconNames)
        if (std::strcmp(i.name, name) == 0) return static_cast<UikitIcon>(i.icon);
    return UIKIT_ICON_NONE;
}

// --- App ----------------------------------------------------------------------------------------------------------
UikitApp* uikit_app_new(const char* name, const char* desktop_id) {
    return guardedPtr<UikitApp>([&]() -> UikitApp* {
        if (g_app) {
            fail(UIKIT_ERR_APP_EXISTS, "a UikitApp already exists");
            return nullptr;
        }
        // App's constructor aborts the process when no video backend opens: check the common case first.
        if (!std::getenv("DISPLAY") && !std::getenv("WAYLAND_DISPLAY") && !std::getenv("SDL_VIDEO_DRIVER")) {
            fail(UIKIT_ERR_NO_DISPLAY, "no display: DISPLAY, WAYLAND_DISPLAY and SDL_VIDEO_DRIVER are all unset");
            return nullptr;
        }
        auto holder = std::make_unique<UikitApp>();
        holder->uiThread = std::this_thread::get_id();
        holder->app = std::make_unique<App>(name && *name ? name : "uikit-c-app", str(desktop_id));
        std::lock_guard lock(g_appMutex);
        g_app = holder.get();
        return holder.release();
    });
}

void uikit_app_free(UikitApp* app) {
    if (!app) return;
    if (app != g_app || app->uiThread != std::this_thread::get_id()) {
        fail(UIKIT_ERR_WRONG_THREAD, "uikit_app_free must be called on the UI thread with the live app");
        return;
    }
    guarded([&]() -> UikitStatus {
        orphanHandles();
        markWindowsDead();
        {
            std::lock_guard lock(g_appMutex);
            g_app = nullptr;  // no more uikit_post from now on
        }
        app->app.reset();
        return UIKIT_OK;
    });
    delete app;
}

int uikit_app_run(UikitApp* app) {
    int code = 1;
    guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        if (app != g_app) return fail(UIKIT_ERR_INVALID_ARGUMENT, "not the live app");
        code = app->app->run();
        return UIKIT_OK;
    });
    return code;
}

UikitStatus uikit_app_quit(UikitApp* app, int exit_code) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        if (app != g_app) return fail(UIKIT_ERR_INVALID_ARGUMENT, "not the live app");
        app->app->quit(exit_code);
        return UIKIT_OK;
    });
}

UikitStatus uikit_app_set_keep_alive(UikitApp* app, bool keep_alive) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        if (app != g_app) return fail(UIKIT_ERR_INVALID_ARGUMENT, "not the live app");
        app->app->setKeepAlive(keep_alive);
        return UIKIT_OK;
    });
}

bool uikit_is_ui_thread(void) { return g_app && g_app->uiThread == std::this_thread::get_id(); }

UikitStatus uikit_post(UikitVoidFn fn, void* user_data, UikitDestroyFn destroy) {
    auto cb = std::make_shared<Callback<UikitVoidFn>>(fn, user_data, destroy);
    if (!fn) return fail(UIKIT_ERR_INVALID_ARGUMENT, "fn is NULL");
    return guarded([&]() -> UikitStatus {
        std::lock_guard lock(g_appMutex);
        if (!g_app) return fail(UIKIT_ERR_NO_APP, "no UikitApp exists");
        g_app->app->post([cb] { cb->fn(cb->userData); });
        return UIKIT_OK;
    });
}

UikitStatus uikit_after(double seconds, UikitVoidFn fn, void* user_data, UikitDestroyFn destroy) {
    auto cb = std::make_shared<Callback<UikitVoidFn>>(fn, user_data, destroy);
    if (!fn) return fail(UIKIT_ERR_INVALID_ARGUMENT, "fn is NULL");
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        g_app->app->after(seconds, [cb] { cb->fn(cb->userData); });
        return UIKIT_OK;
    });
}

// --- Windows ------------------------------------------------------------------------------------------------------
void uikit_window_options_init(UikitWindowOptions* o) {
    if (!o) return;
    std::memset(o, 0, sizeof *o);
    o->struct_size = sizeof *o;
    o->flags = UIKIT_WINDOW_RESIZABLE;
    o->title = "uikit";
    o->width = 800;
    o->height = 600;
    o->min_width = 320;
    o->min_height = 200;
    o->corner_radius = -1.0f;
    o->background_opacity = 1.0f;
}

UikitWindow* uikit_window_new(UikitApp* app, const UikitWindowOptions* options) {
    return guardedPtr<UikitWindow>([&]() -> UikitWindow* {
        if (checkUi()) return nullptr;
        if (app != g_app) {
            fail(UIKIT_ERR_INVALID_ARGUMENT, "not the live app");
            return nullptr;
        }
        UikitWindowOptions o;
        uikit_window_options_init(&o);
        if (options) {
            if (options->struct_size < offsetof(UikitWindowOptions, title)) {
                fail(UIKIT_ERR_ABI_MISMATCH, "UikitWindowOptions.struct_size is too small");
                return nullptr;
            }
            std::memcpy(&o, options, std::min<size_t>(options->struct_size, sizeof o));
        }
        WindowOptions w;
        w.title = o.title ? o.title : "";
        w.width = o.width;
        w.height = o.height;
        w.minWidth = o.min_width;
        w.minHeight = o.min_height;
        w.resizable = (o.flags & UIKIT_WINDOW_RESIZABLE) != 0;
        w.initiallyHidden = (o.flags & UIKIT_WINDOW_INITIALLY_HIDDEN) != 0;
        w.dialog = (o.flags & UIKIT_WINDOW_DIALOG) != 0;
        w.backgroundBlur = (o.flags & UIKIT_WINDOW_BACKGROUND_BLUR) != 0;
        w.cornerRadius = o.corner_radius;
        w.backgroundOpacity = o.background_opacity;
        w.autosaveName = o.autosave_name ? o.autosave_name : "";
        Window& win = app->app->createWindow(w);
        auto state = std::make_shared<WinState>();
        state->window = &win;
        registerWindow(state);
        win.onClosed([state] {
            state->alive = false;
            auto cb = state->closed;
            if (cb) cb->fn(cb->userData);
            cb.reset();
            state->releaseCallbacks();  // the window is gone: run the destroy notifiers now
        });
        win.onCloseRequested([state] {
            if (auto cb = state->closeRequested) return cb->fn(cb->userData);
            return true;
        });
        return new UikitWindow(state);
    });
}

void uikit_window_release(UikitWindow* window) { delete window; }

UikitStatus uikit_window_set_content(UikitWindow* window, UikitWidget* content) {
    UIKIT_CAPI_NOT_NULL(content, "content");
    return withWindow(window, [&](Window& w) -> UikitStatus {
        if (!content->node) return fail(UIKIT_ERR_CLOSED, "widget handle is no longer valid");
        w.setContent(Element(content->node));
        return UIKIT_OK;
    });
}
UikitStatus uikit_window_set_toolbar(UikitWindow* window, UikitWidget* toolbar) {
    UIKIT_CAPI_NOT_NULL(toolbar, "toolbar");
    return withWindow(window, [&](Window& w) -> UikitStatus {
        if (!toolbar->node) return fail(UIKIT_ERR_CLOSED, "widget handle is no longer valid");
        w.setToolbar(Element(toolbar->node));
        return UIKIT_OK;
    });
}
UikitStatus uikit_window_set_title(UikitWindow* window, const char* title) {
    return withWindow(window, [&](Window& w) { w.setTitle(str(title)); });
}
UikitStatus uikit_window_get_title(UikitWindow* window, const char** out) {
    UIKIT_CAPI_NOT_NULL(out, "out_title");
    return withWindow(window, [&](Window& w) { *out = transient(w.title()); });
}
UikitStatus uikit_window_set_size(UikitWindow* window, float width, float height) {
    return withWindow(window, [&](Window& w) { w.setSize({width, height}); });
}
UikitStatus uikit_window_get_size(UikitWindow* window, float* ow, float* oh) {
    return withWindow(window, [&](Window& w) {
        Size s = w.size();
        if (ow) *ow = s.width;
        if (oh) *oh = s.height;
    });
}
UikitStatus uikit_window_show(UikitWindow* window) {
    return withWindow(window, [&](Window& w) { w.show(); });
}
UikitStatus uikit_window_hide(UikitWindow* window) {
    return withWindow(window, [&](Window& w) { w.hide(); });
}
UikitStatus uikit_window_raise(UikitWindow* window) {
    return withWindow(window, [&](Window& w) { w.raise(); });
}
UikitStatus uikit_window_close(UikitWindow* window) {
    return withWindow(window, [&](Window& w) {
        w.close();
        window->state->alive = false;  // the C++ window lives until the loop reaps it, but it is closed for us
    });
}
UikitStatus uikit_window_set_fullscreen(UikitWindow* window, bool fullscreen) {
    return withWindow(window, [&](Window& w) { w.setFullscreen(fullscreen); });
}
bool uikit_window_is_open(UikitWindow* window) {
    return window && window->state && window->state->alive && uikit_is_ui_thread();
}
UikitStatus uikit_window_on_close_requested(UikitWindow* window, UikitBoolResultFn fn, void* ud, UikitDestroyFn destroy) {
    auto cb = makeCallback(fn, ud, destroy);
    return withWindow(window, [&](Window&) { window->state->closeRequested = cb; });
}
UikitStatus uikit_window_on_closed(UikitWindow* window, UikitVoidFn fn, void* ud, UikitDestroyFn destroy) {
    auto cb = makeCallback(fn, ud, destroy);
    return withWindow(window, [&](Window&) { window->state->closed = cb; });
}
UikitStatus uikit_window_on_files_dropped(UikitWindow* window, UikitPathsFn fn, void* ud, UikitDestroyFn destroy) {
    auto cb = makeCallback(fn, ud, destroy);
    return withWindow(window, [&](Window& w) {
        window->state->dropped = cb;
        if (!cb) {
            w.onFilesDropped({});
            return;
        }
        w.onFilesDropped([cb](const std::vector<std::string>& paths) {
            std::vector<const char*> p;
            for (const auto& s : paths) p.push_back(s.c_str());
            cb->fn(p.data(), p.size(), cb->userData);
        });
    });
}

// --- Dialogs and file pickers -------------------------------------------------------------------------------------
UikitStatus uikit_dialog_show(UikitWindow* parent, const char* title, const char* message, const char* const* buttons,
                              size_t n_buttons, int default_button, int destructive_button, UikitIntFn done, void* ud,
                              UikitDestroyFn destroy) {
    auto cb = std::make_shared<Callback<UikitIntFn>>(done, ud, destroy);
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        if (n_buttons > 0 && !buttons) return fail(UIKIT_ERR_INVALID_ARGUMENT, "buttons is NULL");
        (void)parent;  // dialogs are free-standing windows; the parent is accepted for future placement
        App& app = *g_app->app;
        constexpr float kWidth = 380;
        WindowOptions opt;
        opt.title = str(title);
        opt.width = static_cast<int>(kWidth);
        opt.height = 160;
        opt.dialog = true;
        opt.resizable = false;
        opt.initiallyHidden = true;
        Window& win = app.createWindow(opt);
        auto answered = std::make_shared<bool>(false);
        auto finish = [cb, answered](int index) {
            if (*answered) return;
            *answered = true;
            if (cb->fn) cb->fn(index, cb->userData);
        };
        std::vector<Element> row{Spacer()};
        for (size_t i = 0; i < n_buttons; ++i) {
            Button b(str(buttons[i]));
            if (static_cast<int>(i) == destructive_button)
                b.style(ButtonStyle::Destructive);
            else if (static_cast<int>(i) == default_button)
                b.style(ButtonStyle::Prominent);
            Window* wp = &win;
            b.onClick([wp, finish, i] {
                finish(static_cast<int>(i));
                wp->close();
            });
            row.push_back(b);
        }
        auto content = VStack({Label(str(title)).font(TextStyle::Headline),
                               Label(str(message)).secondary(),
                               HStack(row).spacing(8)})
                           .spacing(14)
                           .padding(22);
        win.setContent(content);
        win.onClosed([finish] { finish(-1); });
        const Size natural = content.node()->measure({kWidth, kInfinity});
        win.setSize({kWidth, std::max(natural.height, 120.0f)});
        win.show();
        return UIKIT_OK;
    });
}

}  // extern "C"
namespace {
UikitStatus pickPaths(UikitWindow* parent, const std::function<void(std::function<void(std::vector<std::string>)>, Window*)>& go,
                      UikitPathsFn done, void* ud, UikitDestroyFn destroy) {
    auto cb = std::make_shared<Callback<UikitPathsFn>>(done, ud, destroy);
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        if (!done) return fail(UIKIT_ERR_INVALID_ARGUMENT, "done is NULL");
        Window* w = nullptr;
        if (parent && parent->state && parent->state->alive) w = parent->state->window;
        go([cb](std::vector<std::string> paths) {
            std::vector<const char*> p;
            for (const auto& s : paths) p.push_back(s.c_str());
            cb->fn(p.data(), p.size(), cb->userData);
        }, w);
        return UIKIT_OK;
    });
}
}  // namespace
extern "C" {

UikitStatus uikit_open_files(UikitWindow* parent, const UikitFileFilter* filters, size_t n, bool multiple, UikitPathsFn done,
                             void* ud, UikitDestroyFn destroy) {
    std::vector<FileFilter> f;
    if (n > 0 && !filters) {
        if (destroy) destroy(ud);  // the callback is always taken over, even when the call fails
        return fail(UIKIT_ERR_INVALID_ARGUMENT, "filters is NULL");
    }
    for (size_t i = 0; i < n; ++i) f.push_back({str(filters[i].name), str(filters[i].pattern)});
    return pickPaths(parent, [&](auto fn, Window* w) { g_app->app->openFiles(f, multiple, std::move(fn), w); }, done, ud, destroy);
}
UikitStatus uikit_open_folder(UikitWindow* parent, UikitPathsFn done, void* ud, UikitDestroyFn destroy) {
    return pickPaths(parent, [&](auto fn, Window* w) { g_app->app->openFolder(std::move(fn), w); }, done, ud, destroy);
}

// --- Theme --------------------------------------------------------------------------------------------------------
UikitStatus uikit_set_appearance_mode(UikitAppearanceMode mode) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        if (mode < UIKIT_APPEARANCE_SYSTEM || mode > UIKIT_APPEARANCE_DARK) return fail(UIKIT_ERR_INVALID_ARGUMENT, "bad appearance mode");
        g_app->app->setAppearanceMode(static_cast<AppearanceMode>(mode));
        return UIKIT_OK;
    });
}
UikitStatus uikit_get_appearance_mode(UikitAppearanceMode* out) {
    UIKIT_CAPI_NOT_NULL(out, "out_mode");
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        *out = static_cast<UikitAppearanceMode>(g_app->app->appearanceMode());
        return UIKIT_OK;
    });
}
UikitStatus uikit_is_dark(bool* out) {
    UIKIT_CAPI_NOT_NULL(out, "out_dark");
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        *out = g_app->app->appearance() == Appearance::Dark;
        return UIKIT_OK;
    });
}
UikitStatus uikit_set_accent_color(UikitColor accent) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        g_app->app->setAccentColor(fromRgba(accent));
        return UIKIT_OK;
    });
}
UikitStatus uikit_set_accent_follows_system(bool follow) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        g_app->app->setAccentFollowsSystem(follow);
        return UIKIT_OK;
    });
}
UikitStatus uikit_get_accent_color(UikitColor* out) {
    UIKIT_CAPI_NOT_NULL(out, "out_accent");
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        *out = toRgba(g_app->app->accentColor());
        return UIKIT_OK;
    });
}
size_t uikit_accent_choice_count(void) { return accentChoices().size(); }
UikitStatus uikit_accent_choice(size_t index, const char** name, UikitColor* color) {
    auto choices = accentChoices();
    if (index >= choices.size()) return fail(UIKIT_ERR_INVALID_ARGUMENT, "accent index out of range");
    if (name) *name = choices[index].name;
    if (color) *color = toRgba(choices[index].color);
    return UIKIT_OK;
}

UikitStatus uikit_jelly_set_enabled(bool enabled) {
    return guarded([&]() -> UikitStatus {
        setJellyMode(enabled ? JellyMode::On : JellyMode::Off);
        return UIKIT_OK;
    });
}
bool uikit_jelly_enabled(void) { return jellyMode() == JellyMode::On; }
UikitStatus uikit_jelly_set_intensity(float intensity) {
    return guarded([&]() -> UikitStatus {
        if (!(intensity >= 0.0f && intensity <= 1.5f)) return fail(UIKIT_ERR_INVALID_ARGUMENT, "intensity must be within 0..1.5");
        setJellyIntensity(intensity);
        return UIKIT_OK;
    });
}
float uikit_jelly_intensity(void) { return jellyIntensity(); }
bool uikit_reduced_motion(void) { return reducedMotion(); }
bool uikit_jelly_active(void) { return jellyActive(); }

// --- i18n ---------------------------------------------------------------------------------------------------------
const char* uikit_tr(const char* text) { return transient(i18n::tr(text ? text : "")); }
const char* uikit_trc(const char* context, const char* text) { return transient(i18n::trc(context ? context : "", text ? text : "")); }
const char* uikit_ntr(const char* singular, const char* plural, unsigned long n) {
    return transient(i18n::ntr(singular ? singular : "", plural ? plural : "", n));
}
UikitStatus uikit_i18n_add_domain(const char* domain) {
    UIKIT_CAPI_NOT_NULL(domain, "domain");
    return guarded([&]() -> UikitStatus {
        i18n::addDomain(domain);
        return UIKIT_OK;
    });
}
const char* uikit_i18n_language(void) { return transient(i18n::language()); }

// --- Settings -----------------------------------------------------------------------------------------------------
#define UIKIT_SETTINGS_GET(NAME, CTYPE, EXPR)                                                          \
    UikitStatus uikit_settings_get_##NAME(const char* key, CTYPE fallback, EXPR* out) {                \
        UIKIT_CAPI_NOT_NULL(key, "key");                                                               \
        UIKIT_CAPI_NOT_NULL(out, "out");                                                               \
        return guarded([&]() -> UikitStatus {                                                          \
            if (UikitStatus s = checkUi()) return s;                                                   \
            Settings& st = g_app->app->settings();                                                     \
            *out = SETTINGS_CONVERT_##NAME;                                                            \
            return UIKIT_OK;                                                                           \
        });                                                                                            \
    }
#define SETTINGS_CONVERT_int st.getInt(key, fallback)
#define SETTINGS_CONVERT_double st.getDouble(key, fallback)
#define SETTINGS_CONVERT_bool st.getBool(key, fallback)
UIKIT_SETTINGS_GET(int, int32_t, int32_t)
UIKIT_SETTINGS_GET(double, double, double)
UIKIT_SETTINGS_GET(bool, bool, bool)

UikitStatus uikit_settings_get_string(const char* key, const char* fallback, const char** out) {
    UIKIT_CAPI_NOT_NULL(key, "key");
    UIKIT_CAPI_NOT_NULL(out, "out");
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        *out = transient(g_app->app->settings().getString(key, str(fallback)));
        return UIKIT_OK;
    });
}
#define UIKIT_SETTINGS_SET(NAME, CTYPE, CONV)                                    \
    UikitStatus uikit_settings_set_##NAME(const char* key, CTYPE value) {        \
        UIKIT_CAPI_NOT_NULL(key, "key");                                         \
        return guarded([&]() -> UikitStatus {                                    \
            if (UikitStatus s = checkUi()) return s;                             \
            g_app->app->settings().set(key, CONV);                               \
            return UIKIT_OK;                                                     \
        });                                                                      \
    }
UIKIT_SETTINGS_SET(int, int32_t, static_cast<int>(value))
UIKIT_SETTINGS_SET(double, double, value)
UIKIT_SETTINGS_SET(bool, bool, value)
UIKIT_SETTINGS_SET(string, const char*, std::string_view(value ? value : ""))

UikitStatus uikit_settings_remove(const char* key) {
    UIKIT_CAPI_NOT_NULL(key, "key");
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        g_app->app->settings().remove(key);
        return UIKIT_OK;
    });
}
UikitStatus uikit_settings_contains(const char* key, bool* out) {
    UIKIT_CAPI_NOT_NULL(key, "key");
    UIKIT_CAPI_NOT_NULL(out, "out");
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        *out = g_app->app->settings().contains(key);
        return UIKIT_OK;
    });
}

// --- State --------------------------------------------------------------------------------------------------------
}  // extern "C"
namespace {
UikitState* newState(Value v) {
    return guardedPtr<UikitState>([&]() -> UikitState* { return new UikitState{std::make_shared<State>(std::move(v))}; });
}
UikitStatus checkState(UikitState* s) {
    if (!s || !s->state) return fail(UIKIT_ERR_INVALID_ARGUMENT, "state handle is NULL");
    return checkUi();
}
template <class T>
UikitStatus setState(UikitState* s, T value, UikitStateKind kind) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus st = checkState(s)) return st;
        if (s->state->kind() != kind) return fail(UIKIT_ERR_TYPE_MISMATCH, "the state holds a different kind of value");
        s->state->set(Value(std::move(value)));
        return UIKIT_OK;
    });
}
template <class T>
UikitStatus getState(UikitState* s, UikitStateKind kind, const std::function<void(const T&)>& out) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus st = checkState(s)) return st;
        if (s->state->kind() != kind) return fail(UIKIT_ERR_TYPE_MISMATCH, "the state holds a different kind of value");
        out(std::get<T>(s->state->value));
        return UIKIT_OK;
    });
}
}  // namespace
extern "C" {

UikitState* uikit_state_new_bool(bool v) { return newState(Value(v)); }
UikitState* uikit_state_new_int(int32_t v) { return newState(Value(v)); }
UikitState* uikit_state_new_double(double v) { return newState(Value(v)); }
UikitState* uikit_state_new_string(const char* v) { return newState(Value(str(v))); }
UikitState* uikit_state_retain(UikitState* s) {
    if (!s) return nullptr;
    return new UikitState{s->state};
}
void uikit_state_release(UikitState* s) { delete s; }
UikitStateKind uikit_state_kind(UikitState* s) { return s && s->state ? s->state->kind() : UIKIT_STATE_BOOL; }
UikitStatus uikit_state_set_bool(UikitState* s, bool v) { return setState<bool>(s, v, UIKIT_STATE_BOOL); }
UikitStatus uikit_state_set_int(UikitState* s, int32_t v) { return setState<int32_t>(s, v, UIKIT_STATE_INT); }
UikitStatus uikit_state_set_double(UikitState* s, double v) { return setState<double>(s, v, UIKIT_STATE_DOUBLE); }
UikitStatus uikit_state_set_string(UikitState* s, const char* v) { return setState<std::string>(s, str(v), UIKIT_STATE_STRING); }
UikitStatus uikit_state_get_bool(UikitState* s, bool* out) {
    UIKIT_CAPI_NOT_NULL(out, "out");
    return getState<bool>(s, UIKIT_STATE_BOOL, [&](const bool& v) { *out = v; });
}
UikitStatus uikit_state_get_int(UikitState* s, int32_t* out) {
    UIKIT_CAPI_NOT_NULL(out, "out");
    return getState<int32_t>(s, UIKIT_STATE_INT, [&](const int32_t& v) { *out = v; });
}
UikitStatus uikit_state_get_double(UikitState* s, double* out) {
    UIKIT_CAPI_NOT_NULL(out, "out");
    return getState<double>(s, UIKIT_STATE_DOUBLE, [&](const double& v) { *out = v; });
}
UikitStatus uikit_state_get_string(UikitState* s, const char** out) {
    UIKIT_CAPI_NOT_NULL(out, "out");
    return getState<std::string>(s, UIKIT_STATE_STRING, [&](const std::string& v) { *out = transient(v); });
}

UikitStatus uikit_state_observe(UikitState* s, UikitStateFn fn, void* ud, UikitDestroyFn destroy, uint64_t* out_id) {
    auto cb = std::make_shared<Callback<UikitStateFn>>(fn, ud, destroy);
    if (!fn) return fail(UIKIT_ERR_INVALID_ARGUMENT, "fn is NULL");
    return guarded([&]() -> UikitStatus {
        if (UikitStatus st = checkState(s)) return st;
        std::weak_ptr<State> weak = s->state;
        auto id = s->state->observe(nullptr, [cb, weak](const Value&) {
            if (auto st = weak.lock()) {
                UikitState borrowed{st};
                cb->fn(&borrowed, cb->userData);
            }
            return true;
        });
        if (out_id) *out_id = id;
        return UIKIT_OK;
    });
}
UikitStatus uikit_state_unobserve(UikitState* s, uint64_t id) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus st = checkState(s)) return st;
        return s->state->unobserve(id) ? UIKIT_OK : fail(UIKIT_ERR_NOT_FOUND, "no such observer");
    });
}

}  // extern "C"
