// -----------------------------------------------------------------------------
// src/ui/window/main_menu.cpp
// Main window menu bar
// Keeps secondary application actions in the top menu instead of crowding the main package workflow toolbar.
// -----------------------------------------------------------------------------
#include "ui/window/main_menu.hpp"
#include "ui/window/dnf_command_reference.hpp"

#include "i18n.hpp"
#include "ui/history/transaction_history_view.hpp"
#include "ui/diagnostics/resource_monitor.hpp"
#include "ui/package_query/package_query_controller.hpp"
#include "ui/package_table/package_table_columns.hpp"
#include "ui/package_table/package_table_export.hpp"
#include "ui/package_table/package_table_view.hpp"
#include "ui/window/package_selection_controller.hpp"
#include "ui/repository/repository_view.hpp"
#include "ui/transaction/pending_transaction_controller.hpp"
#include "ui/transaction/pending_transaction_apply.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"

#include <string>
#include <set>

// Remember the user's choice separately from actual visibility, which also depends on window width.
enum class HistoryPanelMode {
  AUTOMATIC,
  HIDDEN,
  SHOWN_WHILE_NARROW,
};

struct MainMenuActionData {
  MainWindowUiState *widgets = nullptr;
  GtkWidget *window = nullptr;
  GtkWidget *history_panel = nullptr;
  GtkWidget *info_panel = nullptr;
  HistoryPanelMode history_panel_mode = HistoryPanelMode::HIDDEN;
};

static std::string
column_action_name_for_id(const char *column_id)
{
  std::string action_name = "column-";
  if (column_id) {
    action_name += column_id;
  }
  return action_name;
}

static std::string
column_id_for_action_name(const char *action_name)
{
  constexpr const char *prefix = "column-";
  if (!action_name) {
    return {};
  }

  std::string name = action_name;
  if (name.rfind(prefix, 0) != 0) {
    return {};
  }

  return name.substr(std::string(prefix).size());
}

static void
sync_column_action_states(GSimpleActionGroup *actions)
{
  if (!actions) {
    return;
  }

  const std::set<std::string> visible_columns = package_table_load_visible_column_ids();
  for (const auto &column : package_table_column_definitions()) {
    std::string action_name = column_action_name_for_id(column.id);
    GAction *action = g_action_map_lookup_action(G_ACTION_MAP(actions), action_name.c_str());
    if (action && G_IS_SIMPLE_ACTION(action)) {
      g_simple_action_set_state(G_SIMPLE_ACTION(action), g_variant_new_boolean(visible_columns.count(column.id) > 0));
    }
  }
}

static void
on_menu_clear_list(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->widgets) {
    return;
  }

  if (pending_transaction_apply_is_busy(data->widgets)) {
    ui_helpers_set_status(data->widgets->query.status_label, pending_transaction_apply_busy_message(), "blue");
    return;
  }

  package_query_on_clear_button_clicked(nullptr, data->widgets);
}

// The empty-state widget is not a package table and cannot be filtered.
static void
update_filter_action(GtkScrolledWindow *scroller, GParamSpec *, GSimpleAction *action)
{
  GtkWidget *view = gtk_scrolled_window_get_child(scroller);
  g_simple_action_set_enabled(action, GTK_IS_COLUMN_VIEW(view) && gtk_widget_get_sensitive(GTK_WIDGET(scroller)));
}

static void
on_menu_filter_results(GSimpleAction *, GVariant *, gpointer user_data)
{
  auto *data = static_cast<MainMenuActionData *>(user_data);
  const auto &table = data->widgets->table;
  gtk_search_bar_set_search_mode(table.quick_filter_bar, TRUE);
  gtk_widget_grab_focus(GTK_WIDGET(table.quick_filter_entry));
}

static void
on_menu_export_package_list(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->widgets || !data->window) {
    return;
  }

  package_table_export_visible_rows_to_csv(data->widgets, GTK_WINDOW(data->window));
}

static void
on_menu_apply_transactions(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->widgets) {
    return;
  }

  pending_transaction_on_apply_button_clicked(nullptr, data->widgets);
}

static void
on_menu_list_unneeded(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->widgets) {
    return;
  }

  if (pending_transaction_apply_is_busy(data->widgets)) {
    ui_helpers_set_status(data->widgets->query.status_label, pending_transaction_apply_busy_message(), "blue");
    return;
  }

  package_query_list_unneeded(data->widgets);
}

static void
on_menu_clear_cache(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->widgets) {
    return;
  }

  package_query_clear_search_cache();
  ui_helpers_set_status(data->widgets->query.status_label, _("Search cache cleared."), "gray");
}

static void
on_menu_clear_search_history(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->widgets) {
    return;
  }

  package_query_clear_search_history(data->widgets);
  ui_helpers_set_status(data->widgets->query.status_label, _("Search history cleared."), "gray");
}

static void
on_menu_quit(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->window) {
    return;
  }

  // Use the normal close request so quitting from the menu also checks for unapplied changes and active Apply.
  gtk_window_close(GTK_WINDOW(data->window));
}

// Transaction history, resource monitoring and the command reference are read-only tools.
static void
on_menu_transaction_history(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->window) {
    return;
  }

  transaction_history_show_window(GTK_WINDOW(data->window));
}

static void
on_menu_resource_monitor(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->window) {
    return;
  }

  resource_monitor_show_window(GTK_WINDOW(data->window));
}

static void
on_menu_repositories(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->widgets || !data->window) {
    return;
  }

  repository_view_show_window(GTK_WINDOW(data->window), data->widgets->shared_from_this());
}

static void
on_menu_discard_prepared_updates(GSimpleAction *, GVariant *, gpointer user_data)
{
  auto *data = static_cast<MainMenuActionData *>(user_data);
  if (data) {
    pending_transaction_discard_prepared_updates(data->widgets);
  }
}

static void
on_menu_dnf5_command_reference(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (data && data->window) {
    dnf_command_reference_show(GTK_WINDOW(data->window));
  }
}

static void
on_menu_about(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->window) {
    return;
  }

  const char *authors[] = {
    "ErikMN",
    nullptr,
  };

  std::string issue_link = std::string(_("Report issues")) + " https://github.com/dnfui/dnf-ui/issues";
  const char *support_links[] = {
    issue_link.c_str(),
    nullptr,
  };

  GtkWidget *dialog = gtk_about_dialog_new();
  g_object_set(dialog,
               "program-name",
               _("DNF UI"),
               "version",
               DNFUI_VERSION,
               "comments",
               _("Graphical package manager frontend for DNF5."),
               "website",
               "https://github.com/dnfui/dnf-ui",
               "website-label",
               _("GitHub repository"),
               "authors",
               authors,
               "logo-icon-name",
               "io.github.dnfui.dnfui",
               "license-type",
               GTK_LICENSE_MIT_X11,
               nullptr);
  gtk_about_dialog_add_credit_section(GTK_ABOUT_DIALOG(dialog), _("Support"), support_links);
  gtk_window_set_modal(GTK_WINDOW(dialog), TRUE);
  gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(data->window));
  gtk_window_set_destroy_with_parent(GTK_WINDOW(dialog), TRUE);
  gtk_window_present(GTK_WINDOW(dialog));
}

// Hide the panel in narrow windows unless the user has explicitly opened it. Respect an explicit hide at any width.
static void
update_history_panel_visibility(GtkWidget *window, int width)
{
  constexpr int MIN_HISTORY_WINDOW_WIDTH = 1000;

  auto *data = static_cast<MainMenuActionData *>(g_object_get_data(G_OBJECT(window), "dnfui-menu-action-data"));
  auto *actions = G_ACTION_MAP(g_object_get_data(G_OBJECT(window), "dnfui-menu-action-group"));
  if (!data || !data->history_panel || !actions) {
    return;
  }

  GAction *action = g_action_map_lookup_action(actions, "show-history");
  if (!action) {
    return;
  }

  bool narrow = width > 0 && width < MIN_HISTORY_WINDOW_WIDTH;
  // Once the window is wide again, allow automatic hiding on the next resize.
  if (!narrow && data->history_panel_mode == HistoryPanelMode::SHOWN_WHILE_NARROW) {
    data->history_panel_mode = HistoryPanelMode::AUTOMATIC;
  }
  bool visible = data->history_panel_mode == HistoryPanelMode::SHOWN_WHILE_NARROW ||
      (data->history_panel_mode == HistoryPanelMode::AUTOMATIC && !narrow);
  gtk_widget_set_visible(data->history_panel, visible);
  g_simple_action_set_state(G_SIMPLE_ACTION(action), g_variant_new_boolean(visible));
}

// Use the surface size rather than the configured window size so maximization and restoration are handled too.
static void
on_history_window_realize(GtkWidget *window, gpointer)
{
  GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window));
  g_signal_connect_object(surface,
                          "layout",
                          G_CALLBACK(+[](GdkSurface *, int width, int, GtkWidget *window) {
                            update_history_panel_visibility(window, width);
                          }),
                          window,
                          G_CONNECT_DEFAULT);
}

static void
on_menu_show_history_changed(GSimpleAction *, GVariant *value, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->history_panel || !value) {
    return;
  }

  data->history_panel_mode =
      g_variant_get_boolean(value) ? HistoryPanelMode::SHOWN_WHILE_NARROW : HistoryPanelMode::HIDDEN;
  int width = 0;
  GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(data->window));
  if (surface) {
    width = gdk_surface_get_width(surface);
  } else {
    gtk_window_get_default_size(GTK_WINDOW(data->window), &width, nullptr);
  }
  update_history_panel_visibility(data->window, width);
}

static void
on_menu_show_info_changed(GSimpleAction *action, GVariant *value, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->info_panel || !value) {
    return;
  }

  gboolean visible = g_variant_get_boolean(value);
  gtk_widget_set_visible(data->info_panel, visible);
  g_simple_action_set_state(action, value);
}

static void
on_menu_column_visibility_changed(GSimpleAction *action, GVariant *value, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->widgets || !action || !value) {
    return;
  }

  std::string column_id = column_id_for_action_name(g_action_get_name(G_ACTION(action)));
  if (column_id.empty()) {
    return;
  }

  gboolean visible = g_variant_get_boolean(value);
  switch (package_table_set_column_visible(&data->widgets->table, column_id.c_str(), visible)) {
  case PackageTableColumnChangeResult::SAVED:
    // Update the checkmark only after saving succeeds. Refresh the details badge if Status visibility changed.
    package_selection_refresh_actions(data->widgets);
    g_simple_action_set_state(action, value);
    break;
  case PackageTableColumnChangeResult::LAST_VISIBLE_COLUMN:
    ui_helpers_set_status(
        data->widgets->query.status_label, _("At least one package table column must remain visible."), "blue");
    break;
  case PackageTableColumnChangeResult::SAVE_FAILED:
    ui_helpers_set_status(data->widgets->query.status_label, _("Could not save package table columns."), "red");
    break;
  case PackageTableColumnChangeResult::UNKNOWN_COLUMN:
    break;
  }
}

static void
on_menu_restore_default_columns(GSimpleAction *, GVariant *, gpointer user_data)
{
  MainMenuActionData *data = static_cast<MainMenuActionData *>(user_data);
  if (!data || !data->widgets || !data->window) {
    return;
  }

  if (!package_table_reset_columns_to_default(&data->widgets->table)) {
    ui_helpers_set_status(data->widgets->query.status_label, _("Could not save package table columns."), "red");
    return;
  }
  GSimpleActionGroup *actions =
      static_cast<GSimpleActionGroup *>(g_object_get_data(G_OBJECT(data->window), "dnfui-menu-action-group"));
  // The details badge and both column menus must reflect the restored settings.
  package_selection_refresh_actions(data->widgets);
  sync_column_action_states(actions);
  ui_helpers_set_status(data->widgets->query.status_label, _("Package table columns restored to defaults."), "gray");
}

// Both column menus use the same stateful actions so their checkmarks stay in sync.
static GMenu *
create_columns_menu()
{
  GMenu *columns_menu = g_menu_new();
  for (const auto &column : package_table_column_definitions()) {
    std::string detailed_action = "win.";
    detailed_action += column_action_name_for_id(column.id);
    g_menu_append(columns_menu, _(column.title), detailed_action.c_str());
  }
  g_menu_append(columns_menu, _("Restore Default Columns"), "win.restore-default-columns");
  return columns_menu;
}

GtkWidget *
main_menu_create()
{
  GMenu *menu_bar = g_menu_new();

  GMenu *file_menu = g_menu_new();
  g_menu_append(file_menu, _("Export Package List..."), "win.export-package-list");
  g_menu_append(file_menu, _("Quit"), "win.quit");
  g_menu_append_submenu(menu_bar, _("File"), G_MENU_MODEL(file_menu));
  g_object_unref(file_menu);

  GMenu *view_menu = g_menu_new();
  g_menu_append(view_menu, _("Filter Results"), "win.filter-results");
  g_menu_append(view_menu, _("History Panel"), "win.show-history");
  g_menu_append(view_menu, _("Package Info Panel"), "win.show-info");
  g_menu_append(view_menu, _("Repositories..."), "win.repositories");
  g_menu_append(view_menu, _("Resource Monitor..."), "win.resource-monitor");
  GMenu *columns_menu = create_columns_menu();
  g_menu_append_submenu(view_menu, _("Columns"), G_MENU_MODEL(columns_menu));
  g_object_unref(columns_menu);
  g_menu_append_submenu(menu_bar, _("View"), G_MENU_MODEL(view_menu));
  g_object_unref(view_menu);

  GMenu *package_menu = g_menu_new();
  g_menu_append(package_menu, _("List Unneeded"), "win.list-unneeded");
  g_menu_append(package_menu, _("Clear List"), "win.clear-list");
  g_menu_append(package_menu, _("Clear Search History"), "win.clear-search-history");
  g_menu_append(package_menu, _("Clear Search Cache"), "win.clear-cache");
  g_menu_append(package_menu, _("Transaction History..."), "win.transaction-history");
  g_menu_append(package_menu, _("Discard Prepared Updates..."), "win.discard-prepared-updates");
  g_menu_append_submenu(menu_bar, _("Package"), G_MENU_MODEL(package_menu));
  g_object_unref(package_menu);

  GMenu *help_menu = g_menu_new();
  g_menu_append(help_menu, _("DNF5 Command Reference..."), "win.dnf5-command-reference");
  g_menu_append(help_menu, _("About DNF UI"), "win.about");
  g_menu_append_submenu(menu_bar, _("Help"), G_MENU_MODEL(help_menu));
  g_object_unref(help_menu);

  GtkWidget *menu = gtk_popover_menu_bar_new_from_model(G_MENU_MODEL(menu_bar));
  g_object_unref(menu_bar);

  return menu;
}

void
main_menu_connect_actions(const MainMenuWidgets &menu_widgets, MainWindowUiState *widgets)
{
  MainMenuActionData *data = new MainMenuActionData();
  data->widgets = widgets;
  data->window = menu_widgets.window;
  data->history_panel = menu_widgets.history_panel;
  data->info_panel = menu_widgets.info_panel;
  // The window owns the callback data, which borrows widget and controller pointers.
  g_object_set_data_full(
      G_OBJECT(menu_widgets.window), "dnfui-menu-action-data", data, +[](gpointer p) {
        delete static_cast<MainMenuActionData *>(p);
      });

  static const GActionEntry entries[] = {
    { "quit", on_menu_quit, nullptr, nullptr, nullptr, {} },
    { "clear-list", on_menu_clear_list, nullptr, nullptr, nullptr, {} },
    { "clear-cache", on_menu_clear_cache, nullptr, nullptr, nullptr, {} },
    { "filter-results", on_menu_filter_results, nullptr, nullptr, nullptr, {} },
    { "show-history", nullptr, nullptr, "false", on_menu_show_history_changed, {} },
    { "show-info", nullptr, nullptr, "true", on_menu_show_info_changed, {} },
    { "about", on_menu_about, nullptr, nullptr, nullptr, {} },
    { "restore-default-columns", on_menu_restore_default_columns, nullptr, nullptr, nullptr, {} },
    { "export-package-list", on_menu_export_package_list, nullptr, nullptr, nullptr, {} },
    { "transaction-history", on_menu_transaction_history, nullptr, nullptr, nullptr, {} },
    { "apply-transactions", on_menu_apply_transactions, nullptr, nullptr, nullptr, {} },
    { "repositories", on_menu_repositories, nullptr, nullptr, nullptr, {} },
    { "discard-prepared-updates", on_menu_discard_prepared_updates, nullptr, nullptr, nullptr, {} },
    { "list-unneeded", on_menu_list_unneeded, nullptr, nullptr, nullptr, {} },
    { "clear-search-history", on_menu_clear_search_history, nullptr, nullptr, nullptr, {} },
    { "resource-monitor", on_menu_resource_monitor, nullptr, nullptr, nullptr, {} },
    { "dnf5-command-reference", on_menu_dnf5_command_reference, nullptr, nullptr, nullptr, {} },
  };

  GSimpleActionGroup *actions = g_simple_action_group_new();
  g_action_map_add_action_entries(G_ACTION_MAP(actions), entries, G_N_ELEMENTS(entries), data);
  auto *filter_action = G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(actions), "filter-results"));
  GtkScrolledWindow *scroller = widgets->table.list_scroller;
  // Recheck filter availability when the table is replaced or its input is disabled.
  g_signal_connect_object(
      scroller, "notify::child", G_CALLBACK(update_filter_action), filter_action, G_CONNECT_DEFAULT);
  g_signal_connect_object(
      scroller, "notify::sensitive", G_CALLBACK(update_filter_action), filter_action, G_CONNECT_DEFAULT);
  update_filter_action(scroller, nullptr, filter_action);

  const std::set<std::string> visible_columns = package_table_load_visible_column_ids();
  for (const auto &column : package_table_column_definitions()) {
    std::string action_name = column_action_name_for_id(column.id);
    GSimpleAction *action = g_simple_action_new_stateful(
        action_name.c_str(), nullptr, g_variant_new_boolean(visible_columns.count(column.id) > 0));
    g_signal_connect(action, "change-state", G_CALLBACK(on_menu_column_visibility_changed), data);
    g_action_map_add_action(G_ACTION_MAP(actions), G_ACTION(action));
    g_object_unref(action);
  }
  gtk_widget_insert_action_group(menu_widgets.window, "win", G_ACTION_GROUP(actions));
  g_object_set_data_full(G_OBJECT(menu_widgets.window), "dnfui-menu-action-group", actions, g_object_unref);

  if (menu_widgets.columns_button) {
    GMenu *columns_menu = create_columns_menu();
    gtk_menu_button_set_menu_model(menu_widgets.columns_button, G_MENU_MODEL(columns_menu));
    g_object_unref(columns_menu);
  }

  // Before realization, the configured size is the only width available.
  int width = 0;
  gtk_window_get_default_size(GTK_WINDOW(menu_widgets.window), &width, nullptr);
  update_history_panel_visibility(menu_widgets.window, width);
  g_signal_connect(menu_widgets.window, "realize", G_CALLBACK(on_history_window_realize), nullptr);
}
