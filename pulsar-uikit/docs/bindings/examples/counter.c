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
