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
