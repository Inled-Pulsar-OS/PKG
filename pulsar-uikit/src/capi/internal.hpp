// Internal helpers of the C API layer (not installed). Everything here runs on the UI thread.
#pragma once

#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <variant>
#include <vector>

#include "uikit/app.hpp"
#include "uikit/uikit.hpp"
#include "uikit/uikit_c.h"
#include "uikit/window.hpp"

namespace uikit::capi {

// --- errors ------------------------------------------------------------------------------------------------------
UikitStatus fail(UikitStatus status, const std::string& message);
const char* transient(std::string text);

/// Runs `f`, converting exceptions into UIKIT_ERR_INTERNAL.
template <class F>
UikitStatus guarded(F&& f) {
    try {
        return f();
    } catch (const std::exception& e) {
        return fail(UIKIT_ERR_INTERNAL, e.what());
    } catch (...) {
        return fail(UIKIT_ERR_INTERNAL, "unknown C++ exception");
    }
}
template <class T, class F>
T* guardedPtr(F&& f) {
    try {
        return f();
    } catch (const std::exception& e) {
        fail(UIKIT_ERR_INTERNAL, e.what());
    } catch (...) {
        fail(UIKIT_ERR_INTERNAL, "unknown C++ exception");
    }
    return nullptr;
}

// --- app and thread --------------------------------------------------------------------------------------------
}  // namespace uikit::capi

struct UikitApp {
    std::unique_ptr<uikit::App> app;
    std::thread::id uiThread;
};

namespace uikit::capi {

UikitApp* currentApp();
/// UIKIT_OK when called on the UI thread of a live app.
UikitStatus checkUi();

// --- callbacks -------------------------------------------------------------------------------------------------
/// A (fn, user_data, destroy) triple that calls destroy(user_data) when the last copy goes away.
template <class Fn>
struct Callback {
    Fn fn;
    void* userData;
    UikitDestroyFn destroy;
    Callback(Fn f, void* ud, UikitDestroyFn d) : fn(f), userData(ud), destroy(d) {}
    Callback(const Callback&) = delete;
    Callback& operator=(const Callback&) = delete;
    ~Callback() {
        if (destroy) destroy(userData);
    }
};
template <class Fn>
using CallbackPtr = std::shared_ptr<Callback<Fn>>;
/// nullptr (after running `destroy`) when `fn` is NULL.
template <class Fn>
CallbackPtr<Fn> makeCallback(Fn fn, void* ud, UikitDestroyFn destroy) {
    auto cb = std::make_shared<Callback<Fn>>(fn, ud, destroy);
    if (!fn) return nullptr;  // `cb` dies here and runs destroy
    return cb;
}

// --- values and state ------------------------------------------------------------------------------------------
using Value = std::variant<bool, std::int32_t, double, std::string>;

struct State : std::enable_shared_from_this<State> {
    explicit State(Value v) : value(std::move(v)) {}
    [[nodiscard]] UikitStateKind kind() const { return static_cast<UikitStateKind>(value.index()); }
    /// Notifies observers except `origin`. Returns false if the value did not change.
    bool set(Value v, const void* origin = nullptr);
    std::uint64_t observe(const void* owner, std::function<bool(const Value&)> fn);  ///< fn returns false to unsubscribe
    bool unobserve(std::uint64_t id);

    Value value;
    struct Observer {
        std::uint64_t id;
        const void* owner;
        std::function<bool(const Value&)> fn;
    };
    std::vector<Observer> observers;
    std::uint64_t nextId = 1;
};

/// Per-widget extras for value controls: the user's change callback and the states bound to the widget.
struct Hub {
    std::function<void(const Value&)> user;
    std::vector<std::shared_ptr<State>> bound;      ///< value bindings: user changes are written back into these
    std::vector<std::shared_ptr<State>> keepAlive;  ///< one-way bindings (enabled, visible)
};
Hub& hubFor(uikit::Widget& widget);

// --- handles ---------------------------------------------------------------------------------------------------
std::shared_ptr<uikit::Widget> adopt(std::shared_ptr<uikit::Widget> node);

/// Creates a node whose destruction also drops its Hub.
template <class T, class... Args>
std::shared_ptr<T> newNode(Args&&... args);
void dropHub(const uikit::Widget* widget);
template <class T, class... Args>
std::shared_ptr<T> newNode(Args&&... args) {
    return std::shared_ptr<T>(new T(std::forward<Args>(args)...), [](T* p) {
        dropHub(p);
        delete p;
    });
}

struct WinState {
    uikit::Window* window = nullptr;
    bool alive = true;
    CallbackPtr<UikitBoolResultFn> closeRequested;
    CallbackPtr<UikitVoidFn> closed;
    CallbackPtr<UikitPathsFn> dropped;
    void releaseCallbacks() {
        closeRequested.reset();
        closed.reset();
        dropped.reset();
    }
};

}  // namespace uikit::capi

struct UikitWidget {
    std::shared_ptr<uikit::Widget> node;
    explicit UikitWidget(std::shared_ptr<uikit::Widget> n);
    ~UikitWidget();
};
struct UikitWindow {
    std::shared_ptr<uikit::capi::WinState> state;
    explicit UikitWindow(std::shared_ptr<uikit::capi::WinState> s);
    ~UikitWindow();
};
struct UikitMenu {
    std::vector<uikit::MenuItem> items;
};
struct UikitState {
    std::shared_ptr<uikit::capi::State> state;
};

namespace uikit::capi {

/// Drops the references of every live handle (called while the app is still alive).
void orphanHandles();
void registerWindow(const std::shared_ptr<WinState>& s);
void markWindowsDead();

inline Color fromRgba(UikitColor c) {
    return Color::rgb8(static_cast<int>((c >> 24) & 0xff), static_cast<int>((c >> 16) & 0xff),
                       static_cast<int>((c >> 8) & 0xff), static_cast<float>(c & 0xff) / 255.0f);
}
inline UikitColor toRgba(const Color& c) { return c.toRGBA8(); }

UikitWidget* wrap(std::shared_ptr<Widget> node);

/// Resolves a widget handle to node type T and runs f(T&). Reports the failure otherwise.
template <class T, class F>
UikitStatus withWidget(UikitWidget* handle, F&& f) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        if (!handle) return fail(UIKIT_ERR_INVALID_ARGUMENT, "widget handle is NULL");
        if (!handle->node) return fail(UIKIT_ERR_CLOSED, "widget handle is no longer valid (the app was freed)");
        T* node = dynamic_cast<T*>(handle->node.get());
        if (!node) return fail(UIKIT_ERR_TYPE_MISMATCH, "the widget is not of the kind this function needs");
        if constexpr (std::is_void_v<std::invoke_result_t<F, T&>>) {
            f(*node);
            return UIKIT_OK;
        } else {
            return f(*node);
        }
    });
}

template <class F>
UikitStatus withWindow(UikitWindow* handle, F&& f) {
    return guarded([&]() -> UikitStatus {
        if (UikitStatus s = checkUi()) return s;
        if (!handle) return fail(UIKIT_ERR_INVALID_ARGUMENT, "window handle is NULL");
        if (!handle->state || !handle->state->alive) return fail(UIKIT_ERR_CLOSED, "the window is closed");
        if constexpr (std::is_void_v<std::invoke_result_t<F, uikit::Window&>>) {
            f(*handle->state->window);
            return UIKIT_OK;
        } else {
            return f(*handle->state->window);
        }
    });
}

#define UIKIT_CAPI_NOT_NULL(p, what) \
    if (!(p)) return ::uikit::capi::fail(UIKIT_ERR_INVALID_ARGUMENT, what " is NULL")

inline std::string str(const char* s) { return s ? std::string(s) : std::string(); }

}  // namespace uikit::capi
