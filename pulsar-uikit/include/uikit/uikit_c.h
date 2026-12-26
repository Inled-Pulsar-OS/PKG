/*
 * uikit_c.h - the stable C API of pulsar-uikit.
 *
 * Link with libuikit_c (pkg-config: uikit-c). This header is plain C99 (usable from C++ too) and is the
 * only interface the Python and Rust bindings rely on. It does not depend on the layout of any C++ type.
 *
 * ABI VERSION
 *   UIKIT_C_ABI_VERSION is (major << 16) | minor. Within one major version functions and enumerators are only
 *   ever added, never removed or changed; structs passed by pointer carry a size field. The shared object is
 *   libuikit_c.so.<major>. See docs/bindings/abi-policy.md.
 *
 * THREADS
 *   uikit is single-threaded. Every function must be called on the thread that created the UikitApp (the UI
 *   thread), with ONE exception: uikit_post(), which may be called from any thread and runs its callback on
 *   the UI thread. Anything else from another thread fails with UIKIT_ERR_WRONG_THREAD.
 *
 * ERRORS
 *   Functions return UikitStatus (UIKIT_OK == 0). Functions that create something return a pointer, or NULL
 *   on failure. On failure uikit_last_error() describes what went wrong (per-thread, valid until the next
 *   uikit call that fails on the same thread). No function ever lets a C++ exception escape.
 *
 * OWNERSHIP
 *   - Every UikitWidget / UikitWindow / UikitMenu / UikitState you obtain from a *_new or *_retain function
 *     is a handle YOU own: release it exactly once with its *_release function. Releasing a handle never
 *     destroys a widget that is still part of a window: containers and windows keep their own reference.
 *   - Adding a widget to a container, window or popover shares it; you may release your handle right away.
 *   - A UikitApp is freed with uikit_app_free(); do that after run() returned and after releasing the handles
 *     you still hold (handles released afterwards are harmless but pointless).
 *   - Strings you pass in are copied. Strings returned as `const char *` are TRANSIENT: valid until the next
 *     uikit call on this thread that returns a string. Copy them immediately.
 *
 * CALLBACKS
 *   A callback is a (fn, user_data, destroy) triple. `destroy(user_data)` is optional (may be NULL); it runs on
 *   the UI thread when the callback is replaced, cleared (fn == NULL) or its owner (widget, window, state,
 *   menu) is destroyed, and when the app is freed. Callbacks run on the UI thread. Do not call
 *   uikit_app_free() from inside a callback.
 */
#ifndef UIKIT_C_H
#define UIKIT_C_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define UIKIT_C_API __attribute__((visibility("default")))
#else
#define UIKIT_C_API
#endif

/* ---- Version ------------------------------------------------------------------------------------------------ */

#define UIKIT_C_ABI_VERSION_MAJOR 1
#define UIKIT_C_ABI_VERSION_MINOR 0
#define UIKIT_C_ABI_VERSION ((UIKIT_C_ABI_VERSION_MAJOR << 16) | UIKIT_C_ABI_VERSION_MINOR)

/** The ABI version the loaded library was built with (same encoding as UIKIT_C_ABI_VERSION). */
UIKIT_C_API uint32_t uikit_c_abi_version(void);
/** True when the loaded library can serve a program built against `expected` (same major, library minor >= expected minor). */
UIKIT_C_API bool uikit_c_abi_compatible(uint32_t expected);
/** Version of the pulsar-uikit release that provides this library, e.g. "0.5.0". Static string. */
UIKIT_C_API const char* uikit_version_string(void);

/** Put this at the start of main() to fail early on a mismatched library. */
#define UIKIT_C_CHECK_ABI() uikit_c_abi_compatible(UIKIT_C_ABI_VERSION)

/* ---- Errors ------------------------------------------------------------------------------------------------- */

typedef enum UikitStatus {
    UIKIT_OK = 0,
    UIKIT_ERR_INVALID_ARGUMENT = 1,  /* NULL where a value is required, index out of range, bad enum value */
    UIKIT_ERR_WRONG_THREAD = 2,      /* called off the UI thread */
    UIKIT_ERR_NO_APP = 3,            /* no UikitApp exists (or it was freed) */
    UIKIT_ERR_APP_EXISTS = 4,        /* only one UikitApp may exist at a time */
    UIKIT_ERR_NO_DISPLAY = 5,        /* no DISPLAY / WAYLAND_DISPLAY / SDL_VIDEO_DRIVER to open windows on */
    UIKIT_ERR_TYPE_MISMATCH = 6,     /* the widget (or state) is not of the kind this call needs */
    UIKIT_ERR_CLOSED = 7,            /* the window was already closed */
    UIKIT_ERR_NOT_FOUND = 8,
    UIKIT_ERR_ABI_MISMATCH = 9,      /* struct_size smaller than the fields the library needs */
    UIKIT_ERR_FAILED = 10,           /* the operation itself failed (image could not be loaded...) */
    UIKIT_ERR_INTERNAL = 11          /* a C++ exception was caught at the boundary */
} UikitStatus;

/** Message of the last failure on this thread ("" if none). Transient string. */
UIKIT_C_API const char* uikit_last_error(void);
/** Status code of the last failure on this thread (UIKIT_OK if none). */
UIKIT_C_API UikitStatus uikit_last_status(void);
UIKIT_C_API void uikit_clear_error(void);
/** "UIKIT_ERR_WRONG_THREAD" and so on. Static string. */
UIKIT_C_API const char* uikit_status_name(UikitStatus status);

/* ---- Handles and callbacks ---------------------------------------------------------------------------------- */

typedef struct UikitApp UikitApp;
typedef struct UikitWindow UikitWindow;
typedef struct UikitWidget UikitWidget;  /* every widget kind: label, button, stacks, ... */
typedef struct UikitMenu UikitMenu;      /* a menu description (items), copied into the widget that uses it */
typedef struct UikitState UikitState;    /* observable value, see "State" */

typedef void (*UikitDestroyFn)(void* user_data);
typedef void (*UikitVoidFn)(void* user_data);
typedef void (*UikitBoolFn)(bool value, void* user_data);
typedef void (*UikitIntFn)(int32_t value, void* user_data);
typedef void (*UikitDoubleFn)(double value, void* user_data);
typedef void (*UikitStringFn)(const char* value, void* user_data);
/** Return false to keep the window open. */
typedef bool (*UikitBoolResultFn)(void* user_data);
/** `paths` are UTF-8, valid only during the call; n == 0 means cancelled. */
typedef void (*UikitPathsFn)(const char* const* paths, size_t n, void* user_data);
/** `state` is borrowed: valid only during the call; uikit_state_retain() to keep it. */
typedef void (*UikitStateFn)(UikitState* state, void* user_data);

/** Colours are 0xRRGGBBAA. */
typedef uint32_t UikitColor;
#define UIKIT_RGBA(r, g, b, a) \
    ((((uint32_t)(r)&0xffu) << 24) | (((uint32_t)(g)&0xffu) << 16) | (((uint32_t)(b)&0xffu) << 8) | ((uint32_t)(a)&0xffu))
#define UIKIT_RGB(r, g, b) UIKIT_RGBA(r, g, b, 255)

/* ---- Enumerations ------------------------------------------------------------------------------------------- */

typedef enum UikitAppearanceMode { UIKIT_APPEARANCE_SYSTEM = 0, UIKIT_APPEARANCE_LIGHT = 1, UIKIT_APPEARANCE_DARK = 2 } UikitAppearanceMode;
typedef enum UikitTriState { UIKIT_DEFAULT = -1, UIKIT_OFF = 0, UIKIT_ON = 1 } UikitTriState;

typedef enum UikitTextStyle {
    UIKIT_TEXT_LARGE_TITLE = 0, UIKIT_TEXT_TITLE1, UIKIT_TEXT_TITLE2, UIKIT_TEXT_TITLE3, UIKIT_TEXT_HEADLINE,
    UIKIT_TEXT_BODY, UIKIT_TEXT_CALLOUT, UIKIT_TEXT_SUBHEADLINE, UIKIT_TEXT_FOOTNOTE, UIKIT_TEXT_CAPTION
} UikitTextStyle;
typedef enum UikitLabelColor {
    UIKIT_LABEL_PRIMARY = 0, UIKIT_LABEL_SECONDARY, UIKIT_LABEL_TERTIARY, UIKIT_LABEL_ACCENT, UIKIT_LABEL_DESTRUCTIVE,
    UIKIT_LABEL_ON_ACCENT
} UikitLabelColor;
typedef enum UikitTextAlign { UIKIT_ALIGN_LEADING = 0, UIKIT_ALIGN_CENTER = 1, UIKIT_ALIGN_TRAILING = 2 } UikitTextAlign;
typedef enum UikitFontWeight {
    UIKIT_WEIGHT_THIN = 200, UIKIT_WEIGHT_LIGHT = 300, UIKIT_WEIGHT_REGULAR = 400, UIKIT_WEIGHT_MEDIUM = 500,
    UIKIT_WEIGHT_SEMIBOLD = 600, UIKIT_WEIGHT_BOLD = 700
} UikitFontWeight;
typedef enum UikitButtonStyle {
    UIKIT_BUTTON_DEFAULT = 0, UIKIT_BUTTON_PROMINENT, UIKIT_BUTTON_BORDERLESS, UIKIT_BUTTON_DESTRUCTIVE, UIKIT_BUTTON_GLASS
} UikitButtonStyle;
typedef enum UikitControlSize { UIKIT_CONTROL_SMALL = 0, UIKIT_CONTROL_REGULAR, UIKIT_CONTROL_LARGE } UikitControlSize;
typedef enum UikitTextFieldStyle { UIKIT_TEXT_FIELD_ROUNDED = 0, UIKIT_TEXT_FIELD_SEARCH, UIKIT_TEXT_FIELD_PLAIN } UikitTextFieldStyle;
typedef enum UikitContentMode { UIKIT_CONTENT_FIT = 0, UIKIT_CONTENT_FILL, UIKIT_CONTENT_STRETCH } UikitContentMode;
typedef enum UikitScrollAxes { UIKIT_SCROLL_VERTICAL = 0, UIKIT_SCROLL_HORIZONTAL, UIKIT_SCROLL_BOTH } UikitScrollAxes;
typedef enum UikitPopupEdge { UIKIT_EDGE_BELOW = 0, UIKIT_EDGE_ABOVE, UIKIT_EDGE_RIGHT, UIKIT_EDGE_LEFT } UikitPopupEdge;
typedef enum UikitSidebarSelectionStyle { UIKIT_SIDEBAR_NEUTRAL = 0, UIKIT_SIDEBAR_ACCENT } UikitSidebarSelectionStyle;
/** Bit set for uikit_widget_fill(). */
typedef enum UikitAxisFlags { UIKIT_AXIS_HORIZONTAL = 1, UIKIT_AXIS_VERTICAL = 2 } UikitAxisFlags;

typedef enum UikitWidgetKind {
    UIKIT_KIND_UNKNOWN = 0, UIKIT_KIND_STACK, UIKIT_KIND_ZSTACK, UIKIT_KIND_SPACER, UIKIT_KIND_DIVIDER, UIKIT_KIND_LABEL,
    UIKIT_KIND_BUTTON, UIKIT_KIND_TOGGLE, UIKIT_KIND_CHECKBOX, UIKIT_KIND_SLIDER, UIKIT_KIND_TEXT_FIELD,
    UIKIT_KIND_SEGMENTED, UIKIT_KIND_PICKER, UIKIT_KIND_PROGRESS, UIKIT_KIND_IMAGE, UIKIT_KIND_ICON,
    UIKIT_KIND_SCROLL_VIEW, UIKIT_KIND_MENU_BUTTON, UIKIT_KIND_POPOVER, UIKIT_KIND_SPLIT_VIEW, UIKIT_KIND_SIDEBAR, UIKIT_KIND_TOOLBAR
} UikitWidgetKind;

typedef enum UikitKey {  /* the keys uikit_widget_send_key() understands (values follow uikit::Key) */
    UIKIT_KEY_UNKNOWN = 0, UIKIT_KEY_ENTER, UIKIT_KEY_ESCAPE, UIKIT_KEY_BACKSPACE, UIKIT_KEY_TAB, UIKIT_KEY_SPACE,
    UIKIT_KEY_DELETE, UIKIT_KEY_INSERT, UIKIT_KEY_LEFT, UIKIT_KEY_RIGHT, UIKIT_KEY_UP, UIKIT_KEY_DOWN,
    UIKIT_KEY_HOME, UIKIT_KEY_END, UIKIT_KEY_PAGE_UP, UIKIT_KEY_PAGE_DOWN
} UikitKey;
typedef enum UikitModifiers { UIKIT_MOD_NONE = 0, UIKIT_MOD_SHIFT = 1, UIKIT_MOD_CTRL = 2, UIKIT_MOD_ALT = 4, UIKIT_MOD_SUPER = 8 } UikitModifiers;

/* ---- Icons (Ionicons) --------------------------------------------------------------------------------------- */

typedef enum UikitIconStyle { UIKIT_ICON_STYLE_OUTLINE = 0, UIKIT_ICON_STYLE_FILLED = 1 } UikitIconStyle;

/* Generated from include/uikit/icon.hpp by tools/gen_c_icons.py; the values never change, new ones are appended. */
/* BEGIN GENERATED ICONS */
typedef enum UikitIconValue {
    UIKIT_ICON_NONE = 0,
    UIKIT_ICON_CHECKMARK = 1,
    UIKIT_ICON_XMARK = 2,
    UIKIT_ICON_PLUS = 3,
    UIKIT_ICON_MINUS = 4,
    UIKIT_ICON_ELLIPSIS = 5,
    UIKIT_ICON_CHEVRON_LEFT = 6,
    UIKIT_ICON_CHEVRON_RIGHT = 7,
    UIKIT_ICON_CHEVRON_UP = 8,
    UIKIT_ICON_CHEVRON_DOWN = 9,
    UIKIT_ICON_CHEVRON_UP_DOWN = 10,
    UIKIT_ICON_ARROW_LEFT = 11,
    UIKIT_ICON_ARROW_RIGHT = 12,
    UIKIT_ICON_ARROW_UP = 13,
    UIKIT_ICON_ARROW_DOWN = 14,
    UIKIT_ICON_MAGNIFIER = 15,
    UIKIT_ICON_GEAR = 16,
    UIKIT_ICON_SIDEBAR = 17,
    UIKIT_ICON_INFO = 18,
    UIKIT_ICON_BELL = 19,
    UIKIT_ICON_PERSON = 20,
    UIKIT_ICON_PERSON_CIRCLE = 21,
    UIKIT_ICON_WIFI = 22,
    UIKIT_ICON_BLUETOOTH = 23,
    UIKIT_ICON_GLOBE = 24,
    UIKIT_ICON_MOON = 25,
    UIKIT_ICON_SUN = 26,
    UIKIT_ICON_LOCK = 27,
    UIKIT_ICON_PAINTBRUSH = 28,
    UIKIT_ICON_DISPLAY = 29,
    UIKIT_ICON_BATTERY = 30,
    UIKIT_ICON_SPEAKER = 31,
    UIKIT_ICON_HEART = 32,
    UIKIT_ICON_STAR = 33,
    UIKIT_ICON_FOLDER = 34,
    UIKIT_ICON_DOCUMENT = 35,
    UIKIT_ICON_TRASH = 36,
    UIKIT_ICON_SHARE = 37,
    UIKIT_ICON_HOUSE = 38,
    UIKIT_ICON_CLOCK = 39,
    UIKIT_ICON_HAND = 40,
    UIKIT_ICON_KEYBOARD = 41,
    UIKIT_ICON_PHOTO = 42,
    UIKIT_ICON_SQUARE = 43,
    UIKIT_ICON_CIRCLE = 44,
    UIKIT_ICON_GRID = 45,
    UIKIT_ICON_LIST = 46,
    UIKIT_ICON_BOLT = 47,
    UIKIT_ICON_CLOUD = 48,
    UIKIT_ICON_ENVELOPE = 49,
    UIKIT_ICON_CALENDAR = 50,
    UIKIT_ICON_PENCIL = 51,
    UIKIT_ICON_HEART_FILL = 52,
    UIKIT_ICON_IMPORT = 53,
    UIKIT_ICON_ZOOM_IN = 54,
    UIKIT_ICON_ZOOM_OUT = 55,
    UIKIT_ICON_PLAY = 56,
    UIKIT_ICON_PAUSE = 57,
    UIKIT_ICON_SKIP_BACK = 58,
    UIKIT_ICON_SKIP_FORWARD = 59,
    UIKIT_ICON_BACKWARD = 60,
    UIKIT_ICON_FORWARD = 61,
    UIKIT_ICON_EXPAND = 62,
    UIKIT_ICON_CONTRACT = 63,
    UIKIT_ICON_SPEAKER_SLASH = 64,
    UIKIT_ICON_FILM = 65,
    UIKIT_ICON_REPEAT = 66,
    UIKIT_ICON_ARROW_DOWN_CIRCLE = 67,
    UIKIT_ICON_MUSIC_NOTE = 68,
    UIKIT_ICON_HARD_DRIVE = 69,
    UIKIT_ICON_EJECT = 70,
    UIKIT_ICON_COLUMNS = 71,
    UIKIT_ICON_TAG = 72,
    UIKIT_ICON_DOC_ON_DOC = 73,
    UIKIT_ICON_FOLDER_PLUS = 74,
    UIKIT_ICON_ARROW_UP_RIGHT = 75,
    UIKIT_ICON_TERMINAL = 76,
    UIKIT_ICON_MOUSE = 77,
    UIKIT_ICON_ACCESSIBILITY = 78,
    UIKIT_ICON_NETWORK = 79,
    UIKIT_ICON_WINDOWS = 80,
    UIKIT_ICON_HOURGLASS = 81,
    UIKIT_ICON_SHIELD = 82,
    UIKIT_ICON_PRINTER = 83,
    UIKIT_ICON_SPARKLES = 84,
    UIKIT_ICON_CAPTIONS = 85,
    UIKIT_ICON_LIBRARY = 86,
    UIKIT_ICON_SHUFFLE = 87,
    UIKIT_ICON_REPEAT_ONE = 88,
    UIKIT_ICON_ALBUM = 89,
    UIKIT_ICON_USB_DRIVE = 90,
    UIKIT_ICON_MULTIPLY = 91,
    UIKIT_ICON_DIVIDE = 92,
    UIKIT_ICON_EQUAL = 93,
    UIKIT_ICON_PLUS_MINUS = 94,
    UIKIT_ICON_DELETE_LEFT = 95,
    UIKIT_ICON_FUNCTION = 96,
    UIKIT_ICON_GEAR_FILL = 97,
    UIKIT_ICON_BELL_BADGE_FILL = 98,
    UIKIT_ICON_SPEAKER_WAVE3_FILL = 99,
    UIKIT_ICON_APPEARANCE_HALF = 100,
    UIKIT_ICON_DOCK = 101,
    UIKIT_ICON_SUN_FILL = 102,
    UIKIT_ICON_HAND_FILL = 103,
    UIKIT_ICON_KEYBOARD_FILL = 104,
    UIKIT_ICON_MOUSE_FILL = 105,
    UIKIT_ICON_PRINTER_FILL = 106,
    UIKIT_ICON_PEOPLE = 107,
    UIKIT_ICON_CLOCK_FILL = 108,
    UIKIT_ICON_GRID_FILL = 109,
    UIKIT_ICON_POWER = 110,
    UIKIT_ICON_PERSON_CIRCLE_FILL = 111,
    UIKIT_ICON_GALLERY = 112
} UikitIconValue;
/* END GENERATED ICONS */
typedef uint16_t UikitIcon;
/** Number of defined icons (the highest UIKIT_ICON_* value + 1). Newer libraries may know more. */
UIKIT_C_API uint32_t uikit_icon_count(void);
/** Looks an icon up by its lower-case C++ name ("gear", "person_circle"); UIKIT_ICON_NONE when unknown. */
UIKIT_C_API UikitIcon uikit_icon_from_name(const char* name);

/* ---- App ---------------------------------------------------------------------------------------------------- */

/**
 * Creates the one application object and makes the calling thread the UI thread. `name` picks the settings
 * directory (~/.config/uikit/<name>/); `desktop_id` is the reverse-DNS id of the .desktop file (may be NULL).
 * Returns NULL with UIKIT_ERR_NO_DISPLAY / UIKIT_ERR_APP_EXISTS when it cannot be created.
 */
UIKIT_C_API UikitApp* uikit_app_new(const char* name, const char* desktop_id);
/** Destroys windows, widgets' native state and every pending callback. Call after uikit_app_run() returned. */
UIKIT_C_API void uikit_app_free(UikitApp* app);
/** Runs the event loop until the last window closes or uikit_app_quit(); returns the exit code. */
UIKIT_C_API int uikit_app_run(UikitApp* app);
UIKIT_C_API UikitStatus uikit_app_quit(UikitApp* app, int exit_code);
UIKIT_C_API UikitStatus uikit_app_set_keep_alive(UikitApp* app, bool keep_alive);
/** True when called on the UI thread of the current app. */
UIKIT_C_API bool uikit_is_ui_thread(void);

/**
 * Runs `fn` on the UI thread at the next loop iteration. The ONLY function that may be called from any thread.
 * Fails with UIKIT_ERR_NO_APP when no app exists (then `destroy` is still called, on the calling thread).
 */
UIKIT_C_API UikitStatus uikit_post(UikitVoidFn fn, void* user_data, UikitDestroyFn destroy);
/** Runs `fn` on the UI thread after `seconds` (UI thread only). */
UIKIT_C_API UikitStatus uikit_after(double seconds, UikitVoidFn fn, void* user_data, UikitDestroyFn destroy);

/* ---- Windows ------------------------------------------------------------------------------------------------ */

enum {
    UIKIT_WINDOW_RESIZABLE = 1 << 0,
    UIKIT_WINDOW_INITIALLY_HIDDEN = 1 << 1,
    UIKIT_WINDOW_DIALOG = 1 << 2,         /* no title bar, rounded and clipped; you provide the buttons */
    UIKIT_WINDOW_BACKGROUND_BLUR = 1 << 3
};

typedef struct UikitWindowOptions {
    uint32_t struct_size;  /* set by uikit_window_options_init() */
    uint32_t flags;        /* UIKIT_WINDOW_* */
    const char* title;
    int32_t width, height;          /* points */
    int32_t min_width, min_height;
    float corner_radius;            /* negative: theme default */
    float background_opacity;
    const char* autosave_name;      /* remember size/maximized under this name; NULL or "" = don't */
    /* fields are only ever appended */
} UikitWindowOptions;

/** Fills defaults: 800x600, min 320x200, resizable, title "uikit". */
UIKIT_C_API void uikit_window_options_init(UikitWindowOptions* options);
/** `options` may be NULL for defaults. The window is shown when the loop runs unless INITIALLY_HIDDEN. */
UIKIT_C_API UikitWindow* uikit_window_new(UikitApp* app, const UikitWindowOptions* options);
UIKIT_C_API void uikit_window_release(UikitWindow* window);

UIKIT_C_API UikitStatus uikit_window_set_content(UikitWindow* window, UikitWidget* content);
UIKIT_C_API UikitStatus uikit_window_set_toolbar(UikitWindow* window, UikitWidget* toolbar);
UIKIT_C_API UikitStatus uikit_window_set_title(UikitWindow* window, const char* title);
UIKIT_C_API UikitStatus uikit_window_get_title(UikitWindow* window, const char** out_title);
UIKIT_C_API UikitStatus uikit_window_set_size(UikitWindow* window, float width, float height);
UIKIT_C_API UikitStatus uikit_window_get_size(UikitWindow* window, float* out_width, float* out_height);
UIKIT_C_API UikitStatus uikit_window_show(UikitWindow* window);
UIKIT_C_API UikitStatus uikit_window_hide(UikitWindow* window);
UIKIT_C_API UikitStatus uikit_window_raise(UikitWindow* window);
UIKIT_C_API UikitStatus uikit_window_close(UikitWindow* window);
UIKIT_C_API UikitStatus uikit_window_set_fullscreen(UikitWindow* window, bool fullscreen);
UIKIT_C_API bool uikit_window_is_open(UikitWindow* window);
/** Called when the user asks to close; return false to veto. uikit_window_close() is never vetoed. */
UIKIT_C_API UikitStatus uikit_window_on_close_requested(UikitWindow* window, UikitBoolResultFn fn, void* user_data, UikitDestroyFn destroy);
UIKIT_C_API UikitStatus uikit_window_on_closed(UikitWindow* window, UikitVoidFn fn, void* user_data, UikitDestroyFn destroy);
UIKIT_C_API UikitStatus uikit_window_on_files_dropped(UikitWindow* window, UikitPathsFn fn, void* user_data, UikitDestroyFn destroy);

/* ---- Dialogs and file pickers ------------------------------------------------------------------------------- */

/**
 * Shows an alert: a dialog window with `title`, `message` and one button per entry of `buttons`. `done(index)`
 * runs once, with the index of the pressed button (or -1 when the window was closed otherwise). It is not
 * modal: the rest of the app keeps running. `default_button` / `destructive_button` are indices or -1.
 */
UIKIT_C_API UikitStatus uikit_dialog_show(UikitWindow* parent, const char* title, const char* message,
                                          const char* const* buttons, size_t n_buttons, int default_button,
                                          int destructive_button, UikitIntFn done, void* user_data,
                                          UikitDestroyFn destroy);

typedef struct UikitFileFilter {
    const char* name;     /* "Images" */
    const char* pattern;  /* "png;jpg;jpeg", "*" for everything */
} UikitFileFilter;
UIKIT_C_API UikitStatus uikit_open_files(UikitWindow* parent, const UikitFileFilter* filters, size_t n_filters,
                                         bool multiple, UikitPathsFn done, void* user_data, UikitDestroyFn destroy);
UIKIT_C_API UikitStatus uikit_open_folder(UikitWindow* parent, UikitPathsFn done, void* user_data, UikitDestroyFn destroy);

/* ---- Theme -------------------------------------------------------------------------------------------------- */

UIKIT_C_API UikitStatus uikit_set_appearance_mode(UikitAppearanceMode mode);
UIKIT_C_API UikitStatus uikit_get_appearance_mode(UikitAppearanceMode* out_mode);
/** The effective appearance right now. */
UIKIT_C_API UikitStatus uikit_is_dark(bool* out_dark);
UIKIT_C_API UikitStatus uikit_set_accent_color(UikitColor accent);
UIKIT_C_API UikitStatus uikit_set_accent_follows_system(bool follow);
UIKIT_C_API UikitStatus uikit_get_accent_color(UikitColor* out_accent);
/** The macOS accent palette (Blue, Purple, Pink, Red, Orange, Yellow, Green, Graphite). */
UIKIT_C_API size_t uikit_accent_choice_count(void);
UIKIT_C_API UikitStatus uikit_accent_choice(size_t index, const char** out_name, UikitColor* out_color);

/* Jelly: elastic controls. The desktop's reduce-motion preference always wins. These persist in uikit.conf. */
UIKIT_C_API UikitStatus uikit_jelly_set_enabled(bool enabled);
UIKIT_C_API bool uikit_jelly_enabled(void);
UIKIT_C_API UikitStatus uikit_jelly_set_intensity(float intensity); /* 0..1.5 */
UIKIT_C_API float uikit_jelly_intensity(void);
UIKIT_C_API bool uikit_reduced_motion(void);
UIKIT_C_API bool uikit_jelly_active(void);

/* ---- i18n --------------------------------------------------------------------------------------------------- */

/** Translates the English source string; unknown text comes back unchanged. Transient string. */
UIKIT_C_API const char* uikit_tr(const char* text);
UIKIT_C_API const char* uikit_trc(const char* context, const char* text);
UIKIT_C_API const char* uikit_ntr(const char* singular, const char* plural, unsigned long n);
UIKIT_C_API UikitStatus uikit_i18n_add_domain(const char* domain);
UIKIT_C_API const char* uikit_i18n_language(void);

/* ---- Settings (per-app persistent key/value store) ---------------------------------------------------------- */

UIKIT_C_API UikitStatus uikit_settings_get_string(const char* key, const char* fallback, const char** out);
UIKIT_C_API UikitStatus uikit_settings_get_int(const char* key, int32_t fallback, int32_t* out);
UIKIT_C_API UikitStatus uikit_settings_get_double(const char* key, double fallback, double* out);
UIKIT_C_API UikitStatus uikit_settings_get_bool(const char* key, bool fallback, bool* out);
UIKIT_C_API UikitStatus uikit_settings_set_string(const char* key, const char* value);
UIKIT_C_API UikitStatus uikit_settings_set_int(const char* key, int32_t value);
UIKIT_C_API UikitStatus uikit_settings_set_double(const char* key, double value);
UIKIT_C_API UikitStatus uikit_settings_set_bool(const char* key, bool value);
UIKIT_C_API UikitStatus uikit_settings_remove(const char* key);
UIKIT_C_API UikitStatus uikit_settings_contains(const char* key, bool* out);

/* ---- State: a small observable value ------------------------------------------------------------------------ */
/*
 * A UikitState holds one bool, int, double or string. Setting it notifies the observers and every widget bound
 * to it (uikit_widget_bind); a bound control that the user changes writes back into the state. Programmatic
 * changes never re-enter the callback that caused them. Setting an equal value does not notify.
 */
typedef enum UikitStateKind { UIKIT_STATE_BOOL = 0, UIKIT_STATE_INT, UIKIT_STATE_DOUBLE, UIKIT_STATE_STRING } UikitStateKind;

UIKIT_C_API UikitState* uikit_state_new_bool(bool value);
UIKIT_C_API UikitState* uikit_state_new_int(int32_t value);
UIKIT_C_API UikitState* uikit_state_new_double(double value);
UIKIT_C_API UikitState* uikit_state_new_string(const char* value);
UIKIT_C_API UikitState* uikit_state_retain(UikitState* state);
UIKIT_C_API void uikit_state_release(UikitState* state);
UIKIT_C_API UikitStateKind uikit_state_kind(UikitState* state);
UIKIT_C_API UikitStatus uikit_state_set_bool(UikitState* state, bool value);
UIKIT_C_API UikitStatus uikit_state_set_int(UikitState* state, int32_t value);
UIKIT_C_API UikitStatus uikit_state_set_double(UikitState* state, double value);
UIKIT_C_API UikitStatus uikit_state_set_string(UikitState* state, const char* value);
UIKIT_C_API UikitStatus uikit_state_get_bool(UikitState* state, bool* out);
UIKIT_C_API UikitStatus uikit_state_get_int(UikitState* state, int32_t* out);
UIKIT_C_API UikitStatus uikit_state_get_double(UikitState* state, double* out);
UIKIT_C_API UikitStatus uikit_state_get_string(UikitState* state, const char** out);
/** Registers an observer; `*out_id` identifies it for uikit_state_unobserve(). Observers live as long as the state. */
UIKIT_C_API UikitStatus uikit_state_observe(UikitState* state, UikitStateFn fn, void* user_data, UikitDestroyFn destroy, uint64_t* out_id);
UIKIT_C_API UikitStatus uikit_state_unobserve(UikitState* state, uint64_t id);

/**
 * Binds a widget's main value to a state (the state's kind must fit): Label/Button text and TextField text
 * (string), Toggle/Checkbox (bool), Slider/ProgressBar (double), SegmentedControl/Picker selection (int).
 * The widget takes its current value from the state immediately. Bindings last as long as the widget.
 */
UIKIT_C_API UikitStatus uikit_widget_bind(UikitWidget* widget, UikitState* state);
/** Enabled while the bool state is true. */
UIKIT_C_API UikitStatus uikit_widget_bind_enabled(UikitWidget* widget, UikitState* state);
/** Visible while the bool state is true. */
UIKIT_C_API UikitStatus uikit_widget_bind_visible(UikitWidget* widget, UikitState* state);

/* ---- Widgets: common ---------------------------------------------------------------------------------------- */

UIKIT_C_API void uikit_widget_release(UikitWidget* widget);
/** A second handle to the same widget (release it separately). */
UIKIT_C_API UikitWidget* uikit_widget_retain(UikitWidget* widget);
UIKIT_C_API bool uikit_widget_same(UikitWidget* a, UikitWidget* b);
UIKIT_C_API UikitWidgetKind uikit_widget_kind(UikitWidget* widget);

UIKIT_C_API UikitStatus uikit_widget_set_padding(UikitWidget* widget, float top, float right, float bottom, float left);
/** Fixed size in points; a negative value removes the fixed size on that axis. */
UIKIT_C_API UikitStatus uikit_widget_set_size(UikitWidget* widget, float width, float height);
/** Negative values leave that bound unchanged. */
UIKIT_C_API UikitStatus uikit_widget_set_min_size(UikitWidget* widget, float width, float height);
UIKIT_C_API UikitStatus uikit_widget_set_max_size(UikitWidget* widget, float width, float height);
/** Grow to fill the free space along the given axes (UikitAxisFlags). */
UIKIT_C_API UikitStatus uikit_widget_fill(UikitWidget* widget, int axes);
UIKIT_C_API UikitStatus uikit_widget_set_flex(UikitWidget* widget, float flex);
UIKIT_C_API UikitStatus uikit_widget_set_enabled(UikitWidget* widget, bool enabled);
UIKIT_C_API UikitStatus uikit_widget_set_hidden(UikitWidget* widget, bool hidden);
UIKIT_C_API UikitStatus uikit_widget_set_opacity(UikitWidget* widget, float opacity);
UIKIT_C_API UikitStatus uikit_widget_set_tooltip(UikitWidget* widget, const char* text);
UIKIT_C_API UikitStatus uikit_widget_set_foreground(UikitWidget* widget, UikitColor color);
UIKIT_C_API UikitStatus uikit_widget_set_background(UikitWidget* widget, UikitColor color);
UIKIT_C_API UikitStatus uikit_widget_set_corner_radius(UikitWidget* widget, float radius);
/** Elastic deformation for this widget and the ones inside it: UIKIT_ON, UIKIT_OFF or UIKIT_DEFAULT (inherit). */
UIKIT_C_API UikitStatus uikit_widget_set_jelly(UikitWidget* widget, UikitTriState jelly);
/** 0 = flat, 1 = designed amount, up to 1.5; negative = inherit. */
UIKIT_C_API UikitStatus uikit_widget_set_jelly_intensity(UikitWidget* widget, float intensity);

/* Simulated input, for tests and accessibility tooling: goes through the widget's real key / text handlers. */
UIKIT_C_API UikitStatus uikit_widget_send_key(UikitWidget* widget, UikitKey key, int modifiers);
UIKIT_C_API UikitStatus uikit_widget_send_text(UikitWidget* widget, const char* utf8);

/* ---- Widgets: layout ---------------------------------------------------------------------------------------- */

UIKIT_C_API UikitWidget* uikit_vstack_new(float spacing);
UIKIT_C_API UikitWidget* uikit_hstack_new(float spacing);
UIKIT_C_API UikitWidget* uikit_zstack_new(void);
UIKIT_C_API UikitWidget* uikit_spacer_new(float min_length);
UIKIT_C_API UikitWidget* uikit_divider_new(void);
UIKIT_C_API UikitStatus uikit_stack_set_spacing(UikitWidget* stack, float spacing);
/** Alignment inside a stack: horizontal / vertical use UikitTextAlign values (leading, center, trailing = top, center, bottom). */
UIKIT_C_API UikitStatus uikit_stack_set_alignment(UikitWidget* stack, int horizontal, int vertical);
/** Containers: stacks, zstacks, forms, toolbars. The container shares the child. */
UIKIT_C_API UikitStatus uikit_container_add(UikitWidget* container, UikitWidget* child);
UIKIT_C_API UikitStatus uikit_container_remove(UikitWidget* container, UikitWidget* child);
UIKIT_C_API UikitStatus uikit_container_clear(UikitWidget* container);

UIKIT_C_API UikitWidget* uikit_scroll_view_new(UikitWidget* content);
UIKIT_C_API UikitStatus uikit_scroll_view_set_axes(UikitWidget* scroll_view, UikitScrollAxes axes);

/* ---- Widgets: text and controls ----------------------------------------------------------------------------- */

UIKIT_C_API UikitWidget* uikit_label_new(const char* text);
UIKIT_C_API UikitStatus uikit_label_set_text(UikitWidget* label, const char* text);
UIKIT_C_API UikitStatus uikit_label_get_text(UikitWidget* label, const char** out_text);
UIKIT_C_API UikitStatus uikit_label_set_style(UikitWidget* label, UikitTextStyle style);
UIKIT_C_API UikitStatus uikit_label_set_weight(UikitWidget* label, UikitFontWeight weight);
UIKIT_C_API UikitStatus uikit_label_set_color_role(UikitWidget* label, UikitLabelColor role);
UIKIT_C_API UikitStatus uikit_label_set_align(UikitWidget* label, UikitTextAlign align);
UIKIT_C_API UikitStatus uikit_label_set_line_limit(UikitWidget* label, int lines);
/** Shows the text as given (user data): turns off UI translation for this label. */
UIKIT_C_API UikitStatus uikit_label_set_verbatim(UikitWidget* label, bool verbatim);

UIKIT_C_API UikitWidget* uikit_button_new(const char* title);
UIKIT_C_API UikitStatus uikit_button_set_title(UikitWidget* button, const char* title);
UIKIT_C_API UikitStatus uikit_button_get_title(UikitWidget* button, const char** out_title);
UIKIT_C_API UikitStatus uikit_button_set_icon(UikitWidget* button, UikitIcon icon);
UIKIT_C_API UikitStatus uikit_button_set_style(UikitWidget* button, UikitButtonStyle style);
UIKIT_C_API UikitStatus uikit_button_set_control_size(UikitWidget* button, UikitControlSize size);
UIKIT_C_API UikitStatus uikit_button_on_click(UikitWidget* button, UikitVoidFn fn, void* user_data, UikitDestroyFn destroy);
/** Programmatic click: runs the click callback like a user click. */
UIKIT_C_API UikitStatus uikit_button_click(UikitWidget* button);

UIKIT_C_API UikitWidget* uikit_toggle_new(const char* label, bool on);
UIKIT_C_API UikitStatus uikit_toggle_set_on(UikitWidget* toggle, bool on);
UIKIT_C_API UikitStatus uikit_toggle_get_on(UikitWidget* toggle, bool* out_on);
UIKIT_C_API UikitStatus uikit_toggle_on_change(UikitWidget* toggle, UikitBoolFn fn, void* user_data, UikitDestroyFn destroy);
UIKIT_C_API UikitWidget* uikit_checkbox_new(const char* label, bool checked);
UIKIT_C_API UikitStatus uikit_checkbox_set_on(UikitWidget* checkbox, bool on);
UIKIT_C_API UikitStatus uikit_checkbox_get_on(UikitWidget* checkbox, bool* out_on);
UIKIT_C_API UikitStatus uikit_checkbox_on_change(UikitWidget* checkbox, UikitBoolFn fn, void* user_data, UikitDestroyFn destroy);

UIKIT_C_API UikitWidget* uikit_slider_new(double value, double min, double max);
UIKIT_C_API UikitStatus uikit_slider_set_value(UikitWidget* slider, double value);
UIKIT_C_API UikitStatus uikit_slider_get_value(UikitWidget* slider, double* out_value);
UIKIT_C_API UikitStatus uikit_slider_set_range(UikitWidget* slider, double min, double max);
UIKIT_C_API UikitStatus uikit_slider_set_step(UikitWidget* slider, double step);
UIKIT_C_API UikitStatus uikit_slider_on_change(UikitWidget* slider, UikitDoubleFn fn, void* user_data, UikitDestroyFn destroy);

UIKIT_C_API UikitWidget* uikit_text_field_new(const char* placeholder);
UIKIT_C_API UikitStatus uikit_text_field_set_text(UikitWidget* field, const char* text);
UIKIT_C_API UikitStatus uikit_text_field_get_text(UikitWidget* field, const char** out_text);
UIKIT_C_API UikitStatus uikit_text_field_set_placeholder(UikitWidget* field, const char* placeholder);
UIKIT_C_API UikitStatus uikit_text_field_set_style(UikitWidget* field, UikitTextFieldStyle style);
UIKIT_C_API UikitStatus uikit_text_field_set_secure(UikitWidget* field, bool secure);
UIKIT_C_API UikitStatus uikit_text_field_on_change(UikitWidget* field, UikitStringFn fn, void* user_data, UikitDestroyFn destroy);
UIKIT_C_API UikitStatus uikit_text_field_on_submit(UikitWidget* field, UikitStringFn fn, void* user_data, UikitDestroyFn destroy);

UIKIT_C_API UikitWidget* uikit_segmented_new(const char* const* titles, size_t n, int32_t selected);
UIKIT_C_API UikitStatus uikit_segmented_set_selected(UikitWidget* segmented, int32_t index);
UIKIT_C_API UikitStatus uikit_segmented_get_selected(UikitWidget* segmented, int32_t* out_index);
UIKIT_C_API UikitStatus uikit_segmented_on_change(UikitWidget* segmented, UikitIntFn fn, void* user_data, UikitDestroyFn destroy);

/** Pop-up list of options (the "Picker"). */
UIKIT_C_API UikitWidget* uikit_picker_new(const char* const* options, size_t n, int32_t selected);
UIKIT_C_API UikitStatus uikit_picker_set_selected(UikitWidget* picker, int32_t index);
UIKIT_C_API UikitStatus uikit_picker_get_selected(UikitWidget* picker, int32_t* out_index);
UIKIT_C_API UikitStatus uikit_picker_set_options(UikitWidget* picker, const char* const* options, size_t n);
UIKIT_C_API UikitStatus uikit_picker_on_change(UikitWidget* picker, UikitIntFn fn, void* user_data, UikitDestroyFn destroy);

/** Determinate progress bar (value 0..1). */
UIKIT_C_API UikitWidget* uikit_progress_bar_new(double value);
UIKIT_C_API UikitWidget* uikit_progress_indeterminate_new(void);
UIKIT_C_API UikitWidget* uikit_progress_spinner_new(void);
UIKIT_C_API UikitStatus uikit_progress_set_value(UikitWidget* progress, double value);
UIKIT_C_API UikitStatus uikit_progress_set_indeterminate(UikitWidget* progress);
/** `*out_value` is -1 for indeterminate. */
UIKIT_C_API UikitStatus uikit_progress_get_value(UikitWidget* progress, double* out_value);

/* ---- Widgets: images and icons ------------------------------------------------------------------------------ */

/** PNG/JPEG/GIF/BMP/TGA from disk. NULL with UIKIT_ERR_FAILED when it cannot be decoded. */
UIKIT_C_API UikitWidget* uikit_image_new_from_file(const char* path);
/** An image from the icon theme ("folder", "text-x-generic") or an absolute path, `size` points. */
UIKIT_C_API UikitWidget* uikit_image_new_themed(const char* icon_name, int size);
UIKIT_C_API UikitStatus uikit_image_set_content_mode(UikitWidget* image, UikitContentMode mode);
/** A built-in Ionicons glyph, `size` points square, tinted by uikit_widget_set_foreground() or the label colour. */
UIKIT_C_API UikitWidget* uikit_icon_new(UikitIcon icon, float size);
UIKIT_C_API UikitStatus uikit_icon_set_icon(UikitWidget* icon, UikitIcon value);
UIKIT_C_API UikitStatus uikit_icon_set_style(UikitWidget* icon, UikitIconStyle style);

/* ---- Menus and popovers ------------------------------------------------------------------------------------- */

UIKIT_C_API UikitMenu* uikit_menu_new(void);
UIKIT_C_API void uikit_menu_release(UikitMenu* menu);
/** Appends an item; returns its index or -1 on error. `fn` may be NULL (inert item). */
UIKIT_C_API int uikit_menu_add_item(UikitMenu* menu, const char* title, UikitIcon icon, UikitVoidFn fn, void* user_data, UikitDestroyFn destroy);
UIKIT_C_API int uikit_menu_add_separator(UikitMenu* menu);
/** Appends an item that opens a copy of `submenu`. */
UIKIT_C_API int uikit_menu_add_submenu(UikitMenu* menu, const char* title, UikitIcon icon, UikitMenu* submenu);
UIKIT_C_API UikitStatus uikit_menu_item_set_enabled(UikitMenu* menu, int index, bool enabled);
UIKIT_C_API UikitStatus uikit_menu_item_set_checked(UikitMenu* menu, int index, bool checked);
UIKIT_C_API UikitStatus uikit_menu_item_set_destructive(UikitMenu* menu, int index, bool destructive);
UIKIT_C_API UikitStatus uikit_menu_item_set_shortcut(UikitMenu* menu, int index, const char* shortcut_text);
/** A button that opens a copy of `menu` when clicked. */
UIKIT_C_API UikitWidget* uikit_menu_button_new(const char* title, UikitMenu* menu);
UIKIT_C_API UikitStatus uikit_menu_button_set_menu(UikitWidget* menu_button, UikitMenu* menu);
UIKIT_C_API UikitStatus uikit_menu_button_set_icon(UikitWidget* menu_button, UikitIcon icon);
UIKIT_C_API UikitStatus uikit_menu_button_set_borderless(UikitWidget* menu_button, bool borderless);

/** A floating glass panel with arbitrary content, anchored to another widget. */
UIKIT_C_API UikitWidget* uikit_popover_new(UikitWidget* content);
UIKIT_C_API UikitStatus uikit_popover_show(UikitWidget* popover, UikitWidget* anchor, UikitPopupEdge edge);
UIKIT_C_API UikitStatus uikit_popover_dismiss(UikitWidget* popover);
UIKIT_C_API UikitStatus uikit_popover_is_shown(UikitWidget* popover, bool* out_shown);
UIKIT_C_API UikitStatus uikit_popover_on_dismiss(UikitWidget* popover, UikitVoidFn fn, void* user_data, UikitDestroyFn destroy);

/* ---- Forms, split view, sidebar, toolbar -------------------------------------------------------------------- */

/** A Form is a container of FormSections: add them with uikit_container_add(). */
UIKIT_C_API UikitWidget* uikit_form_new(void);
UIKIT_C_API UikitWidget* uikit_form_section_new(const char* title, const char* footer);
UIKIT_C_API UikitStatus uikit_form_section_add_row(UikitWidget* section, UikitWidget* row);
/** Title (and optional subtitle) on the left, `control` on the right (may be NULL). */
UIKIT_C_API UikitWidget* uikit_form_row_new(const char* title, UikitWidget* control, const char* subtitle);
/** A row with one full-width widget. */
UIKIT_C_API UikitWidget* uikit_form_row_new_content(UikitWidget* content);

typedef struct UikitSidebarItem {
    const char* id;     /* unique; NULL for a section header */
    const char* title;
    UikitIcon icon;
    uint16_t is_header; /* non-zero: a section header (id ignored) */
    UikitColor tile;    /* 0 = none; otherwise a coloured tile behind the icon */
} UikitSidebarItem;
UIKIT_C_API UikitWidget* uikit_sidebar_new(const UikitSidebarItem* items, size_t n);
UIKIT_C_API UikitStatus uikit_sidebar_set_items(UikitWidget* sidebar, const UikitSidebarItem* items, size_t n);
UIKIT_C_API UikitStatus uikit_sidebar_select(UikitWidget* sidebar, const char* id);
UIKIT_C_API UikitStatus uikit_sidebar_get_selection(UikitWidget* sidebar, const char** out_id);
UIKIT_C_API UikitStatus uikit_sidebar_set_selection_style(UikitWidget* sidebar, UikitSidebarSelectionStyle style);
UIKIT_C_API UikitStatus uikit_sidebar_on_select(UikitWidget* sidebar, UikitStringFn fn, void* user_data, UikitDestroyFn destroy);

UIKIT_C_API UikitWidget* uikit_split_view_new(UikitWidget* sidebar, UikitWidget* detail);
UIKIT_C_API UikitStatus uikit_split_view_set_detail(UikitWidget* split_view, UikitWidget* detail);
UIKIT_C_API UikitStatus uikit_split_view_set_sidebar_width(UikitWidget* split_view, float width);
UIKIT_C_API UikitStatus uikit_split_view_set_sidebar_limits(UikitWidget* split_view, float min_width, float max_width);
UIKIT_C_API UikitStatus uikit_split_view_set_sidebar_visible(UikitWidget* split_view, bool visible);

/** Toolbar: add Buttons, Menu buttons, spacers with uikit_container_add(), then uikit_window_set_toolbar(). */
UIKIT_C_API UikitWidget* uikit_toolbar_new(void);

#ifdef __cplusplus
}
#endif

#endif /* UIKIT_C_H */
