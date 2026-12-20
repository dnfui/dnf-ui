// SPDX-License-Identifier: MIT
#include "ui/common/color_scheme.hpp"

static void
on_color_scheme_changed(GSettings *settings, gchar *, gpointer)
{
  gchar *scheme = g_settings_get_string(settings, "color-scheme");
  const gboolean prefer_dark = g_strcmp0(scheme, "prefer-dark") == 0;
  g_free(scheme);

  GtkSettings *gtk_settings = gtk_settings_get_default();
#if GTK_CHECK_VERSION(4, 20, 0)
  // NOTE: Older GTK needs even an unchanged write to restore theme resources after a system notification.
  // On GTK 4.24, a redundant write can instead discard the styles of a named theme.
  if (gtk_check_version(4, 24, 0) == nullptr) {
    gboolean current_prefer_dark = FALSE;
    GtkInterfaceColorScheme color_scheme;
    g_object_get(gtk_settings,
                 "gtk-application-prefer-dark-theme",
                 &current_prefer_dark,
                 "gtk-interface-color-scheme",
                 &color_scheme,
                 nullptr);
    const bool interface_is_dark = color_scheme == GTK_INTERFACE_COLOR_SCHEME_DARK;
    if (current_prefer_dark == prefer_dark && interface_is_dark == prefer_dark) {
      return;
    }
  }
#endif

  // Named themes still use this setting to select their dark variant.
  g_object_set(gtk_settings, "gtk-application-prefer-dark-theme", prefer_dark, nullptr);
}

#if GTK_CHECK_VERSION(4, 20, 0)
// HACK: Reapply GNOME's preference after GTK updates its system color scheme.
// This works around GTK discarding theme resources while reloading color-scheme CSS.
static void
on_gtk_color_scheme_changed(GtkSettings *, GParamSpec *, gpointer user_data)
{
  on_color_scheme_changed(G_SETTINGS(user_data), nullptr, nullptr);
}
#endif

void
setup_color_scheme(GtkApplication *app)
{
  const char *theme = g_getenv("GTK_THEME");
  if (theme && *theme) {
    return;
  }

  const char *desktop = g_getenv("XDG_CURRENT_DESKTOP");
  gchar **desktops = g_strsplit(desktop ? desktop : "", ":", -1);
  bool is_gnome = false;
  for (gchar **name = desktops; *name; ++name) {
    if (g_strcmp0(*name, "GNOME") == 0) {
      is_gnome = true;
      break;
    }
  }
  g_strfreev(desktops);
  if (!is_gnome) {
    return;
  }

  GSettingsSchemaSource *source = g_settings_schema_source_get_default();
  GSettingsSchema *schema =
      source ? g_settings_schema_source_lookup(source, "org.gnome.desktop.interface", TRUE) : nullptr;
  if (!schema) {
    return;
  }

  if (!g_settings_schema_has_key(schema, "color-scheme")) {
    g_settings_schema_unref(schema);
    return;
  }

  GSettings *settings = g_settings_new_full(schema, nullptr, nullptr);
  g_settings_schema_unref(schema);
  g_signal_connect(settings, "changed::color-scheme", G_CALLBACK(on_color_scheme_changed), nullptr);
#if GTK_CHECK_VERSION(4, 20, 0)
  // GTK 4.24 forwards changes to the dark-theme setting to the color-scheme setting.
  // IMPORTANT: Reapplying the dark-theme setting in response would create a notification loop.
  // Check the runtime GTK version because it may be newer than the build headers.
  if (gtk_check_version(4, 24, 0) != nullptr) {
    g_signal_connect_object(gtk_settings_get_default(),
                            "notify::gtk-interface-color-scheme",
                            G_CALLBACK(on_gtk_color_scheme_changed),
                            settings,
                            G_CONNECT_DEFAULT);
  }
#endif
  on_color_scheme_changed(settings, nullptr, nullptr);
  // Keep the settings object alive until the application is freed so preference changes remain observable.
  g_object_set_data_full(G_OBJECT(app), "dnfui-color-scheme-settings", settings, g_object_unref);
}
