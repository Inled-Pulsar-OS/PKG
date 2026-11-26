#define GOA_API_IS_SUBJECT_TO_CHANGE
#define GOA_BACKEND_API_IS_SUBJECT_TO_CHANGE
#include <goa/goa.h>
#include <goabackend/goabackend.h>
#include <gtk/gtk.h>

typedef struct {
    char *provider_type;
    GoaClient *client;
    GtkWindow *window;
    GMainLoop *loop;
} LoginApp;

static void create_account_cb(GoaProvider *provider, GAsyncResult *result, gpointer user_data) {
    LoginApp *app = (LoginApp *)user_data;
    GError *error = NULL;
    GoaObject *object = goa_provider_add_account_finish(provider, result, &error);
    if (error) {
        g_warning("Goa add account: %s", error->message);
        if (!g_error_matches(error, GOA_ERROR, GOA_ERROR_FAILED)) {
            char cmd[512];
            snprintf(cmd, sizeof(cmd), "notify-send -i dialog-error 'Cuentas de Internet' 'No se pudo iniciar sesión: %s'", error->message);
            system(cmd);
        }
        g_error_free(error);
    } else if (object) {
        GoaAccount *acc = goa_object_peek_account(object);
        const char *id = goa_account_get_identity(acc);
        const char *pname = goa_account_get_provider_name(acc);
        g_print("Added account: %s\n", id ? id : "");
        char cmd[512];
        snprintf(cmd, sizeof(cmd), "notify-send -i goa-account-google 'Inicio de sesión correcto' 'Se ha vinculado tu cuenta de %s (%s)'", pname ? pname : "Internet", id ? id : "");
        system(cmd);
    }
    gtk_window_destroy(app->window);
    g_main_loop_quit(app->loop);
}

static void on_providers_ready(GObject *source, GAsyncResult *res, gpointer user_data) {
    LoginApp *app = (LoginApp *)user_data;
    GList *providers = NULL;
    GError *error = NULL;
    if (!goa_provider_get_all_finish(&providers, res, &error)) {
        g_warning("Could not list providers: %s", error ? error->message : "unknown");
        gtk_window_destroy(app->window);
        g_main_loop_quit(app->loop);
        return;
    }

    GoaProvider *matched = NULL;
    for (GList *l = providers; l != NULL; l = l->next) {
        GoaProvider *p = GOA_PROVIDER(l->data);
        if (g_strcmp0(goa_provider_get_provider_type(p), app->provider_type) == 0) {
            matched = g_object_ref(p);
            break;
        }
    }
    g_list_free_full(providers, g_object_unref);

    if (!matched) {
        g_warning("No provider found for type: %s", app->provider_type);
        gtk_window_destroy(app->window);
        g_main_loop_quit(app->loop);
        return;
    }

    goa_provider_add_account(matched, app->client, GTK_WIDGET(app->window), NULL,
                             (GAsyncReadyCallback)create_account_cb, app);
    g_object_unref(matched);
}

int main(int argc, char **argv) {
    gtk_init();
    if (argc < 2) {
        g_printerr("Usage: %s <google|ms_graph|owncloud|exchange|imap_smtp|kerberos>\n", argv[0]);
        return 1;
    }

    GError *err = NULL;
    GoaClient *client = goa_client_new_sync(NULL, &err);
    if (err) {
        g_printerr("GoaClient error: %s\n", err->message);
        return 1;
    }

    LoginApp app;
    app.provider_type = argv[1];
    app.client = client;
    app.loop = g_main_loop_new(NULL, FALSE);

    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), "Iniciar Sesión");
    gtk_window_set_default_size(GTK_WINDOW(win), 560, 680);
    app.window = GTK_WINDOW(win);

    g_signal_connect_swapped(win, "close-request", G_CALLBACK(g_main_loop_quit), app.loop);

    goa_provider_get_all(on_providers_ready, &app);
    g_main_loop_run(app.loop);

    g_object_unref(client);
    return 0;
}
