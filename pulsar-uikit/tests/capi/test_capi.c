/* Tests of the C API. Plain C99 on purpose: it proves uikit_c.h works from C and needs no test framework.
 *   uikit_c_tests ui         builds a "Settings"-like window and drives it (run inside tests/isolated-session.sh)
 *   uikit_c_tests nodisplay  checks the clean failure when there is no display (run without DISPLAY)
 */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <uikit/uikit_c.h>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                                        \
    do {                                                                                   \
        ++g_checks;                                                                        \
        if (!(cond)) {                                                                     \
            ++g_failures;                                                                  \
            fprintf(stderr, "%s:%d: CHECK failed: %s  [last error: %s]\n", __FILE__, __LINE__, #cond, uikit_last_error()); \
        }                                                                                  \
    } while (0)
#define CHECK_OK(expr) CHECK((expr) == UIKIT_OK)
#define CHECK_STATUS(expr, st) CHECK((expr) == (st))

/* --- tiny recorders for callbacks ---------------------------------------------------------------------------- */
typedef struct Rec {
    int calls;
    int destroyed;
    int last_int;
    double last_double;
    bool last_bool;
    char last_str[128];
} Rec;

static void rec_void(void* ud) { ((Rec*)ud)->calls++; }
static void rec_bool(bool v, void* ud) { Rec* r = ud; r->calls++; r->last_bool = v; }
static void rec_int(int32_t v, void* ud) { Rec* r = ud; r->calls++; r->last_int = v; }
static void rec_double(double v, void* ud) { Rec* r = ud; r->calls++; r->last_double = v; }
static void rec_string(const char* v, void* ud) { Rec* r = ud; r->calls++; snprintf(r->last_str, sizeof r->last_str, "%s", v); }
static void rec_destroy(void* ud) { ((Rec*)ud)->destroyed++; }
static void rec_state(UikitState* s, void* ud) {
    Rec* r = ud;
    r->calls++;
    if (uikit_state_kind(s) == UIKIT_STATE_STRING) {
        const char* v = NULL;
        uikit_state_get_string(s, &v);
        snprintf(r->last_str, sizeof r->last_str, "%s", v ? v : "");
    }
}
static bool rec_close_requested(void* ud) {
    ((Rec*)ud)->calls++;
    return true;
}

/* --- facts that need no app ------------------------------------------------------------------------------------ */
static Rec g_post_rec;

static void test_no_app(void) {
    CHECK(uikit_c_abi_version() == UIKIT_C_ABI_VERSION);
    CHECK(UIKIT_C_CHECK_ABI());
    CHECK(uikit_c_abi_compatible(UIKIT_C_ABI_VERSION));
    CHECK(!uikit_c_abi_compatible(((UIKIT_C_ABI_VERSION_MAJOR + 1) << 16))); /* other major */
    CHECK(!uikit_c_abi_compatible(UIKIT_C_ABI_VERSION + 1));                 /* newer minor than the library */
    CHECK(strlen(uikit_version_string()) > 0);
    CHECK(strcmp(uikit_status_name(UIKIT_ERR_WRONG_THREAD), "UIKIT_ERR_WRONG_THREAD") == 0);

    CHECK(uikit_icon_count() > 100);
    CHECK(uikit_icon_from_name("gear") == UIKIT_ICON_GEAR);
    CHECK(uikit_icon_from_name("person_circle") == UIKIT_ICON_PERSON_CIRCLE);
    CHECK(uikit_icon_from_name("no_such_icon") == UIKIT_ICON_NONE);
    CHECK(uikit_accent_choice_count() == 8);
    {
        const char* name = NULL;
        UikitColor c = 0;
        CHECK_OK(uikit_accent_choice(0, &name, &c));
        CHECK(name && strcmp(name, "Blue") == 0);
        CHECK_STATUS(uikit_accent_choice(99, &name, &c), UIKIT_ERR_INVALID_ARGUMENT);
    }

    /* Without an App every UI call fails cleanly instead of crashing. */
    uikit_clear_error();
    CHECK(uikit_label_new("x") == NULL);
    CHECK(uikit_last_status() == UIKIT_ERR_NO_APP);
    CHECK(strstr(uikit_last_error(), "UikitApp") != NULL);
    CHECK_STATUS(uikit_label_set_text(NULL, "x"), UIKIT_ERR_NO_APP);
    CHECK_STATUS(uikit_settings_set_int("a", 1), UIKIT_ERR_NO_APP);
    CHECK(!uikit_is_ui_thread());
    {
        Rec r;
        memset(&r, 0, sizeof r);
        CHECK_STATUS(uikit_post(rec_void, &r, rec_destroy), UIKIT_ERR_NO_APP);
        CHECK(r.destroyed == 1); /* ownership of user_data is taken even on failure */
    }
    uikit_widget_release(NULL); /* NULL handles are ignored */
    uikit_window_release(NULL);
    uikit_state_release(NULL);
    uikit_menu_release(NULL);
}

static void test_no_display(void) {
    UikitApp* app = uikit_app_new("capi-test", NULL);
    CHECK(app == NULL);
    CHECK(uikit_last_status() == UIKIT_ERR_NO_DISPLAY);
    CHECK(strstr(uikit_last_error(), "display") != NULL);
}

/* --- other threads ---------------------------------------------------------------------------------------------- */
static UikitWidget* g_thread_label;
static UikitStatus g_thread_status;
static bool g_thread_is_ui;

static void* worker(void* arg) {
    (void)arg;
    g_thread_is_ui = uikit_is_ui_thread();
    g_thread_status = uikit_label_set_text(g_thread_label, "from a thread");
    uikit_post(rec_void, &g_post_rec, rec_destroy); /* the one thread-safe call */
    return NULL;
}
static void test_threads(void) {
    pthread_t t;
    g_thread_label = uikit_label_new("hi");
    CHECK(g_thread_label != NULL);
    CHECK(uikit_is_ui_thread());
    pthread_create(&t, NULL, worker, NULL);
    pthread_join(t, NULL);
    CHECK(!g_thread_is_ui);
    CHECK(g_thread_status == UIKIT_ERR_WRONG_THREAD);
    /* the post is delivered later on the UI thread (checked in check_scenario) */
    uikit_widget_release(g_thread_label);
}

/* --- the main scenario -------------------------------------------------------------------------------------------- */
typedef struct Ui {
    UikitApp* app;
    UikitWindow* window;
    UikitWidget *label, *button, *toggle, *checkbox, *slider, *field, *segmented, *picker, *progress, *sidebar, *popover,
        *menu_button, *mirror;
    UikitState *dark_state, *volume_state, *name_state, *mode_state;
    Rec click, toggle_rec, check_rec, slider_rec, field_rec, field_submit, seg_rec, picker_rec, sidebar_rec, menu_item,
        observer, closed, close_req, popover_dismiss, dialog_done;
    int scenario_ran;
} Ui;

static void check_scenario(void* ud) {
    Ui* ui = ud;
    bool b = false;
    double d = 0;
    int32_t i = 0;
    const char* s = NULL;

    ui->scenario_ran++;
    CHECK(uikit_is_ui_thread());
    CHECK(g_post_rec.calls == 1); /* uikit_post from the worker ran on the UI thread by now */

    /* Label */
    CHECK_OK(uikit_label_set_text(ui->label, "Wi-Fi"));
    CHECK_OK(uikit_label_get_text(ui->label, &s));
    CHECK(strcmp(s, "Wi-Fi") == 0);
    CHECK_STATUS(uikit_toggle_set_on(ui->label, true), UIKIT_ERR_TYPE_MISMATCH);
    CHECK_STATUS(uikit_label_set_style(ui->label, (UikitTextStyle)99), UIKIT_ERR_INVALID_ARGUMENT);

    /* Button */
    CHECK_OK(uikit_button_click(ui->button));
    CHECK_OK(uikit_button_click(ui->button));
    CHECK(ui->click.calls == 2);

    /* Toggle: programmatic set is silent, a user action (space bar) notifies */
    CHECK_OK(uikit_toggle_get_on(ui->toggle, &b));
    CHECK(b == false);
    CHECK_OK(uikit_toggle_set_on(ui->toggle, true));
    CHECK(ui->toggle_rec.calls == 0);
    CHECK_OK(uikit_widget_send_key(ui->toggle, UIKIT_KEY_SPACE, 0));
    CHECK(ui->toggle_rec.calls == 1 && ui->toggle_rec.last_bool == false);
    CHECK_OK(uikit_toggle_get_on(ui->toggle, &b));
    CHECK(b == false);
    CHECK_OK(uikit_widget_send_key(ui->checkbox, UIKIT_KEY_SPACE, 0));
    CHECK(ui->check_rec.calls == 1 && ui->check_rec.last_bool == true);

    /* Slider (bound to volume_state, which starts at 0.5) */
    CHECK_OK(uikit_slider_set_value(ui->slider, 0.25));
    CHECK_OK(uikit_slider_get_value(ui->slider, &d));
    CHECK(d > 0.249 && d < 0.251);
    CHECK(ui->slider_rec.calls == 0);
    CHECK_OK(uikit_widget_send_key(ui->slider, UIKIT_KEY_RIGHT, 0));
    CHECK(ui->slider_rec.calls == 1 && ui->slider_rec.last_double > 0.25);

    /* TextField: typing notifies, set_text does not (it is bound to name_state, which is "") */
    CHECK_OK(uikit_text_field_set_text(ui->field, "Jaime"));
    CHECK(ui->field_rec.calls == 0);
    CHECK_OK(uikit_widget_send_text(ui->field, "!"));
    CHECK(ui->field_rec.calls == 1 && strcmp(ui->field_rec.last_str, "Jaime!") == 0);
    CHECK_OK(uikit_text_field_get_text(ui->field, &s));
    CHECK(strcmp(s, "Jaime!") == 0);
    CHECK_OK(uikit_widget_send_key(ui->field, UIKIT_KEY_ENTER, 0));
    CHECK(ui->field_submit.calls == 1);

    /* Segmented control and picker */
    CHECK_OK(uikit_segmented_set_selected(ui->segmented, 2));
    CHECK_OK(uikit_segmented_get_selected(ui->segmented, &i));
    CHECK(i == 2);
    CHECK_STATUS(uikit_segmented_set_selected(ui->segmented, 7), UIKIT_ERR_INVALID_ARGUMENT);
    CHECK_OK(uikit_widget_send_key(ui->segmented, UIKIT_KEY_LEFT, 0));
    CHECK(ui->seg_rec.calls == 1 && ui->seg_rec.last_int == 1);
    CHECK_OK(uikit_picker_set_selected(ui->picker, 1));
    CHECK_OK(uikit_picker_get_selected(ui->picker, &i));
    CHECK(i == 1);

    /* Progress */
    CHECK_OK(uikit_progress_set_value(ui->progress, 0.4));
    CHECK_OK(uikit_progress_get_value(ui->progress, &d));
    CHECK(d > 0.39 && d < 0.41);
    CHECK_OK(uikit_progress_set_indeterminate(ui->progress));
    CHECK_OK(uikit_progress_get_value(ui->progress, &d));
    CHECK(d < 0);

    /* Sidebar */
    CHECK_OK(uikit_sidebar_select(ui->sidebar, "display"));
    CHECK_OK(uikit_sidebar_get_selection(ui->sidebar, &s));
    CHECK(strcmp(s, "display") == 0);

    /* State: bound controls follow the state and write back into it */
    CHECK_OK(uikit_state_set_double(ui->volume_state, 0.8));
    CHECK_OK(uikit_slider_get_value(ui->slider, &d));
    CHECK(d > 0.79 && d < 0.81);
    CHECK_OK(uikit_widget_send_key(ui->slider, UIKIT_KEY_LEFT, 0));
    CHECK_OK(uikit_state_get_double(ui->volume_state, &d));
    CHECK(d < 0.8); /* the key press moved the slider, the state followed */
    CHECK_OK(uikit_state_set_string(ui->name_state, "Pulsar"));
    CHECK_OK(uikit_label_get_text(ui->mirror, &s));
    CHECK(strcmp(s, "Pulsar") == 0);
    CHECK_OK(uikit_text_field_get_text(ui->field, &s));
    CHECK(strcmp(s, "Pulsar") == 0);
    {
        const int before = ui->observer.calls; /* the typing above already went through the state */
        CHECK(strcmp(ui->observer.last_str, "Pulsar") == 0);
        CHECK_OK(uikit_state_set_string(ui->name_state, "Pulsar")); /* equal value: nobody is notified */
        CHECK(ui->observer.calls == before);
        CHECK_OK(uikit_widget_send_text(ui->field, "!")); /* user typing updates the state... */
        CHECK_OK(uikit_state_get_string(ui->name_state, &s));
        CHECK(strcmp(s, "Pulsar!") == 0);
        CHECK_OK(uikit_label_get_text(ui->mirror, &s)); /* ...and the other bound widget */
        CHECK(strcmp(s, "Pulsar!") == 0);
        CHECK(ui->observer.calls == before + 1);
    }
    CHECK_STATUS(uikit_state_set_bool(ui->name_state, true), UIKIT_ERR_TYPE_MISMATCH);
    CHECK_STATUS(uikit_widget_bind(ui->label, ui->volume_state), UIKIT_ERR_TYPE_MISMATCH);
    CHECK_OK(uikit_state_set_bool(ui->dark_state, false)); /* bound as "enabled" of the picker */
    CHECK_OK(uikit_state_set_bool(ui->dark_state, true));

    /* Menu button and popover */
    CHECK(uikit_widget_kind(ui->menu_button) == UIKIT_KIND_MENU_BUTTON);
    CHECK_STATUS(uikit_popover_show(ui->popover, ui->button, (UikitPopupEdge)42), UIKIT_ERR_INVALID_ARGUMENT);

    /* Settings */
    CHECK_OK(uikit_settings_set_int("capi.test", 42));
    CHECK_OK(uikit_settings_get_int("capi.test", 0, &i));
    CHECK(i == 42);
    CHECK_OK(uikit_settings_set_string("capi.name", "ñandú"));
    CHECK_OK(uikit_settings_get_string("capi.name", "", &s));
    CHECK(strcmp(s, "ñandú") == 0);
    CHECK_OK(uikit_settings_get_bool("capi.missing", true, &b));
    CHECK(b == true);

    /* Theme */
    {
        UikitAppearanceMode mode;
        UikitColor accent = 0;
        bool dark = true;
        CHECK_OK(uikit_set_appearance_mode(UIKIT_APPEARANCE_DARK));
        CHECK_OK(uikit_get_appearance_mode(&mode));
        CHECK(mode == UIKIT_APPEARANCE_DARK);
        CHECK_OK(uikit_is_dark(&dark));
        CHECK(dark == true);
        CHECK_OK(uikit_set_appearance_mode(UIKIT_APPEARANCE_LIGHT));
        CHECK_OK(uikit_is_dark(&dark));
        CHECK(dark == false);
        CHECK_OK(uikit_set_accent_color(UIKIT_RGB(255, 0, 128)));
        CHECK_OK(uikit_get_accent_color(&accent));
        CHECK((accent >> 8) == 0xFF0080u);
        CHECK_OK(uikit_set_accent_follows_system(true));
        CHECK_STATUS(uikit_set_appearance_mode((UikitAppearanceMode)9), UIKIT_ERR_INVALID_ARGUMENT);
    }

    /* Jelly */
    CHECK_OK(uikit_jelly_set_enabled(false));
    CHECK(!uikit_jelly_enabled());
    CHECK(!uikit_jelly_active());
    CHECK_OK(uikit_jelly_set_enabled(true));
    CHECK(uikit_jelly_enabled());
    CHECK_OK(uikit_jelly_set_intensity(1.25f));
    CHECK(uikit_jelly_intensity() > 1.24f && uikit_jelly_intensity() < 1.26f);
    CHECK_STATUS(uikit_jelly_set_intensity(9.0f), UIKIT_ERR_INVALID_ARGUMENT);
    CHECK_OK(uikit_widget_set_jelly(ui->button, UIKIT_OFF));
    CHECK_OK(uikit_widget_set_jelly(ui->button, UIKIT_DEFAULT));
    CHECK_OK(uikit_widget_set_jelly_intensity(ui->button, 0.5f));

    /* i18n: English is the source language, unknown strings come back unchanged */
    CHECK(strcmp(uikit_tr("Open"), "Open") == 0);
    CHECK(strcmp(uikit_ntr("%d file", "%d files", 2), "%d files") == 0);
    CHECK(strlen(uikit_i18n_language()) > 0);

    /* Dialog: shown (not modal); its callback fires with -1 when the app goes away without an answer */
    {
        const char* buttons[] = {"Cancel", "Delete"};
        CHECK_OK(uikit_dialog_show(ui->window, "Delete?", "This cannot be undone.", buttons, 2, 0, 1, rec_int,
                                   &ui->dialog_done, rec_destroy));
    }
    CHECK_STATUS(uikit_open_files(ui->window, NULL, 0, false, NULL, NULL, NULL), UIKIT_ERR_INVALID_ARGUMENT);

    /* Window */
    {
        float w = 0, h = 0;
        CHECK_OK(uikit_window_get_size(ui->window, &w, &h));
        CHECK(w > 100 && h > 100);
        CHECK_OK(uikit_window_set_title(ui->window, "Renamed"));
        CHECK_OK(uikit_window_get_title(ui->window, &s));
        CHECK(strcmp(s, "Renamed") == 0);
        CHECK(uikit_window_is_open(ui->window));
    }
    CHECK_OK(uikit_window_close(ui->window));
    CHECK(!uikit_window_is_open(ui->window));
    CHECK_STATUS(uikit_window_set_title(ui->window, "x"), UIKIT_ERR_CLOSED);
    /* the dialog window keeps the loop alive: end it explicitly */
    CHECK_OK(uikit_app_quit(ui->app, 0));
}

static void build_and_run(void) {
    Ui ui;
    memset(&ui, 0, sizeof ui);
    ui.app = uikit_app_new("capi-test", "org.pulsar.CapiTest");
    CHECK(ui.app != NULL);
    if (!ui.app) return;
    CHECK(uikit_app_new("second", NULL) == NULL && uikit_last_status() == UIKIT_ERR_APP_EXISTS);
    CHECK(uikit_is_ui_thread());

    UikitWindowOptions opts;
    uikit_window_options_init(&opts);
    opts.title = "Settings";
    opts.width = 720;
    opts.height = 520;
    ui.window = uikit_window_new(ui.app, &opts);
    CHECK(ui.window != NULL);
    CHECK_OK(uikit_window_on_close_requested(ui.window, rec_close_requested, &ui.close_req, rec_destroy));
    CHECK_OK(uikit_window_on_closed(ui.window, rec_void, &ui.closed, rec_destroy));

    ui.label = uikit_label_new("Network");
    uikit_label_set_style(ui.label, UIKIT_TEXT_TITLE2);
    ui.button = uikit_button_new("Apply");
    uikit_button_set_style(ui.button, UIKIT_BUTTON_PROMINENT);
    uikit_button_set_icon(ui.button, UIKIT_ICON_CHECKMARK);
    CHECK_OK(uikit_button_on_click(ui.button, rec_void, &ui.click, rec_destroy));
    ui.toggle = uikit_toggle_new("Wi-Fi", false);
    CHECK_OK(uikit_toggle_on_change(ui.toggle, rec_bool, &ui.toggle_rec, rec_destroy));
    ui.checkbox = uikit_checkbox_new("Ask to join networks", false);
    CHECK_OK(uikit_checkbox_on_change(ui.checkbox, rec_bool, &ui.check_rec, rec_destroy));
    ui.slider = uikit_slider_new(0.5, 0.0, 1.0);
    CHECK_OK(uikit_slider_on_change(ui.slider, rec_double, &ui.slider_rec, rec_destroy));
    ui.field = uikit_text_field_new("Computer name");
    CHECK_OK(uikit_text_field_on_change(ui.field, rec_string, &ui.field_rec, rec_destroy));
    CHECK_OK(uikit_text_field_on_submit(ui.field, rec_string, &ui.field_submit, rec_destroy));
    {
        const char* titles[] = {"Day", "Week", "Month"};
        ui.segmented = uikit_segmented_new(titles, 3, 0);
        CHECK_OK(uikit_segmented_on_change(ui.segmented, rec_int, &ui.seg_rec, rec_destroy));
        const char* options[] = {"Automatic", "Light", "Dark"};
        ui.picker = uikit_picker_new(options, 3, 0);
        CHECK_OK(uikit_picker_on_change(ui.picker, rec_int, &ui.picker_rec, rec_destroy));
    }
    ui.progress = uikit_progress_bar_new(0.1);
    ui.mirror = uikit_label_new("");
    uikit_label_set_verbatim(ui.mirror, true);

    /* menu */
    {
        UikitMenu* menu = uikit_menu_new();
        UikitMenu* sub = uikit_menu_new();
        CHECK(uikit_menu_add_item(menu, "Copy", UIKIT_ICON_DOC_ON_DOC, rec_void, &ui.menu_item, rec_destroy) == 0);
        CHECK(uikit_menu_add_separator(menu) == 1);
        uikit_menu_add_item(sub, "Sub item", UIKIT_ICON_NONE, NULL, NULL, NULL);
        CHECK(uikit_menu_add_submenu(menu, "More", UIKIT_ICON_ELLIPSIS, sub) == 2);
        CHECK_OK(uikit_menu_item_set_checked(menu, 0, true));
        CHECK_OK(uikit_menu_item_set_shortcut(menu, 0, "Ctrl+C"));
        CHECK_STATUS(uikit_menu_item_set_enabled(menu, 9, false), UIKIT_ERR_INVALID_ARGUMENT);
        ui.menu_button = uikit_menu_button_new("Actions", menu);
        CHECK(ui.menu_button != NULL);
        uikit_menu_release(sub);
        uikit_menu_release(menu);
    }

    /* popover */
    {
        UikitWidget* content = uikit_label_new("Popover");
        ui.popover = uikit_popover_new(content);
        CHECK(ui.popover != NULL);
        CHECK_OK(uikit_popover_on_dismiss(ui.popover, rec_void, &ui.popover_dismiss, rec_destroy));
        uikit_widget_release(content); /* the popover keeps it */
    }

    /* state */
    ui.dark_state = uikit_state_new_bool(true);
    ui.volume_state = uikit_state_new_double(0.5);
    ui.name_state = uikit_state_new_string("");
    ui.mode_state = uikit_state_new_int(0);
    CHECK(ui.dark_state && ui.volume_state && ui.name_state && ui.mode_state);
    CHECK_OK(uikit_widget_bind(ui.slider, ui.volume_state));
    CHECK_OK(uikit_widget_bind(ui.field, ui.name_state));
    CHECK_OK(uikit_widget_bind(ui.mirror, ui.name_state));
    CHECK_OK(uikit_widget_bind(ui.picker, ui.mode_state));
    CHECK_OK(uikit_widget_bind_enabled(ui.picker, ui.dark_state));
    {
        uint64_t id = 0;
        CHECK_OK(uikit_state_observe(ui.name_state, rec_state, &ui.observer, rec_destroy, &id));
        CHECK(id != 0);
    }

    /* form with a section and rows */
    UikitWidget* form = uikit_form_new();
    UikitWidget* section = uikit_form_section_new("Wi-Fi", "Known networks are joined automatically.");
    UikitWidget* row1 = uikit_form_row_new("Wi-Fi", ui.toggle, NULL);
    UikitWidget* row2 = uikit_form_row_new("Ask to join", ui.checkbox, "Notify when no known network is available");
    UikitWidget* row3 = uikit_form_row_new("Volume", ui.slider, NULL);
    CHECK(form && section && row1 && row2 && row3);
    CHECK_OK(uikit_form_section_add_row(section, row1));
    CHECK_OK(uikit_form_section_add_row(section, row2));
    CHECK_OK(uikit_form_section_add_row(section, row3));
    CHECK_STATUS(uikit_form_section_add_row(section, row1), UIKIT_ERR_INVALID_ARGUMENT); /* already has a parent */
    CHECK_OK(uikit_container_add(form, section));
    UikitWidget* icon = uikit_icon_new(UIKIT_ICON_WIFI, 20);
    CHECK_OK(uikit_widget_set_foreground(icon, UIKIT_RGB(0, 136, 255)));

    UikitWidget* spacer = uikit_spacer_new(0);
    UikitWidget* actions = uikit_hstack_new(8);
    CHECK_OK(uikit_container_add(actions, ui.button));
    CHECK_OK(uikit_container_add(actions, spacer));
    CHECK_OK(uikit_container_add(actions, ui.menu_button));

    UikitWidget* page = uikit_vstack_new(14);
    CHECK_OK(uikit_widget_set_padding(page, 20, 20, 20, 20));
    CHECK_OK(uikit_container_add(page, icon));
    CHECK_OK(uikit_container_add(page, ui.label));
    CHECK_OK(uikit_container_add(page, form));
    CHECK_OK(uikit_container_add(page, ui.field));
    CHECK_OK(uikit_container_add(page, ui.mirror));
    CHECK_OK(uikit_container_add(page, ui.segmented));
    CHECK_OK(uikit_container_add(page, ui.picker));
    CHECK_OK(uikit_container_add(page, ui.progress));
    CHECK_OK(uikit_container_add(page, actions));
    CHECK_STATUS(uikit_container_add(page, page), UIKIT_ERR_INVALID_ARGUMENT);
    CHECK_STATUS(uikit_container_add(ui.label, ui.button), UIKIT_ERR_TYPE_MISMATCH);
    UikitWidget* scroll = uikit_scroll_view_new(page);

    UikitSidebarItem items[] = {
        {NULL, "General", UIKIT_ICON_NONE, 1, 0},
        {"wifi", "Wi-Fi", UIKIT_ICON_WIFI, 0, UIKIT_RGB(0, 122, 255)},
        {"display", "Display", UIKIT_ICON_DISPLAY, 0, 0},
    };
    ui.sidebar = uikit_sidebar_new(items, 3);
    CHECK(ui.sidebar != NULL);
    CHECK_OK(uikit_sidebar_on_select(ui.sidebar, rec_string, &ui.sidebar_rec, rec_destroy));
    CHECK_OK(uikit_sidebar_select(ui.sidebar, "wifi"));
    UikitWidget* split = uikit_split_view_new(ui.sidebar, scroll);
    CHECK(split != NULL);
    CHECK_OK(uikit_split_view_set_sidebar_width(split, 220));

    CHECK_OK(uikit_window_set_content(ui.window, split));
    {
        UikitWidget* toolbar = uikit_toolbar_new();
        UikitWidget* tb_button = uikit_button_new("Back");
        CHECK_OK(uikit_container_add(toolbar, tb_button));
        CHECK_OK(uikit_window_set_toolbar(ui.window, toolbar));
        uikit_widget_release(tb_button);
        uikit_widget_release(toolbar);
    }

    /* Everything is in the window now: these handles can go (the tree keeps the widgets alive). */
    uikit_widget_release(split);
    uikit_widget_release(scroll);
    uikit_widget_release(page);
    uikit_widget_release(actions);
    uikit_widget_release(spacer);
    uikit_widget_release(icon);
    uikit_widget_release(row1);
    uikit_widget_release(row2);
    uikit_widget_release(row3);
    uikit_widget_release(section);
    uikit_widget_release(form);
    {
        const char* s = NULL;
        CHECK_OK(uikit_label_get_text(ui.label, &s));
        CHECK(strcmp(s, "Network") == 0);
    }

    test_threads();
    CHECK_OK(uikit_after(0.4, check_scenario, &ui, NULL));
    CHECK(uikit_app_run(ui.app) == 0);

    CHECK(ui.scenario_ran == 1);
    CHECK(ui.closed.calls == 1);

    /* Free the app while we still hold handles: they are orphaned, not dangling. */
    uikit_app_free(ui.app);
    CHECK(!uikit_is_ui_thread());
    CHECK_STATUS(uikit_label_set_text(ui.label, "after free"), UIKIT_ERR_NO_APP);
    CHECK_STATUS(uikit_window_set_title(ui.window, "x"), UIKIT_ERR_NO_APP);
    CHECK(uikit_label_new("x") == NULL);

    /* Every callback registered with a destroy function was destroyed exactly once. */
    CHECK(ui.click.destroyed == 1);
    CHECK(ui.toggle_rec.destroyed == 1);
    CHECK(ui.check_rec.destroyed == 1);
    CHECK(ui.slider_rec.destroyed == 1);
    CHECK(ui.field_rec.destroyed == 1);
    CHECK(ui.field_submit.destroyed == 1);
    CHECK(ui.seg_rec.destroyed == 1);
    CHECK(ui.picker_rec.destroyed == 1);
    CHECK(ui.sidebar_rec.destroyed == 1);
    CHECK(ui.menu_item.destroyed == 1);
    CHECK(ui.closed.destroyed == 1);
    CHECK(ui.close_req.destroyed == 1);
    CHECK(ui.popover_dismiss.destroyed == 1);
    CHECK(ui.dialog_done.destroyed == 1);
    CHECK(g_post_rec.destroyed == 1);
    CHECK(ui.observer.destroyed == 0); /* lives with its state */

    /* States outlive the app (they hold plain values); the observer goes with its state. */
    uikit_state_release(ui.dark_state);
    uikit_state_release(ui.volume_state);
    uikit_state_release(ui.name_state);
    uikit_state_release(ui.mode_state);
    CHECK(ui.observer.destroyed == 1);

    /* Handles released after the app are harmless. */
    uikit_widget_release(ui.label);
    uikit_widget_release(ui.button);
    uikit_widget_release(ui.toggle);
    uikit_widget_release(ui.checkbox);
    uikit_widget_release(ui.slider);
    uikit_widget_release(ui.field);
    uikit_widget_release(ui.segmented);
    uikit_widget_release(ui.picker);
    uikit_widget_release(ui.progress);
    uikit_widget_release(ui.sidebar);
    uikit_widget_release(ui.popover);
    uikit_widget_release(ui.menu_button);
    uikit_widget_release(ui.mirror);
    uikit_window_release(ui.window);
}

int main(int argc, char** argv) {
    const char* mode = argc > 1 ? argv[1] : "ui";
    test_no_app();
    if (strcmp(mode, "nodisplay") == 0) {
        test_no_display();
    } else {
        build_and_run();
    }
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
