// -----------------------------------------------------------------------------
// src/ui/window/window_action_availability.cpp
// Apply the current operation and selection state to main window controls.
// -----------------------------------------------------------------------------
#include "ui/window/window_action_availability.hpp"

#include "ui/common/widgets.hpp"

// -----------------------------------------------------------------------------
// Return the button that currently works as Stop.
// -----------------------------------------------------------------------------
GtkButton *
window_package_list_stop_button(MainWindowUiState *widgets, PackageListRequestKind kind)
{
  if (!widgets) {
    return nullptr;
  }

  switch (kind) {
  case PackageListRequestKind::LIST_INSTALLED:
  case PackageListRequestKind::LIST_UNNEEDED:
    return widgets->query.list_button;
  case PackageListRequestKind::LIST_PACKAGES:
    return widgets->query.list_packages_button;
  case PackageListRequestKind::LIST_UPGRADEABLE:
    return widgets->query.list_upgradeable_button;
  case PackageListRequestKind::LIST_PENDING:
    return widgets->query.list_pending_button;
  case PackageListRequestKind::SEARCH:
    return widgets->query.search_button;
  case PackageListRequestKind::NONE:
  default:
    return nullptr;
  }
}

// -----------------------------------------------------------------------------
// Apply all operation restrictions together so one task cannot undo another's.
// -----------------------------------------------------------------------------
void
window_apply_action_availability(MainWindowUiState *widgets, bool repository_busy, bool repository_stopping)
{
  if (!widgets || widgets->window_state.destroyed) {
    return;
  }

  const auto &request = widgets->query_state.active_request;
  const auto &transaction = widgets->transaction_state;
  const auto &query = widgets->query;
  const auto &buttons = widgets->transaction_widgets;

  const bool query_busy = request.cancellable != nullptr;
  const bool recovering = transaction.failed_apply_refresh_state != FailedApplyRefreshState::IDLE;
  const bool apply_busy = transaction.apply_in_progress || recovering;
  const bool backend_blocked = repository_busy || apply_busy;
  const bool query_idle = !query_busy && !backend_blocked;
  const bool pending_query_busy = query_busy && request.kind == PackageListRequestKind::LIST_PENDING;
  const bool transaction_available =
      !backend_blocked && !transaction.preview_request_in_progress && !pending_query_busy;
  const bool showing_pending = widgets->query_state.displayed_query.kind == DisplayedPackageQueryKind::LIST_PENDING;
  const bool has_pending = !transaction.actions.empty();

  GtkButton *stop = query_busy && !backend_blocked ? window_package_list_stop_button(widgets, request.kind) : nullptr;
  gtk_widget_set_sensitive(GTK_WIDGET(query.entry), query_idle);
  gtk_widget_set_sensitive(GTK_WIDGET(query.mode_dropdown), query_idle);
  gtk_widget_set_sensitive(GTK_WIDGET(query.options_button), query_idle);
  gtk_widget_set_sensitive(GTK_WIDGET(query.latest_checkbox), query_idle);
  gtk_widget_set_sensitive(GTK_WIDGET(query.history_list), query_idle);
  gtk_widget_set_sensitive(GTK_WIDGET(query.search_button), query_idle || stop == query.search_button);
  gtk_widget_set_sensitive(GTK_WIDGET(query.list_button), query_idle || stop == query.list_button);
  gtk_widget_set_sensitive(GTK_WIDGET(query.list_packages_button), query_idle || stop == query.list_packages_button);
  gtk_widget_set_sensitive(GTK_WIDGET(query.list_upgradeable_button),
                           query_idle || stop == query.list_upgradeable_button);
  gtk_widget_set_sensitive(GTK_WIDGET(query.list_pending_button),
                           (query_idle && transaction_available) || stop == query.list_pending_button);
  const bool refresh_available =
      repository_busy ? !repository_stopping && !apply_busy : query_idle && transaction_available;
  gtk_widget_set_sensitive(GTK_WIDGET(query.refresh_button), refresh_available);
  gtk_widget_set_sensitive(GTK_WIDGET(widgets->table.list_scroller), !backend_blocked && !pending_query_busy);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.install_button),
                           transaction_available && transaction.selection_can_install);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.remove_button),
                           transaction_available && transaction.selection_can_remove);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.reinstall_button),
                           transaction_available && transaction.selection_can_reinstall);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.upgrade_all_button), transaction_available);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.mark_listed_upgrades_button),
                           transaction_available && !query_busy && !showing_pending);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.apply_button), transaction_available && has_pending);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.clear_pending_button), transaction_available && has_pending);

  window_update_main_window_sensitivity(widgets);
}

// -----------------------------------------------------------------------------
// Keep the main window locked during confirmation and package or repository Apply.
// -----------------------------------------------------------------------------
void
window_update_main_window_sensitivity(MainWindowUiState *widgets)
{
  if (!widgets || widgets->window_state.destroyed || !widgets->query.entry) {
    return;
  }

  const auto &transaction = widgets->transaction_state;
  GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(widgets->query.entry));
  if (root && GTK_IS_WINDOW(root)) {
    gtk_widget_set_sensitive(GTK_WIDGET(root),
                             !transaction.confirmation_dialog_open && !transaction.apply_in_progress &&
                                 !widgets->window_state.repository_apply_in_progress);
  }
}

// -----------------------------------------------------------------------------
// Update the repository Apply lock without overriding other window restrictions.
// -----------------------------------------------------------------------------
void
window_set_repository_apply_in_progress(MainWindowUiState *widgets, bool applying)
{
  if (!widgets) {
    return;
  }

  widgets->window_state.repository_apply_in_progress = applying;
  window_update_main_window_sensitivity(widgets);
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
