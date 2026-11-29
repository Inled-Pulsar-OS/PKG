/*
 * Copyright (C) 2010 Intel, Inc
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see <http://www.gnu.org/licenses/>.
 *
 * Author: Thomas Wood <thomas.wood@intel.com>
 *
 */

#include <config.h>

#include <glib.h>
#include <glib/gi18n-lib.h>
#include <glib/gstdio.h>
#include <string.h>

#include <gdesktop-enums.h>

#include "cc-background-panel.h"

#include "cc-background-chooser.h"
#include "cc-background-item.h"
#include "cc-background-preview.h"
#include "cc-background-resources.h"

#define WP_PATH_ID "org.gnome.desktop.background"
#define WP_LOCK_PATH_ID "org.gnome.desktop.screensaver"
#define WP_URI_KEY "picture-uri"
#define WP_URI_DARK_KEY "picture-uri-dark"
#define WP_OPTIONS_KEY "picture-options"
#define WP_SHADING_KEY "color-shading-type"
#define WP_PCOLOR_KEY "primary-color"
#define WP_SCOLOR_KEY "secondary-color"

#define INTERFACE_PATH_ID "org.gnome.desktop.interface"
#define INTERFACE_COLOR_SCHEME_KEY "color-scheme"
#define INTERFACE_ACCENT_COLOR_KEY "accent-color"

struct _CcBackgroundPanel {
    CcPanel parent_instance;

    GDBusConnection *connection;

    GSettings *settings;
    GSettings *lock_settings;
    GSettings *interface_settings;

    GDBusProxy *proxy;

    CcBackgroundItem *current_background;

  GtkWidget *accent_box;
  GtkWidget *wallpaper_group;
  CcBackgroundChooser *background_chooser;
  AdwToastOverlay *toast_overlay;
  CcBackgroundPreview *default_preview;
  CcBackgroundPreview *dark_preview;
  CcBackgroundPreview *light_preview;
  GtkToggleButton *default_toggle;
  GtkToggleButton *light_toggle;
  GtkToggleButton *dark_toggle;
  AdwSwitchRow *macos_remap_switch_row;
  AdwSwitchRow *macos_fullscreen_switch_row;
  AdwSwitchRow *liquid_glass_switch_row;
  AdwComboRow *liquid_glass_style_row;
  AdwComboRow *icon_theme_row;
  AdwSwitchRow *notch_switch_row;
  AdwSwitchRow *cc_switch_row;
  AdwActionRow *download_wallpapers_row;
  GtkButton *download_wallpapers_btn;
  GtkProgressBar *download_progress_bar;
  GtkSpinner *download_spinner;
};

/* UUID of the NotchNux shell extension, toggled from the Appearance panel. */
#define NOTCH_UUID "notchnux@adityasah.programs"

/* UUID of the macOS Control Centre shell extension, toggled from the Appearance panel. */
#define CC_UUID "macos-control-centre@pulsar.local"

CC_PANEL_REGISTER (CcBackgroundPanel, cc_background_panel)

static void on_settings_changed (CcBackgroundPanel *self);

static void
load_custom_css (CcBackgroundPanel *self)
{
  g_autoptr(GtkCssProvider) provider = NULL;
  const gchar *custom_css =
    "button.accent-button {\n"
    "  min-width: 28px;\n"
    "  min-height: 28px;\n"
    "  padding: 0;\n"
    "  margin: 4px;\n"
    "  border-radius: 9999px;\n"
    "  border: 2px solid rgba(255, 255, 255, 0.2);\n"
    "  box-shadow: 0 2px 5px rgba(0, 0, 0, 0.25);\n"
    "  transition: transform 150ms ease-in-out, outline 150ms ease-in-out;\n"
    "}\n"
    "button.accent-button:hover {\n"
    "  transform: scale(1.15);\n"
    "  box-shadow: 0 4px 8px rgba(0, 0, 0, 0.35);\n"
    "}\n"
    "button.accent-button:checked {\n"
    "  border: 2px solid @card_bg_color;\n"
    "  box-shadow: 0 0 0 2.5px @accent_bg_color;\n"
    "  transform: none;\n"
    "}\n"
    "button.accent-button.blue { background-image: none; background-color: #0088FF; }\n"
    "button.accent-button.teal { background-image: none; background-color: #2190a4; }\n"
    "button.accent-button.green { background-image: none; background-color: #79B757; }\n"
    "button.accent-button.yellow { background-image: none; background-color: #F3BA4B; }\n"
    "button.accent-button.orange { background-image: none; background-color: #E9873A; }\n"
    "button.accent-button.red { background-image: none; background-color: #ED5F5D; }\n"
    "button.accent-button.pink { background-image: none; background-color: #E55E9C; }\n"
    "button.accent-button.purple { background-image: none; background-color: #9A57A3; }\n"
    "button.accent-button.slate { background-image: none; background-color: #8C8C8C; }\n";

  provider = gtk_css_provider_new ();
  gtk_css_provider_load_from_string (provider, custom_css);
  gtk_style_context_add_provider_for_display (gdk_display_get_default (),
                                              GTK_STYLE_PROVIDER (provider),
                                              GTK_STYLE_PROVIDER_PRIORITY_USER);
}

static void
transition_screen (CcBackgroundPanel *self)
{
    g_autoptr(GError) error = NULL;

    if (!self->proxy)
        return;

    g_dbus_proxy_call_sync (self->proxy, "ScreenTransition", NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL, &error);

    if (error)
        g_warning ("Couldn't transition screen: %s", error->message);
}

static void
on_accent_color_toggled_cb (CcBackgroundPanel *self, GtkToggleButton *toggle)
{
    GDesktopAccentColor accent_color_from_key;
    GDesktopAccentColor accent_color = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (toggle), "accent-color"));

    if (!gtk_toggle_button_get_active (toggle))
        return;

    accent_color_from_key = g_settings_get_enum (self->interface_settings, INTERFACE_ACCENT_COLOR_KEY);

    /* Don't unnecessarily set the key again */
    if (accent_color == accent_color_from_key)
        return;

    transition_screen (self);

    g_settings_set_enum (self->interface_settings, INTERFACE_ACCENT_COLOR_KEY, accent_color);
}

/* Adapted from adw-inspector-page.c */
static const char *
get_color_tooltip (GDesktopAccentColor color)
{
    switch (color) {
    case G_DESKTOP_ACCENT_COLOR_BLUE:
        return _("Blue");
    case G_DESKTOP_ACCENT_COLOR_TEAL:
        return _("Teal");
    case G_DESKTOP_ACCENT_COLOR_GREEN:
        return _("Green");
    case G_DESKTOP_ACCENT_COLOR_YELLOW:
        return _("Yellow");
    case G_DESKTOP_ACCENT_COLOR_ORANGE:
        return _("Orange");
    case G_DESKTOP_ACCENT_COLOR_RED:
        return _("Red");
    case G_DESKTOP_ACCENT_COLOR_PINK:
        return _("Pink");
    case G_DESKTOP_ACCENT_COLOR_PURPLE:
        return _("Purple");
    case G_DESKTOP_ACCENT_COLOR_SLATE:
        return _("Slate");
    default:
        g_assert_not_reached ();
    }
}

static const char *
get_untranslated_color (GDesktopAccentColor color)
{
    switch (color) {
    case G_DESKTOP_ACCENT_COLOR_BLUE:
        return "blue";
    case G_DESKTOP_ACCENT_COLOR_TEAL:
        return "teal";
    case G_DESKTOP_ACCENT_COLOR_GREEN:
        return "green";
    case G_DESKTOP_ACCENT_COLOR_YELLOW:
        return "yellow";
    case G_DESKTOP_ACCENT_COLOR_ORANGE:
        return "orange";
    case G_DESKTOP_ACCENT_COLOR_RED:
        return "red";
    case G_DESKTOP_ACCENT_COLOR_PINK:
        return "pink";
    case G_DESKTOP_ACCENT_COLOR_PURPLE:
        return "purple";
    case G_DESKTOP_ACCENT_COLOR_SLATE:
        return "slate";
    default:
        g_assert_not_reached ();
    }
}

static void
setup_accent_color_toggles (CcBackgroundPanel *self)
{
    GDesktopAccentColor accent_color = g_settings_get_enum (self->interface_settings, INTERFACE_ACCENT_COLOR_KEY);
    GDesktopAccentColor i;

    for (i = G_DESKTOP_ACCENT_COLOR_BLUE; i <= G_DESKTOP_ACCENT_COLOR_SLATE; i++) {
        GtkWidget *button = GTK_WIDGET (gtk_toggle_button_new ());
        GtkToggleButton *grouping_button = GTK_TOGGLE_BUTTON (gtk_widget_get_first_child (self->accent_box));

        gtk_widget_set_tooltip_text (button, get_color_tooltip (i));
        gtk_widget_add_css_class (button, "accent-button");
        gtk_widget_add_css_class (button, get_untranslated_color (i));
        g_object_set_data (G_OBJECT (button), "accent-color", GINT_TO_POINTER (i));
        g_signal_connect_object (button, "toggled", G_CALLBACK (on_accent_color_toggled_cb), self, G_CONNECT_SWAPPED);

        if (grouping_button != NULL)
            gtk_toggle_button_set_group (GTK_TOGGLE_BUTTON (button), grouping_button);

        if (i == accent_color)
            gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (button), TRUE);

        gtk_box_append (GTK_BOX (self->accent_box), button);
    }
}

static void
reload_accent_color_toggles (CcBackgroundPanel *self)
{
    GDesktopAccentColor accent_color = g_settings_get_enum (self->interface_settings, INTERFACE_ACCENT_COLOR_KEY);
    GtkWidget *child;

    for (child = gtk_widget_get_first_child (self->accent_box); child; child = gtk_widget_get_next_sibling (child)) {
        GDesktopAccentColor child_color = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (child), "accent-color"));

        gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (child), child_color == accent_color);
    }
}

static void
reload_color_scheme (CcBackgroundPanel *self)
{
    GDesktopColorScheme scheme;

    scheme = g_settings_get_enum (self->interface_settings, INTERFACE_COLOR_SCHEME_KEY);

    if (scheme == G_DESKTOP_COLOR_SCHEME_DEFAULT) {
        gtk_toggle_button_set_active (self->default_toggle, TRUE);
    } else if (scheme == G_DESKTOP_COLOR_SCHEME_PREFER_LIGHT) {
        gtk_toggle_button_set_active (self->light_toggle, TRUE);
    } else if (scheme == G_DESKTOP_COLOR_SCHEME_PREFER_DARK) {
        gtk_toggle_button_set_active (self->dark_toggle, TRUE);
    }
}

static void
set_color_scheme (CcBackgroundPanel *self, GDesktopColorScheme color_scheme)
{
    GDesktopColorScheme scheme;

    scheme = g_settings_get_enum (self->interface_settings, INTERFACE_COLOR_SCHEME_KEY);

    /* We have to check the equality manually to avoid starting an unnecessary
     * screen transition */
    if (color_scheme == scheme)
        return;

    transition_screen (self);

    g_settings_set_enum (self->interface_settings, INTERFACE_COLOR_SCHEME_KEY, color_scheme);

    if (color_scheme == G_DESKTOP_COLOR_SCHEME_PREFER_DARK)
      {
        g_settings_set_string (self->interface_settings, "gtk-theme", "MacTahoe-Dark");
        g_spawn_command_line_async ("/usr/bin/pulsar-sync-accent --once", NULL);
      }
    else
      {
        g_settings_set_string (self->interface_settings, "gtk-theme", "MacTahoe-Light");
        g_spawn_command_line_async ("/usr/bin/pulsar-sync-accent --once", NULL);
      }
}

/* Color schemes */

static void
on_color_scheme_toggle_active_cb (CcBackgroundPanel *self)
{
    if (gtk_toggle_button_get_active (self->default_toggle))
        set_color_scheme (self, G_DESKTOP_COLOR_SCHEME_DEFAULT);
    else if (gtk_toggle_button_get_active (self->light_toggle))
        set_color_scheme (self, G_DESKTOP_COLOR_SCHEME_PREFER_LIGHT);
    else if (gtk_toggle_button_get_active (self->dark_toggle))
        set_color_scheme (self, G_DESKTOP_COLOR_SCHEME_PREFER_DARK);
}

static void
got_transition_proxy_cb (GObject *source_object, GAsyncResult *res, gpointer data)
{
    g_autoptr(GError) error = NULL;
    CcBackgroundPanel *self = data;

    self->proxy = g_dbus_proxy_new_for_bus_finish (res, &error);

    if (self->proxy == NULL) {
        g_warning ("Error creating proxy: %s", error->message);
        return;
    }
}

/* Background */

static void
update_preview (CcBackgroundPanel *self)
{
    CcBackgroundItem *current_background;

    current_background = self->current_background;
    cc_background_preview_set_item (self->default_preview, current_background);
    cc_background_preview_set_item (self->light_preview, current_background);
    cc_background_preview_set_item (self->dark_preview, current_background);
}

static void
reload_current_bg (CcBackgroundPanel *self)
{
    CcBackgroundItem *configured;
    GSettings *settings = NULL;
    g_autofree gchar *uri = NULL;
    g_autofree gchar *dark_uri = NULL;
    g_autofree gchar *pcolor = NULL;
    g_autofree gchar *scolor = NULL;

    /* initalise the current background information from settings */
    settings = self->settings;
    uri = g_settings_get_string (settings, WP_URI_KEY);
    if (uri && *uri == '\0')
        g_clear_pointer (&uri, g_free);

    configured = cc_background_item_new (uri);

    dark_uri = g_settings_get_string (settings, WP_URI_DARK_KEY);
    pcolor = g_settings_get_string (settings, WP_PCOLOR_KEY);
    scolor = g_settings_get_string (settings, WP_SCOLOR_KEY);
    g_object_set (G_OBJECT (configured), "name",
                  _("Current background"), "uri-dark", dark_uri, "placement",
                    g_settings_get_enum (settings, WP_OPTIONS_KEY), "shading",
                    g_settings_get_enum (settings, WP_SHADING_KEY), "primary-color", pcolor, "secondary-color", scolor,
                    NULL);

    g_clear_object (&self->current_background);
    self->current_background = configured;
    cc_background_item_load (configured, NULL);

    cc_background_chooser_set_active_item (self->background_chooser, configured);
}

static void
reset_settings_if_defaults (CcBackgroundPanel *self, GSettings *settings, gboolean check_dark)
{
    gsize i;
    const char *keys[] = { WP_URI_KEY, /* this key needs to be first */
                           WP_URI_DARK_KEY, WP_OPTIONS_KEY, WP_SHADING_KEY, WP_PCOLOR_KEY, WP_SCOLOR_KEY, NULL };

    for (i = 0; keys[i] != NULL; i++) {
        g_autoptr(GVariant) default_value = NULL;
        g_autoptr(GVariant) user_value = NULL;
        gboolean setting_is_default;

        if (!check_dark && g_str_equal (keys[i], WP_URI_DARK_KEY))
            continue;

        default_value = g_settings_get_default_value (settings, keys[i]);
        user_value = g_settings_get_value (settings, keys[i]);

        setting_is_default = g_variant_equal (default_value, user_value);

        /* As a courtesy to distros that are a little lackadaisical about making sure
         * schema defaults match the settings in the background item with the default
         * picture, we only look at the URI to determine if we shouldn't clean out dconf.
         *
         * In otherwords, we still clean out the picture-uri key from dconf when a user
         * selects the default background in control-center, even if after selecting it
         * e.g., primary-color still mismatches with schema defaults.
         */
        if (g_str_equal (keys[i], WP_URI_KEY) && !setting_is_default)
            return;

        if (setting_is_default)
            g_settings_reset (settings, keys[i]);
    }

    g_settings_apply (settings);
}

static void
set_background (CcBackgroundPanel *self, GSettings *settings, CcBackgroundItem *item, gboolean set_dark)
{
    GDesktopBackgroundStyle style;
    CcBackgroundItemFlags flags;
    g_autofree gchar *filename = NULL;
    const char *uri;

    if (item == NULL)
        return;

    uri = cc_background_item_get_uri (item);
    flags = cc_background_item_get_flags (item);

    g_settings_set_string (settings, WP_URI_KEY, uri);

    if (set_dark) {
        const char *uri_dark;

        uri_dark = cc_background_item_get_uri_dark (item);

        if (uri_dark && uri_dark[0])
            g_settings_set_string (settings, WP_URI_DARK_KEY, uri_dark);
        else
            g_settings_set_string (settings, WP_URI_DARK_KEY, uri);
    }

    /* Also set the placement if we have a URI and the previous value was none */
    if (flags & CC_BACKGROUND_ITEM_HAS_PLACEMENT) {
        g_settings_set_enum (settings, WP_OPTIONS_KEY, cc_background_item_get_placement (item));
    } else if (uri != NULL) {
        style = g_settings_get_enum (settings, WP_OPTIONS_KEY);
        if (style == G_DESKTOP_BACKGROUND_STYLE_NONE)
            g_settings_set_enum (settings, WP_OPTIONS_KEY, cc_background_item_get_placement (item));
    }

    if (flags & CC_BACKGROUND_ITEM_HAS_SHADING)
        g_settings_set_enum (settings, WP_SHADING_KEY, cc_background_item_get_shading (item));

    g_settings_set_string (settings, WP_PCOLOR_KEY, cc_background_item_get_pcolor (item));
    g_settings_set_string (settings, WP_SCOLOR_KEY, cc_background_item_get_scolor (item));

    /* Apply all changes */
    g_settings_apply (settings);

    /* Clean out dconf if the user went back to distro defaults */
    reset_settings_if_defaults (self, settings, set_dark);
}

static void
on_chooser_background_chosen_cb (CcBackgroundPanel *self, CcBackgroundItem *item)
{
  const char *uri = NULL;

  if (item)
    uri = cc_background_item_get_uri (item);

  if (uri)
    {
      g_autofree gchar *lower_uri = g_utf8_strdown (uri, -1);
      gboolean is_video = FALSE;

      if (strstr (lower_uri, ".mp4") || strstr (lower_uri, ".webm") ||
          strstr (lower_uri, ".mkv") || strstr (lower_uri, ".mov") ||
          strstr (lower_uri, ".avi") || strstr (lower_uri, ".gif") ||
          strstr (lower_uri, "live-wallpaper") || strstr (lower_uri, "pulsar-live-wallpaper") ||
          strstr (lower_uri, "poster-") || strstr (lower_uri, "poster"))
        {
          is_video = TRUE;
        }

      if (is_video)
        {
          g_autofree gchar *path = g_filename_from_uri (uri, NULL, NULL);
          if (path && (strstr (path, ".mp4") || strstr (path, ".webm") || strstr (path, ".mkv") || strstr (path, ".mov") || strstr (path, ".avi") || strstr (path, ".gif")))
            {
              g_autofree gchar *cmd = g_strdup_printf ("/usr/bin/pulsaros-live-wallpaper set '%s' &", path);
              g_spawn_command_line_async (cmd, NULL);
            }
          else
            {
              g_spawn_command_line_async ("/bin/sh -c '/usr/bin/pulsaros-live-wallpaper restore &'", NULL);
            }
        }
      else
        {
          /* Selected a static wallpaper -> stop video engine so the static background is displayed */
          g_spawn_command_line_async ("/bin/sh -c '/usr/bin/pulsaros-live-wallpaper stop'", NULL);
        }
    }

  g_signal_handlers_block_by_func (self->settings, on_settings_changed, self);

    set_background (self, self->settings, item, TRUE);
    set_background (self, self->lock_settings, item, FALSE);

    on_settings_changed (self);

    g_signal_handlers_unblock_by_func (self->settings, on_settings_changed, self);
}

static void
on_add_picture_button_clicked_cb (CcBackgroundPanel *self)
{
    cc_background_chooser_select_file (self->background_chooser);
}

static const char *
cc_background_panel_get_help_uri (CcPanel *panel)
{
    return "help:gnome-help/look-background";
}

static void
cc_background_panel_dispose (GObject *object)
{
    CcBackgroundPanel *self = CC_BACKGROUND_PANEL (object);

    g_clear_object (&self->settings);
    g_clear_object (&self->lock_settings);
    g_clear_object (&self->interface_settings);
    g_clear_object (&self->proxy);

    G_OBJECT_CLASS (cc_background_panel_parent_class)->dispose (object);
}

static void
cc_background_panel_finalize (GObject *object)
{
    CcBackgroundPanel *self = CC_BACKGROUND_PANEL (object);

    g_clear_object (&self->current_background);

    G_OBJECT_CLASS (cc_background_panel_parent_class)->finalize (object);
}

static void
on_pick_live_wallpaper_clicked_cb (CcBackgroundPanel *self)
{
  g_spawn_command_line_async ("/bin/sh -c '/usr/bin/pulsaros-live-wallpaper set-dialog'", NULL);
}

static void
on_stop_live_wallpaper_clicked_cb (CcBackgroundPanel *self)
{
  g_spawn_command_line_async ("/bin/sh -c '/usr/bin/pulsaros-live-wallpaper stop'", NULL);
}

static void
on_apply_cursor_tahoe_clicked_cb (CcBackgroundPanel *self)
{
  if (self->interface_settings)
    g_settings_set_string (self->interface_settings, "cursor-theme", "MacTahoe-light");
  g_spawn_command_line_async ("/bin/sh -c 'gsettings set org.gnome.desktop.interface cursor-theme MacTahoe-light'", NULL);
}

static void
on_apply_cursor_adwaita_clicked_cb (CcBackgroundPanel *self)
{
  if (self->interface_settings)
    g_settings_set_string (self->interface_settings, "cursor-theme", "Adwaita");
  g_spawn_command_line_async ("/bin/sh -c 'gsettings set org.gnome.desktop.interface cursor-theme Adwaita'", NULL);
}

static GSettings *
safe_settings_new (const gchar *schema_id, GSettingsSchema **out_schema)
{
  GSettingsSchemaSource *source = g_settings_schema_source_get_default ();
  g_autoptr(GSettingsSchema) schema = NULL;
  if (out_schema)
    *out_schema = NULL;
  if (!source)
    return NULL;
  schema = g_settings_schema_source_lookup (source, schema_id, TRUE);
  if (!schema)
    return NULL;
  if (out_schema)
    *out_schema = g_settings_schema_ref (schema);
  return g_settings_new (schema_id);
}

static void
safe_set_int (GSettings *settings, GSettingsSchema *schema, const gchar *key, gint val)
{
  if (settings && schema && g_settings_schema_has_key (schema, key))
    g_settings_set_int (settings, key, val);
}

static void
safe_set_double (GSettings *settings, GSettingsSchema *schema, const gchar *key, gdouble val)
{
  if (settings && schema && g_settings_schema_has_key (schema, key))
    g_settings_set_double (settings, key, val);
}

static void
safe_set_boolean (GSettings *settings, GSettingsSchema *schema, const gchar *key, gboolean val)
{
  if (settings && schema && g_settings_schema_has_key (schema, key))
    g_settings_set_boolean (settings, key, val);
}

static void
safe_set_string (GSettings *settings, GSettingsSchema *schema, const gchar *key, const gchar *val)
{
  if (settings && schema && g_settings_schema_has_key (schema, key))
    g_settings_set_string (settings, key, val);
}

static void
safe_set_strv (GSettings *settings, GSettingsSchema *schema, const gchar *key, const gchar * const *val)
{
  if (settings && schema && g_settings_schema_has_key (schema, key))
    g_settings_set_strv (settings, key, val);
}

static void
set_extension_enabled (const gchar *uuid, gboolean enable)
{
  g_autoptr(GSettingsSchema) schema = NULL;
  g_autoptr(GSettings) shell_settings = safe_settings_new ("org.gnome.shell", &schema);
  if (shell_settings && schema && g_settings_schema_has_key (schema, "enabled-extensions"))
    {
      g_auto(GStrv) enabled_exts = g_settings_get_strv (shell_settings, "enabled-extensions");
      g_autoptr(GPtrArray) new_list = g_ptr_array_new_with_free_func (g_free);
      gboolean found = FALSE;

      if (enabled_exts)
        {
          for (guint i = 0; enabled_exts[i] != NULL; i++)
            {
              if (g_str_equal (enabled_exts[i], uuid))
                {
                  found = TRUE;
                  if (enable)
                    g_ptr_array_add (new_list, g_strdup (enabled_exts[i]));
                }
              else
                {
                  g_ptr_array_add (new_list, g_strdup (enabled_exts[i]));
                }
            }
        }

      if (enable && !found)
        g_ptr_array_add (new_list, g_strdup (uuid));

      g_ptr_array_add (new_list, NULL);
      g_settings_set_strv (shell_settings, "enabled-extensions", (const gchar * const *) new_list->pdata);
    }

  if (shell_settings && schema && g_settings_schema_has_key (schema, "disabled-extensions"))
    {
      g_auto(GStrv) disabled_exts = g_settings_get_strv (shell_settings, "disabled-extensions");
      g_autoptr(GPtrArray) new_disabled = g_ptr_array_new_with_free_func (g_free);

      if (disabled_exts)
        {
          for (guint i = 0; disabled_exts[i] != NULL; i++)
            {
              if (!g_str_equal (disabled_exts[i], uuid))
                g_ptr_array_add (new_disabled, g_strdup (disabled_exts[i]));
            }
        }

      if (!enable)
        g_ptr_array_add (new_disabled, g_strdup (uuid));

      g_ptr_array_add (new_disabled, NULL);
      g_settings_set_strv (shell_settings, "disabled-extensions", (const gchar * const *) new_disabled->pdata);
    }

  if (enable)
    {
      g_autofree gchar *cmd = g_strdup_printf ("/bin/sh -c 'gnome-extensions enable \"%s\" >/dev/null 2>&1 &'", uuid);
      g_spawn_command_line_async (cmd, NULL);
    }
  else
    {
      g_autofree gchar *cmd = g_strdup_printf ("/bin/sh -c 'gnome-extensions disable \"%s\" >/dev/null 2>&1 &'", uuid);
      g_spawn_command_line_async (cmd, NULL);
    }
}

static gboolean
is_extension_enabled (const gchar *uuid)
{
  g_autoptr(GSettingsSchema) schema = NULL;
  g_autoptr(GSettings) shell_settings = safe_settings_new ("org.gnome.shell", &schema);
  gboolean found = FALSE;

  if (!shell_settings || !schema || !g_settings_schema_has_key (schema, "enabled-extensions"))
    return FALSE;

  g_auto(GStrv) enabled_exts = g_settings_get_strv (shell_settings, "enabled-extensions");
  if (enabled_exts)
    {
      for (guint i = 0; enabled_exts[i] != NULL; i++)
        {
          if (g_str_equal (enabled_exts[i], uuid))
            {
              found = TRUE;
              break;
            }
        }
    }

  return found;
}

static void
apply_desktop_effects_mode (gboolean use_liquid_glass)
{
  if (use_liquid_glass)
    {
      /* Liquid Glass handles everything: windows, dock, panel and menus. NO BMS. */
      set_extension_enabled ("liquid-glass@thinkingcoding1231.gmail.com", TRUE);
      set_extension_enabled ("blur-my-shell@aunetx", FALSE);

      /* Liquid Glass draws its own OSD/menu/notification glass. Blur my Shell
       * folds the volume/brightness popups ("osd-window") into its "popup"
       * component, so if it keeps blurring them while Liquid Glass is on, the
       * Fn OSD ends up with a second blur stacked on top of the glass. Turn the
       * popup component off so the OSD stays pure glass. */
      g_autoptr(GSettingsSchema) bms_popup_schema = NULL;
      g_autoptr(GSettings) bms_popup_settings = safe_settings_new ("org.gnome.shell.extensions.blur-my-shell.popup", &bms_popup_schema);
      if (bms_popup_settings && bms_popup_schema)
        safe_set_boolean (bms_popup_settings, bms_popup_schema, "blur", FALSE);

      /* The top bar must NEVER have blur in any mode. */
      g_autoptr(GSettingsSchema) bms_panel_schema = NULL;
      g_autoptr(GSettings) bms_panel_settings = safe_settings_new ("org.gnome.shell.extensions.blur-my-shell.panel", &bms_panel_schema);
      if (bms_panel_settings && bms_panel_schema)
        safe_set_boolean (bms_panel_settings, bms_panel_schema, "blur", FALSE);

      /* In Liquid Glass mode, Blur My Shell MUST NOT blur applications/windows or overview */
      g_autoptr(GSettingsSchema) bms_apps_schema = NULL;
      g_autoptr(GSettings) bms_apps_settings = safe_settings_new ("org.gnome.shell.extensions.blur-my-shell.applications", &bms_apps_schema);
      if (bms_apps_settings && bms_apps_schema)
        safe_set_boolean (bms_apps_settings, bms_apps_schema, "blur", FALSE);

      g_autoptr(GSettingsSchema) bms_overview_schema = NULL;
      g_autoptr(GSettings) bms_overview_settings = safe_settings_new ("org.gnome.shell.extensions.blur-my-shell.overview", &bms_overview_schema);
      if (bms_overview_settings && bms_overview_schema)
        safe_set_boolean (bms_overview_settings, bms_overview_schema, "blur", FALSE);

      g_autoptr(GSettingsSchema) bms_dash_schema = NULL;
      g_autoptr(GSettings) bms_dash_settings = safe_settings_new ("org.gnome.shell.extensions.blur-my-shell.dash-to-dock", &bms_dash_schema);
      if (bms_dash_settings && bms_dash_schema)
        safe_set_boolean (bms_dash_settings, bms_dash_schema, "blur", FALSE);

      /* 2. Configure Dash to Dock (Pulsar Dock) with shrink wrap enabled */
      g_autoptr(GSettingsSchema) dock_schema = NULL;
      g_autoptr(GSettings) dock_settings = safe_settings_new ("org.gnome.shell.extensions.dash-to-dock", &dock_schema);
      if (dock_settings && dock_schema)
        {
          safe_set_boolean (dock_settings, dock_schema, "apply-custom-theme", TRUE);
          safe_set_string (dock_settings, dock_schema, "transparency-mode", "FIXED");
          safe_set_double (dock_settings, dock_schema, "background-opacity", 0.0);
          safe_set_boolean (dock_settings, dock_schema, "customize-alphas", FALSE);
          safe_set_boolean (dock_settings, dock_schema, "custom-theme-shrink", TRUE);
          safe_set_double (dock_settings, dock_schema, "height-fraction", 0.9);
        }

      /* 3. Configure Liquid Glass presets safely using our tuned configuration */
      g_autoptr(GSettingsSchema) glass_schema = NULL;
      g_autoptr(GSettings) glass_settings = safe_settings_new ("org.gnome.shell.extensions.liquid-glass", &glass_schema);
      if (!glass_settings)
        glass_settings = safe_settings_new ("org.gnome.shell.extensions.liquid-glass@thinkingcoding1231.gmail.com", &glass_schema);

      if (glass_settings && glass_schema)
        {
          safe_set_int (glass_settings, glass_schema, "application-blur-radius", 5);
          safe_set_double (glass_settings, glass_schema, "application-content-opacity", 1.0);
          safe_set_double (glass_settings, glass_schema, "application-corner-radius", 20.0);
          safe_set_boolean (glass_settings, glass_schema, "application-glass-all-windows", TRUE);
          safe_set_string (glass_settings, glass_schema, "application-tint-color", "#000000");
          safe_set_double (glass_settings, glass_schema, "application-tint-strength", 0.10);
          const gchar *empty_list[] = { NULL };
          safe_set_strv (glass_settings, glass_schema, "application-window-whitelist", empty_list);
          safe_set_double (glass_settings, glass_schema, "dock-corner-radius", 16.0);
          safe_set_int (glass_settings, glass_schema, "dock-glass-expand", 3);
          safe_set_string (glass_settings, glass_schema, "dock-tint-color", "#000000");
          safe_set_double (glass_settings, glass_schema, "dock-tint-strength", 0.12);
          safe_set_int (glass_settings, glass_schema, "dock-blur-radius", 5);
          safe_set_boolean (glass_settings, glass_schema, "enable-dock-glass", TRUE);
          safe_set_boolean (glass_settings, glass_schema, "enable-application-glass", TRUE);
          safe_set_boolean (glass_settings, glass_schema, "enable-menu-glass", TRUE);
          safe_set_boolean (glass_settings, glass_schema, "enable-notification-glass", TRUE);
          safe_set_boolean (glass_settings, glass_schema, "enable-osd-glass", TRUE);
          safe_set_boolean (glass_settings, glass_schema, "enable-quick-settings-glass", TRUE);
          safe_set_double (glass_settings, glass_schema, "glass-chroma-strength", 0.0);
          safe_set_double (glass_settings, glass_schema, "glass-displacement-scale", 188.37209302325581);
          safe_set_double (glass_settings, glass_schema, "glass-edge-smoothing", 0.0);
          safe_set_double (glass_settings, glass_schema, "glass-ior", 2.0175438596491229);
          safe_set_double (glass_settings, glass_schema, "glass-max-z", 16.981132075471699);
          safe_set_double (glass_settings, glass_schema, "glass-profile-shape-n", 20.0);
          safe_set_double (glass_settings, glass_schema, "glass-rim-width", 4.8);
          safe_set_double (glass_settings, glass_schema, "glass-specular-intensity", 0.0);
          safe_set_double (glass_settings, glass_schema, "menu-corner-radius", 14.0);
          safe_set_int (glass_settings, glass_schema, "menu-glass-expand", 4);
          safe_set_string (glass_settings, glass_schema, "menu-tint-color", "#000000");
          safe_set_double (glass_settings, glass_schema, "notification-corner-radius", 16.0);
          safe_set_string (glass_settings, glass_schema, "notification-tint-color", "#000000");
          safe_set_double (glass_settings, glass_schema, "osd-corner-radius", 16.0);
          safe_set_string (glass_settings, glass_schema, "osd-tint-color", "#000000");
          safe_set_double (glass_settings, glass_schema, "quick-settings-corner-radius", 18.0);
          safe_set_boolean (glass_settings, glass_schema, "output-logs", FALSE);
        }

      /* Execute dconf writes in background as non-blocking safe helper */
      g_autofree gchar *dconf_script = g_strdup (
        "/bin/sh -c \""
        "dconf write /org/gnome/shell/extensions/liquid-glass/application-blur-radius '5' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/application-content-opacity '1.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/application-corner-radius '20.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/application-glass-all-windows 'true' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/application-tint-color \\\"'#000000'\\\" ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/application-tint-strength '0.10' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/application-window-whitelist '@as []' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/dock-corner-radius '16.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/dock-glass-expand '3' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/dock-tint-color \\\"'#000000'\\\" ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-dock-glass 'true' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-application-glass 'true' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-menu-glass 'true' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-notification-glass 'true' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-osd-glass 'true' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/enable-quick-settings-glass 'true' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/menu-corner-radius '14.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/menu-glass-expand '4' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/panel-menu-corner-radius '14.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/panel-menu-glass-expand '4' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/desktop-menu-corner-radius '14.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/notification-corner-radius '16.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/osd-corner-radius '16.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/quick-settings-corner-radius '18.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-chroma-strength '0.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-displacement-scale '188.37209302325581' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-edge-smoothing '0.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-ior '2.0175438596491229' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-max-z '16.981132075471699' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-profile-shape-n '20.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-rim-width '4.8' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/glass-specular-intensity '0.0' ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/menu-tint-color \\\"'#000000'\\\" ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/notification-tint-color \\\"'#000000'\\\" ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/osd-tint-color \\\"'#000000'\\\" ; "
        "dconf write /org/gnome/shell/extensions/liquid-glass/output-logs 'false' ; "
        "gnome-extensions disable blur-my-shell@aunetx 2>/dev/null ; "
        "gnome-extensions enable liquid-glass@thinkingcoding1231.gmail.com 2>/dev/null ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.applications blur false 2>/dev/null ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.overview blur false 2>/dev/null ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock blur false 2>/dev/null ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.popup blur false 2>/dev/null ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.panel blur false 2>/dev/null ; "
        "gsettings set org.gnome.shell.extensions.dash-to-dock apply-custom-theme true ; "
        "gsettings set org.gnome.shell.extensions.dash-to-dock transparency-mode 'FIXED' ; "
        "gsettings set org.gnome.shell.extensions.dash-to-dock background-opacity 0.0 ; "
        "gsettings set org.gnome.shell.extensions.dash-to-dock custom-theme-shrink true ; "
        "gsettings set org.gnome.shell.extensions.dash-to-dock customize-alphas false >/dev/null 2>&1 &\""
      );
      g_spawn_command_line_async (dconf_script, NULL);
    }
  else
    {
      /* 1. Toggle extension states: disable liquid glass, enable blur my shell */
      set_extension_enabled ("liquid-glass@thinkingcoding1231.gmail.com", FALSE);
      set_extension_enabled ("blur-my-shell@aunetx", TRUE);

      /* 2. Restore Dash to Dock (Pulsar Dock) default Pulsar OS settings */
      g_autoptr(GSettingsSchema) dock_schema = NULL;
      g_autoptr(GSettings) dock_settings = safe_settings_new ("org.gnome.shell.extensions.dash-to-dock", &dock_schema);
      if (dock_settings && dock_schema)
        {
          safe_set_boolean (dock_settings, dock_schema, "apply-custom-theme", FALSE);
          safe_set_string (dock_settings, dock_schema, "transparency-mode", "FIXED");
          safe_set_double (dock_settings, dock_schema, "background-opacity", 0.15);
          safe_set_boolean (dock_settings, dock_schema, "customize-alphas", FALSE);
          safe_set_boolean (dock_settings, dock_schema, "custom-theme-shrink", TRUE);
          safe_set_double (dock_settings, dock_schema, "height-fraction", 0.9);
        }

      /* 3. Restore Blur my Shell dock & panel settings (top bar MUST NEVER have blur) */
      g_autoptr(GSettingsSchema) bms_panel_schema = NULL;
      g_autoptr(GSettings) bms_panel_settings = safe_settings_new ("org.gnome.shell.extensions.blur-my-shell.panel", &bms_panel_schema);
      if (bms_panel_settings && bms_panel_schema)
        {
          safe_set_boolean (bms_panel_settings, bms_panel_schema, "blur", FALSE);
          safe_set_int (bms_panel_settings, bms_panel_schema, "sigma", 30);
          safe_set_double (bms_panel_settings, bms_panel_schema, "brightness", 0.60);
        }

      g_autoptr(GSettingsSchema) bms_dock_schema = NULL;
      g_autoptr(GSettings) bms_dock_settings = safe_settings_new ("org.gnome.shell.extensions.blur-my-shell.dash-to-dock", &bms_dock_schema);
      if (bms_dock_settings && bms_dock_schema)
        {
          safe_set_boolean (bms_dock_settings, bms_dock_schema, "blur", TRUE);
          safe_set_boolean (bms_dock_settings, bms_dock_schema, "override-background", TRUE);
          safe_set_int (bms_dock_settings, bms_dock_schema, "style-dash-to-dock", 2);
          safe_set_int (bms_dock_settings, bms_dock_schema, "sigma", 30);
          safe_set_double (bms_dock_settings, bms_dock_schema, "brightness", 0.64);
          safe_set_string (bms_dock_settings, bms_dock_schema, "pipeline", "pipeline_default_rounded");
          safe_set_boolean (bms_dock_settings, bms_dock_schema, "unblur-in-overview", TRUE);
          safe_set_boolean (bms_dock_settings, bms_dock_schema, "static-blur", TRUE);
        }

      g_autoptr(GSettingsSchema) bms_popup_schema = NULL;
      g_autoptr(GSettings) bms_popup_settings = safe_settings_new ("org.gnome.shell.extensions.blur-my-shell.popup", &bms_popup_schema);
      if (bms_popup_settings && bms_popup_schema)
        safe_set_boolean (bms_popup_settings, bms_popup_schema, "blur", TRUE);

      g_autoptr(GSettingsSchema) bms_overview_schema = NULL;
      g_autoptr(GSettings) bms_overview_settings = safe_settings_new ("org.gnome.shell.extensions.blur-my-shell.overview", &bms_overview_schema);
      if (bms_overview_settings && bms_overview_schema)
        safe_set_boolean (bms_overview_settings, bms_overview_schema, "blur", TRUE);

      const gchar *dock_script =
        "/bin/sh -c \""
        "gnome-extensions disable liquid-glass@thinkingcoding1231.gmail.com 2>/dev/null ; "
        "gnome-extensions enable blur-my-shell@aunetx 2>/dev/null ; "
        "gsettings set org.gnome.shell.extensions.dash-to-dock apply-custom-theme false ; "
        "gsettings set org.gnome.shell.extensions.dash-to-dock transparency-mode 'FIXED' ; "
        "gsettings set org.gnome.shell.extensions.dash-to-dock background-opacity 0.15 ; "
        "gsettings set org.gnome.shell.extensions.dash-to-dock custom-theme-shrink true ; "
        "gsettings set org.gnome.shell.extensions.dash-to-dock customize-alphas false ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock blur true ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock override-background true ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock style-dash-to-dock 2 ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock sigma 30 ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock brightness 0.64 ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock pipeline 'pipeline_default_rounded' ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock unblur-in-overview true ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.dash-to-dock static-blur true ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.panel blur false ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.panel sigma 30 ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.popup blur true ; "
        "gsettings set org.gnome.shell.extensions.blur-my-shell.overview blur true >/dev/null 2>&1 &\"";
      g_spawn_command_line_async (dock_script, NULL);
    }
}

static void
on_liquid_glass_active_changed_cb (CcBackgroundPanel *self)
{
  gboolean active;

  if (!self->liquid_glass_switch_row)
    return;

  active = adw_switch_row_get_active (self->liquid_glass_switch_row);
  apply_desktop_effects_mode (active);
}

static void
on_liquid_glass_style_selected_cb (CcBackgroundPanel *self)
{
  guint selected;

  if (!self->liquid_glass_style_row)
    return;

  selected = adw_combo_row_get_selected (self->liquid_glass_style_row);
  if (selected == 0)
    g_spawn_command_line_async ("/usr/bin/pulsaros-set-liquid-glass-style new", NULL);
  else
    g_spawn_command_line_async ("/usr/bin/pulsaros-set-liquid-glass-style classic", NULL);
}

static void
on_open_liquid_glass_prefs_clicked_cb (CcBackgroundPanel *self)
{
  g_spawn_command_line_async ("gnome-extensions prefs liquid-glass@thinkingcoding1231.gmail.com", NULL);
}

static void
on_icon_theme_selected_cb (CcBackgroundPanel *self)
{
  guint selected;
  g_autoptr(GSettings) iface_settings = NULL;

  if (!self->icon_theme_row)
    return;

  selected = adw_combo_row_get_selected (self->icon_theme_row);
  iface_settings = g_settings_new ("org.gnome.desktop.interface");

  // PulsarSymbols is the Pulsar OS icon theme and inherits the selected macOS
  // family. Keep it active; switching the base family must not discard the SF
  // Symbols layer.
  if (g_file_test ("/usr/share/icons/PulsarSymbols/index.theme", G_FILE_TEST_EXISTS))
    {
      g_settings_set_string (iface_settings, "icon-theme", "PulsarSymbols");
      return;
    }

  if (selected == 1)
    g_settings_set_string (iface_settings, "icon-theme", "macOS-27-Icons");
  else
    {
      g_autofree gchar *scheme = g_settings_get_string (iface_settings, "color-scheme");
      if (g_strcmp0 (scheme, "prefer-light") == 0 || g_strcmp0 (scheme, "default") == 0)
        g_settings_set_string (iface_settings, "icon-theme", "MacTahoe-blue-light");
      else
        g_settings_set_string (iface_settings, "icon-theme", "MacTahoe-blue-dark");
    }
}

static void
on_activate_spotlight_python_clicked_cb (CcBackgroundPanel *self)
{
  g_spawn_command_line_async ("/bin/sh -c '/usr/bin/pulsaros-toggle-launcher spotlight'", NULL);
}

static void
on_activate_gnome_overview_clicked_cb (CcBackgroundPanel *self)
{
  g_spawn_command_line_async ("/bin/sh -c '/usr/bin/pulsaros-toggle-launcher overview'", NULL);
}

static void
on_macos_remap_active_changed_cb (CcBackgroundPanel *self)
{
  gboolean active;

  if (!self->macos_remap_switch_row)
    return;

  active = adw_switch_row_get_active (self->macos_remap_switch_row);
  if (active)
    g_spawn_command_line_async ("/bin/sh -c '/usr/bin/pulsaros-toggle-remap macos'", NULL);
  else
    g_spawn_command_line_async ("/bin/sh -c '/usr/bin/pulsaros-toggle-remap gnome'", NULL);
}

static void
on_macos_fullscreen_active_changed_cb (CcBackgroundPanel *self)
{
  gboolean active;

  if (!self->macos_fullscreen_switch_row)
    return;

  active = adw_switch_row_get_active (self->macos_fullscreen_switch_row);
  if (active)
    g_spawn_command_line_async ("/bin/sh -c 'gsettings set org.gnome.shell.extensions.pulsaros-global-menu macos-fullscreen-spaces true'", NULL);
  else
    g_spawn_command_line_async ("/bin/sh -c 'gsettings set org.gnome.shell.extensions.pulsaros-global-menu macos-fullscreen-spaces false'", NULL);
}

static void
on_notch_active_changed_cb (CcBackgroundPanel *self)
{
  if (!self->notch_switch_row)
    return;

  set_extension_enabled (NOTCH_UUID, adw_switch_row_get_active (self->notch_switch_row));
}

static void
on_notch_prefs_clicked_cb (CcBackgroundPanel *self)
{
  g_spawn_command_line_async ("/bin/sh -c 'gnome-extensions prefs notchnux@adityasah.programs >/dev/null 2>&1 &'", NULL);
}

static void
on_cc_active_changed_cb (CcBackgroundPanel *self)
{
  if (!self->cc_switch_row)
    return;

  set_extension_enabled (CC_UUID, adw_switch_row_get_active (self->cc_switch_row));
}

static void
on_restore_shell_layout_clicked_cb (CcBackgroundPanel *self)
{
  g_spawn_command_line_async ("/bin/sh -c '/usr/bin/pulsaros-restore-shell-layout'", NULL);
  if (self->toast_overlay)
    adw_toast_overlay_add_toast (self->toast_overlay,
                                 adw_toast_new (_("Restaurando diseño de la shell…")));
}

static void read_downloader_output_async (CcBackgroundPanel *self, GDataInputStream *data_stream);

static void
on_downloader_line_read (GObject      *source,
                         GAsyncResult *result,
                         gpointer      user_data)
{
  CcBackgroundPanel *self = CC_BACKGROUND_PANEL (user_data);
  GDataInputStream *data_stream = G_DATA_INPUT_STREAM (source);
  g_autoptr(GError) error = NULL;
  gsize length = 0;
  g_autofree gchar *line = g_data_input_stream_read_line_finish (data_stream, result, &length, &error);

  if (error != NULL || line == NULL)
    {
      /* Subprocess finished or pipe closed */
      g_object_unref (data_stream);

      if (self->download_spinner)
        {
          gtk_spinner_stop (self->download_spinner);
          gtk_widget_set_visible (GTK_WIDGET (self->download_spinner), FALSE);
        }
      if (self->download_progress_bar)
        gtk_widget_set_visible (GTK_WIDGET (self->download_progress_bar), FALSE);
      if (self->download_wallpapers_btn)
        {
          gtk_widget_set_visible (GTK_WIDGET (self->download_wallpapers_btn), TRUE);
          gtk_button_set_label (self->download_wallpapers_btn, _("Reinstall…"));
          gtk_widget_remove_css_class (GTK_WIDGET (self->download_wallpapers_btn), "suggested-action");
        }
      if (self->download_wallpapers_row)
        {
          adw_preferences_row_set_title (ADW_PREFERENCES_ROW (self->download_wallpapers_row),
                                         _("macOS 5K/6K Wallpaper Collection (Installed)"));
          adw_action_row_set_subtitle (self->download_wallpapers_row,
                                       _("Collection installed (42 wallpapers). Click to reinstall or update."));
        }

      AdwToast *toast = adw_toast_new (_("macOS wallpapers downloaded and ready in Settings!"));
      adw_toast_set_timeout (toast, 5);
      adw_toast_overlay_add_toast (self->toast_overlay, toast);

      reload_current_bg (self);
      update_preview (self);
      return;
    }

  /* Parse progress line: PROGRESS:<fraction>:<current>/<total>:<filename> */
  if (g_str_has_prefix (line, "PROGRESS:"))
    {
      gchar **parts = g_strsplit (line, ":", 4);
      if (g_strv_length (parts) >= 4)
        {
          double frac = g_ascii_strtod (parts[1], NULL);
          const gchar *count_str = parts[2];
          const gchar *filename = parts[3];

          if (self->download_progress_bar)
            {
              gtk_progress_bar_set_fraction (self->download_progress_bar, frac);
              g_autofree gchar *perc_text = g_strdup_printf ("%d%%", (int)(frac * 100.0));
              gtk_progress_bar_set_text (self->download_progress_bar, perc_text);
            }

          if (self->download_wallpapers_row && g_strcmp0 (filename, "DONE") != 0)
            {
              g_autofree gchar *sub_text = g_strdup_printf (_("Downloading %s: %s"), count_str, filename);
              adw_action_row_set_subtitle (self->download_wallpapers_row, sub_text);
            }
        }
      g_strfreev (parts);
    }

  /* Continue reading next line */
  read_downloader_output_async (self, data_stream);
}

static void
read_downloader_output_async (CcBackgroundPanel *self,
                              GDataInputStream  *data_stream)
{
  g_data_input_stream_read_line_async (data_stream,
                                       G_PRIORITY_DEFAULT,
                                       NULL,
                                       on_downloader_line_read,
                                       self);
}

static void
on_download_dialog_response_cb (AdwAlertDialog *dialog,
                                const gchar    *response,
                                gpointer        user_data)
{
  CcBackgroundPanel *self = CC_BACKGROUND_PANEL (user_data);

  if (g_strcmp0 (response, "download") == 0)
    {
      AdwToast *toast = adw_toast_new (_("Downloading macOS wallpaper collection from repository…"));
      adw_toast_set_timeout (toast, 5);
      adw_toast_overlay_add_toast (self->toast_overlay, toast);

      if (self->download_wallpapers_btn)
        gtk_widget_set_visible (GTK_WIDGET (self->download_wallpapers_btn), FALSE);
      if (self->download_progress_bar)
        {
          gtk_progress_bar_set_fraction (self->download_progress_bar, 0.0);
          gtk_progress_bar_set_text (self->download_progress_bar, "0%");
          gtk_widget_set_visible (GTK_WIDGET (self->download_progress_bar), TRUE);
        }
      if (self->download_spinner)
        {
          gtk_widget_set_visible (GTK_WIDGET (self->download_spinner), TRUE);
          gtk_spinner_start (self->download_spinner);
        }
      if (self->download_wallpapers_row)
        adw_action_row_set_subtitle (self->download_wallpapers_row, _("Starting download…"));

      /* Launch downloader helper with stdout pipe for real-time progress */
      g_autoptr(GSubprocessLauncher) launcher = g_subprocess_launcher_new (G_SUBPROCESS_FLAGS_STDOUT_PIPE);
      g_autoptr(GError) error = NULL;
      GSubprocess *proc = g_subprocess_launcher_spawn (launcher, &error, "/usr/bin/pulsaros-download-wallpapers", NULL);

      if (proc != NULL)
        {
          GInputStream *stdout_pipe = g_subprocess_get_stdout_pipe (proc);
          GDataInputStream *data_stream = g_data_input_stream_new (stdout_pipe);
          read_downloader_output_async (self, data_stream);
        }
      else
        {
          if (self->download_spinner)
            {
              gtk_spinner_stop (self->download_spinner);
              gtk_widget_set_visible (GTK_WIDGET (self->download_spinner), FALSE);
            }
          if (self->download_progress_bar)
            gtk_widget_set_visible (GTK_WIDGET (self->download_progress_bar), FALSE);
          if (self->download_wallpapers_btn)
            gtk_widget_set_visible (GTK_WIDGET (self->download_wallpapers_btn), TRUE);
        }
    }
}

static void
on_download_wallpapers_clicked_cb (CcBackgroundPanel *self)
{
  GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (self));
  AdwDialog *dialog;

  dialog = adw_alert_dialog_new (
    _("Apple macOS Wallpapers"),
    _("Intellectual Property & Copyright Notice:\n\n"
      "All wallpapers in this collection are the exclusive intellectual property and registered trademarks of Apple Inc.\n\n"
      "Pulsar OS does not bundle these wallpapers pre-installed in order to respect copyright policies. "
      "By clicking “Download”, you confirm that you are downloading them for your own personal and private use from the public GitHub repository.\n\n"
      "Do you want to download and install this collection?")
  );

  adw_alert_dialog_add_response (ADW_ALERT_DIALOG (dialog), "cancel", _("Cancel"));
  adw_alert_dialog_add_response (ADW_ALERT_DIALOG (dialog), "download", _("Download"));
  adw_alert_dialog_set_response_appearance (ADW_ALERT_DIALOG (dialog), "download", ADW_RESPONSE_SUGGESTED);
  adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "download");
  adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "cancel");

  g_signal_connect (dialog, "response", G_CALLBACK (on_download_dialog_response_cb), self);

  if (GTK_IS_WIDGET (root))
    adw_dialog_present (dialog, GTK_WIDGET (root));
}

static void
show_wallpaper_action (GtkWidget *widget, const char *action_name, GVariant *parameter)
{
  CcBackgroundPanel *self = CC_BACKGROUND_PANEL (widget);
  GtkWidget *scrolled = gtk_widget_get_ancestor (self->wallpaper_group, GTK_TYPE_SCROLLED_WINDOW);
  graphene_point_t p;

  if (scrolled &&
      gtk_widget_compute_point (self->wallpaper_group, scrolled, &GRAPHENE_POINT_INIT (0, 0), &p))
    {
      GtkAdjustment *adj = gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (scrolled));

      gtk_adjustment_set_value (adj, gtk_adjustment_get_value (adj) + p.y);
    }
}

static void
cc_background_panel_class_init (CcBackgroundPanelClass *klass)
{
    GObjectClass *object_class = G_OBJECT_CLASS (klass);
    CcPanelClass *panel_class = CC_PANEL_CLASS (klass);
    GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

    g_type_ensure (CC_TYPE_BACKGROUND_CHOOSER);
    g_type_ensure (CC_TYPE_BACKGROUND_PREVIEW);

    panel_class->get_help_uri = cc_background_panel_get_help_uri;

    object_class->dispose = cc_background_panel_dispose;
    object_class->finalize = cc_background_panel_finalize;

    gtk_widget_class_set_template_from_resource (widget_class,
                                                 "/org/gnome/control-center/background/cc-background-panel.ui");

  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, accent_box);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, wallpaper_group);
  gtk_widget_class_install_action (widget_class, "background.show-wallpaper", NULL, show_wallpaper_action);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, background_chooser);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, toast_overlay);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, default_preview);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, dark_preview);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, light_preview);

  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, default_toggle);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, dark_toggle);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, light_toggle);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, macos_remap_switch_row);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, macos_fullscreen_switch_row);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, liquid_glass_switch_row);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, liquid_glass_style_row);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, icon_theme_row);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, notch_switch_row);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, cc_switch_row);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, download_wallpapers_row);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, download_wallpapers_btn);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, download_progress_bar);
  gtk_widget_class_bind_template_child (widget_class, CcBackgroundPanel, download_spinner);

  gtk_widget_class_bind_template_callback (widget_class, on_color_scheme_toggle_active_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_chooser_background_chosen_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_add_picture_button_clicked_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_pick_live_wallpaper_clicked_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_stop_live_wallpaper_clicked_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_apply_cursor_tahoe_clicked_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_apply_cursor_adwaita_clicked_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_liquid_glass_active_changed_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_liquid_glass_style_selected_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_open_liquid_glass_prefs_clicked_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_icon_theme_selected_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_activate_spotlight_python_clicked_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_activate_gnome_overview_clicked_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_macos_remap_active_changed_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_macos_fullscreen_active_changed_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_notch_active_changed_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_notch_prefs_clicked_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_cc_active_changed_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_restore_shell_layout_clicked_cb);
  gtk_widget_class_bind_template_callback (widget_class, on_download_wallpapers_clicked_cb);
}

static void
on_settings_changed (CcBackgroundPanel *self)
{
    reload_current_bg (self);
    update_preview (self);
}

static void
cc_background_panel_init (CcBackgroundPanel *self)
{
  g_resources_register (cc_background_get_resource ());

  gtk_widget_init_template (GTK_WIDGET (self));

  if (self->macos_remap_switch_row)
    {
      g_autoptr(GSettings) input_settings = g_settings_new ("org.gnome.desktop.input-sources");
      g_auto(GStrv) options = g_settings_get_strv (input_settings, "xkb-options");
      gboolean has_remap = FALSE;
      if (options)
        {
          for (guint i = 0; options[i] != NULL; i++)
            {
              if (g_str_equal (options[i], "ctrl:swap_lwin_lctl"))
                {
                  has_remap = TRUE;
                  break;
                }
            }
        }
      adw_switch_row_set_active (self->macos_remap_switch_row, has_remap);
    }

  if (self->macos_fullscreen_switch_row)
    {
      g_autoptr(GSettings) ext_settings = g_settings_new ("org.gnome.shell.extensions.pulsaros-global-menu");
      if (ext_settings)
        {
          gboolean fs_active = g_settings_get_boolean (ext_settings, "macos-fullscreen-spaces");
          adw_switch_row_set_active (self->macos_fullscreen_switch_row, fs_active);
        }
    }

  if (self->liquid_glass_switch_row)
    {
      g_autoptr(GSettingsSchema) schema = NULL;
      g_autoptr(GSettings) shell_settings = safe_settings_new ("org.gnome.shell", &schema);
      gboolean lg_active = FALSE;
      if (shell_settings && schema && g_settings_schema_has_key (schema, "enabled-extensions"))
        {
          g_auto(GStrv) enabled_exts = g_settings_get_strv (shell_settings, "enabled-extensions");
          if (enabled_exts)
            {
              for (guint i = 0; enabled_exts[i] != NULL; i++)
                {
                  if (g_str_equal (enabled_exts[i], "liquid-glass@thinkingcoding1231.gmail.com"))
                    {
                      lg_active = TRUE;
                      break;
                    }
                }
            }
        }
      g_signal_handlers_block_by_func (self->liquid_glass_switch_row, on_liquid_glass_active_changed_cb, self);
      adw_switch_row_set_active (self->liquid_glass_switch_row, lg_active);
      g_signal_handlers_unblock_by_func (self->liquid_glass_switch_row, on_liquid_glass_active_changed_cb, self);
    }

  if (self->liquid_glass_style_row)
    {
      g_autofree gchar *out = NULL;
      guint initial_idx = 0;
      if (g_spawn_command_line_sync ("/usr/bin/pulsaros-set-liquid-glass-style status", &out, NULL, NULL, NULL) && out)
        {
          g_strstrip (out);
          if (g_strcmp0 (out, "classic") == 0)
            initial_idx = 1;
        }
      g_signal_handlers_block_by_func (self->liquid_glass_style_row, on_liquid_glass_style_selected_cb, self);
      adw_combo_row_set_selected (self->liquid_glass_style_row, initial_idx);
      g_signal_handlers_unblock_by_func (self->liquid_glass_style_row, on_liquid_glass_style_selected_cb, self);
    }

  if (self->icon_theme_row)
    {
      g_autoptr(GSettings) iface_settings = g_settings_new ("org.gnome.desktop.interface");
      g_autofree gchar *current_icon = g_settings_get_string (iface_settings, "icon-theme");
      guint initial_idx = 0;
      if (current_icon && (g_str_has_prefix (current_icon, "macOS-27") || g_strcmp0 (current_icon, "macOS-27-Icons") == 0))
        initial_idx = 1;

      g_signal_handlers_block_by_func (self->icon_theme_row, on_icon_theme_selected_cb, self);
      adw_combo_row_set_selected (self->icon_theme_row, initial_idx);
      g_signal_handlers_unblock_by_func (self->icon_theme_row, on_icon_theme_selected_cb, self);
    }

  if (self->notch_switch_row)
    {
      gboolean notch_active = is_extension_enabled (NOTCH_UUID);
      g_signal_handlers_block_by_func (self->notch_switch_row, on_notch_active_changed_cb, self);
      adw_switch_row_set_active (self->notch_switch_row, notch_active);
      g_signal_handlers_unblock_by_func (self->notch_switch_row, on_notch_active_changed_cb, self);
    }

  if (self->cc_switch_row)
    {
      gboolean cc_active = is_extension_enabled (CC_UUID);
      g_signal_handlers_block_by_func (self->cc_switch_row, on_cc_active_changed_cb, self);
      adw_switch_row_set_active (self->cc_switch_row, cc_active);
      g_signal_handlers_unblock_by_func (self->cc_switch_row, on_cc_active_changed_cb, self);
    }

  if (g_file_test ("/usr/share/backgrounds/macos/tahoe.png", G_FILE_TEST_EXISTS))
    {
      if (self->download_wallpapers_btn)
        {
          gtk_button_set_label (self->download_wallpapers_btn, _("Reinstall…"));
          gtk_widget_remove_css_class (GTK_WIDGET (self->download_wallpapers_btn), "suggested-action");
        }
      if (self->download_wallpapers_row)
        {
          adw_preferences_row_set_title (ADW_PREFERENCES_ROW (self->download_wallpapers_row),
                                         _("macOS 5K/6K Wallpaper Collection (Installed)"));
          adw_action_row_set_subtitle (self->download_wallpapers_row,
                                       _("Collection installed (42 wallpapers). Click to reinstall or update."));
        }
    }

  self->connection = g_application_get_dbus_connection (g_application_get_default ());

  self->settings = g_settings_new (WP_PATH_ID);
  g_settings_delay (self->settings);
 
  self->lock_settings = g_settings_new (WP_LOCK_PATH_ID);
  g_settings_delay (self->lock_settings);

  self->interface_settings = g_settings_new (INTERFACE_PATH_ID);

  /* Load the background */
  reload_current_bg (self);
  update_preview (self);

  /* Background settings */
  g_signal_connect_object (self->settings, "changed", G_CALLBACK (on_settings_changed), self, G_CONNECT_SWAPPED);

  /* Interface settings */
  reload_color_scheme (self);
  setup_accent_color_toggles (self);

  g_signal_connect_object (self->interface_settings,
                           "changed::" INTERFACE_COLOR_SCHEME_KEY,
                           G_CALLBACK (reload_color_scheme),
                           self,
                           G_CONNECT_SWAPPED);

  g_signal_connect_object (self->interface_settings,
                           "changed::" INTERFACE_ACCENT_COLOR_KEY,
                           G_CALLBACK (reload_accent_color_toggles),
                           self,
                           G_CONNECT_SWAPPED);

  g_dbus_proxy_new_for_bus (G_BUS_TYPE_SESSION,
                            G_DBUS_PROXY_FLAGS_NONE,
                            NULL,
                            "org.gnome.Shell",
                            "/org/gnome/Shell",
                            "org.gnome.Shell",
                            NULL,
                            got_transition_proxy_cb,
                            self);

  load_custom_css (self);
}
