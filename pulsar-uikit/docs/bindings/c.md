# The C API

Header: `#include <uikit/uikit_c.h>`. Library: `libuikit_c.so.1`. Both ship in the `pulsar-uikit` package, together
with `uikit-c.pc` and a CMake package.

```sh
cc -std=c99 hello.c $(pkg-config --cflags --libs uikit-c) -o hello
```

```cmake
find_package(uikit-c 1.0 REQUIRED)       # the version is the C ABI version, not the toolkit's
target_link_libraries(hello PRIVATE uikit::uikit_c)
```

## Hello World

<!-- example: docs/bindings/examples/hello.c -->
```c
/* The smallest uikit program in C. See docs/bindings/c.md. */
#include <stdio.h>
#include <stdlib.h>

#include <uikit/uikit_c.h>

static void on_quit(void* user_data) {
    uikit_app_quit((UikitApp*)user_data, 0);
}

int main(void) {
    if (!UIKIT_C_CHECK_ABI()) {
        fprintf(stderr, "libuikit_c does not match the header this program was built with\n");
        return 2;
    }
    UikitApp* app = uikit_app_new("example-c-hello", "es.example.CHello");
    if (!app) {
        fprintf(stderr, "uikit: %s\n", uikit_last_error());
        return 1;
    }

    UikitWidget* title = uikit_label_new("Hello, Pulsar");
    uikit_label_set_style(title, UIKIT_TEXT_TITLE1);
    UikitWidget* quit = uikit_button_new("Quit");
    uikit_button_set_style(quit, UIKIT_BUTTON_PROMINENT);
    uikit_button_on_click(quit, on_quit, app, NULL); /* the app outlives the button: no destructor needed */

    UikitWidget* column = uikit_vstack_new(12.0f);
    uikit_widget_set_padding(column, 24, 24, 24, 24);
    uikit_container_add(column, title);
    uikit_container_add(column, quit);

    UikitWindowOptions options;
    uikit_window_options_init(&options);
    options.title = "Hello";
    options.width = 360;
    options.height = 200;
    UikitWindow* window = uikit_window_new(app, &options);
    uikit_window_set_content(window, column);

    /* The window and the column share the widgets now: give our handles back. */
    uikit_widget_release(title);
    uikit_widget_release(quit);
    uikit_widget_release(column);
    uikit_window_release(window);

    int code = uikit_app_run(app);
    uikit_app_free(app);
    return code;
}
```

Start every program with `UIKIT_C_CHECK_ABI()`: it fails when the library on the machine is older than the header you
compiled against (see [ABI policy](abi-policy.md)).

## The rules

The long version is the comment at the top of `uikit_c.h`; this is what you need to remember.

**Threads.** The thread that calls `uikit_app_new()` is the UI thread. Every function must be called there, except
`uikit_post()`. Anything else from another thread returns `UIKIT_ERR_WRONG_THREAD`.

**Errors.** Functions return a `UikitStatus` (`UIKIT_OK` is 0). Functions that create something return a pointer, or
`NULL`. After a failure `uikit_last_error()` returns a message for this thread. Nothing throws and nothing aborts: with no
display `uikit_app_new()` returns `NULL` and the status is `UIKIT_ERR_NO_DISPLAY`.

**Ownership.** Every `UikitWidget`, `UikitWindow`, `UikitMenu` and `UikitState` you get from a `*_new` / `*_retain`
call is a handle **you** own: release it once with its `*_release`. Adding a widget to a container or a window shares
it, so you can release your handle straight away (as `hello.c` does). Releasing a handle does not destroy a widget
that is in a window. A widget can have one parent: adding it to a second container fails.

**Strings.** Strings you pass are copied. A returned `const char*` is transient: valid until the next uikit call on
this thread that returns a string. Copy it.

**Callbacks.** A callback is `(fn, user_data, destroy)`. `destroy(user_data)` is optional; it runs on the UI thread
exactly once, when the callback is replaced, removed (`fn == NULL`) or its owner dies, and when the app is freed (also
when the call that took it fails). That is where you free `user_data`. If one `user_data` feeds several callbacks,
give the destructor to one of them, as `counter.c` does.

<!-- example: docs/bindings/examples/counter.c -->
```c
/* A counter in C: user_data carries the state, a destructor frees it. See docs/bindings/c.md. */
#include <stdio.h>
#include <stdlib.h>

#include <uikit/uikit_c.h>

typedef struct Counter {
    int value;
    UikitWidget* label;  /* our own handle: released in counter_free */
    UikitWidget* reset;
} Counter;

static void refresh(Counter* c) {
    char text[32];
    snprintf(text, sizeof text, "%d", c->value);
    uikit_label_set_text(c->label, text);
    uikit_widget_set_enabled(c->reset, c->value != 0);
}

static void on_plus(void* user_data) { Counter* c = user_data; c->value += 1; refresh(c); }
static void on_minus(void* user_data) { Counter* c = user_data; c->value -= 1; refresh(c); }
static void on_reset(void* user_data) { Counter* c = user_data; c->value = 0; refresh(c); }

/* Runs once, when the last button using `c` is gone (replaced, or the app is freed). */
static void counter_free(void* user_data) {
    Counter* c = user_data;
    uikit_widget_release(c->label);
    uikit_widget_release(c->reset);
    free(c);
}

int main(void) {
    UikitApp* app = uikit_app_new("example-c-counter", "es.example.CCounter");
    if (!app) {
        fprintf(stderr, "uikit: %s\n", uikit_last_error());
        return 1;
    }
    Counter* c = calloc(1, sizeof *c);
    c->label = uikit_label_new("0");
    uikit_label_set_style(c->label, UIKIT_TEXT_LARGE_TITLE);
    uikit_label_set_verbatim(c->label, true);

    UikitWidget* minus = uikit_button_new("Subtract");
    uikit_button_set_icon(minus, UIKIT_ICON_MINUS);
    UikitWidget* plus = uikit_button_new("Add");
    uikit_button_set_icon(plus, UIKIT_ICON_PLUS);
    uikit_button_set_style(plus, UIKIT_BUTTON_PROMINENT);
    c->reset = uikit_button_new("Reset");
    uikit_widget_set_enabled(c->reset, false);

    /* Three buttons share `c`: only the last one passes the destructor, so it runs exactly once, last. */
    uikit_button_on_click(minus, on_minus, c, NULL);
    uikit_button_on_click(plus, on_plus, c, NULL);
    uikit_button_on_click(c->reset, on_reset, c, counter_free);

    UikitWidget* row = uikit_hstack_new(8.0f);
    uikit_container_add(row, minus);
    uikit_container_add(row, plus);
    UikitWidget* column = uikit_vstack_new(16.0f);
    uikit_widget_set_padding(column, 24, 24, 24, 24);
    uikit_stack_set_alignment(column, UIKIT_ALIGN_CENTER, UIKIT_ALIGN_CENTER);
    uikit_container_add(column, c->label);
    uikit_container_add(column, row);
    uikit_container_add(column, c->reset);

    UikitWindowOptions options;
    uikit_window_options_init(&options);
    options.title = "Counter";
    options.width = 320;
    options.height = 220;
    UikitWindow* window = uikit_window_new(app, &options);
    uikit_window_set_content(window, column);

    uikit_widget_release(minus);
    uikit_widget_release(plus);
    uikit_widget_release(row);
    uikit_widget_release(column);
    uikit_window_release(window);

    int code = uikit_app_run(app);
    uikit_app_free(app); /* destroys the callbacks: counter_free runs here */
    return code;
}
```

**The app's end.** `uikit_app_free()` after `uikit_app_run()` returned: it releases every window, widget and callback.
Handles you still hold become inert (calls return `UIKIT_ERR_NO_APP` or `UIKIT_ERR_CLOSED`); releasing them is
harmless. Do not free the app from inside a callback.

**Setters are silent.** `uikit_toggle_set_on()` and friends never run the change callback. For tests and automation,
`uikit_widget_send_key()` / `uikit_widget_send_text()` deliver real input to a widget, and `uikit_button_click()` clicks.

## State

A `UikitState` holds a bool, an int, a double or a string. Bind a widget to it and the two stay in step: the user
moves the slider, the state changes; you set the state, the slider moves. One state can drive several widgets, and
observers (`uikit_state_observe`) run on every change.

```c
UikitState* volume = uikit_state_new_double(0.4);
uikit_widget_bind(slider, volume);        /* slider <-> volume   */
uikit_widget_bind(progress, volume);      /* progress follows it */
uikit_widget_bind_enabled(slider, wifi);  /* enabled while the bool state `wifi` is true */
```

Which widget binds to which kind: Label, Button, TextField (string), Toggle, Checkbox (bool), Slider, ProgressBar
(double), SegmentedControl, Picker (int).

## Calling from another thread

```c
static void apply(void* data) { /* runs on the UI thread */ }
uikit_post(apply, data, free_data);       /* any thread; the only one that may */
```

## What is in the header

`uikit_c.h` is grouped in sections, in this order: version and ABI, errors, handle types and callback typedefs, enums,
icons (the generated `UIKIT_ICON_*` list), app, windows, dialogs and file pickers, theme, jelly, i18n, settings,
state, widgets (common modifiers, layout, label, button, toggle, checkbox, slider, text field, segmented control,
picker, progress, image, icon, menus and popovers, forms, sidebar, split view, toolbar). See [coverage](coverage.md)
for what is missing compared with C++.

Notes that surprise people:

* A **form** is built from `uikit_form_new()`, sections and rows; every piece reports `UIKIT_KIND_STACK` from
  `uikit_widget_kind()` because that is what it is.
* **Dialogs** are non-modal windows: `uikit_dialog_show()` returns at once and `done(index)` runs when a button is
  pressed. There is no save-file dialog (the C++ toolkit has none either), only `uikit_open_files()` and `uikit_open_folder()`.
* **`uikit_app_run()` runs once per process.** The toolkit does not support a second event loop after the first one ended.
