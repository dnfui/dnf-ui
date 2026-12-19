// SPDX-License-Identifier: MIT
// Apply the current operation and selection state to main window controls.
#include "ui/window/window_action_availability.hpp"

#include "ui/common/widgets.hpp"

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

// IMPORTANT: Recalculate availability from all current operations so one task finishing cannot undo another's
// restrictions.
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
  // Keep backend-dependent controls disabled until recovery from a failed Apply has finished.
  const bool recovering = transaction.failed_apply_refresh_state != FailedApplyRefreshState::IDLE;
  const bool apply_busy = transaction.apply_in_progress || recovering;
  const bool backend_blocked = repository_busy || apply_busy;
  const bool query_idle = !query_busy && !backend_blocked;
  // Pending is built from a copy of the marked package identities. Do not allow marks to change while it loads.
  const bool pending_query_busy = query_busy && request.kind == PackageListRequestKind::LIST_PENDING;
  const bool transaction_available =
      !backend_blocked && !transaction.preview_request_in_progress && !pending_query_busy;
  const bool showing_pending = widgets->query_state.displayed_query.kind == DisplayedPackageQueryKind::LIST_PENDING;
  const bool has_pending = !transaction.actions.empty();

  // Leave the button acting as Stop enabled unless another operation has blocked the backend.
  GtkButton *stop = query_busy && !backend_blocked ? window_package_list_stop_button(widgets, request.kind) : nullptr;
  gtk_widget_set_sensitive(GTK_WIDGET(query.entry), query_idle);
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
  // Refresh acts as Stop during a repository refresh, until cancellation has been requested.
  const bool refresh_available =
      repository_busy ? !repository_stopping && !apply_busy : query_idle && transaction_available;
  gtk_widget_set_sensitive(GTK_WIDGET(query.refresh_button), refresh_available);
  gtk_widget_set_sensitive(GTK_WIDGET(widgets->table.list_scroller), !backend_blocked && !pending_query_busy);
  const bool has_primary_mark = transaction.primary_mark_action != PrimaryMarkAction::NONE;
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.primary_mark_button), transaction_available && has_primary_mark);
  gtk_widget_set_visible(GTK_WIDGET(buttons.primary_mark_button), has_primary_mark);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.remove_button),
                           transaction_available && transaction.selection_can_remove);
  gtk_widget_set_visible(GTK_WIDGET(buttons.remove_button),
                         transaction.primary_mark_action != PrimaryMarkAction::REMOVE);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.reinstall_button),
                           transaction_available && transaction.selection_can_reinstall);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.upgrade_all_button), transaction_available);
  // Bulk marking must not use the old package list while another list is loading.
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.mark_listed_upgrades_button),
                           transaction_available && !query_busy && !showing_pending);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.apply_button), transaction_available && has_pending);
  gtk_widget_set_sensitive(GTK_WIDGET(buttons.clear_pending_button), transaction_available && has_pending);

  window_update_main_window_sensitivity(widgets);
}

// Keep the window locked independently of individual controls, including when a package query finishes during Apply.
void
window_update_main_window_sensitivity(MainWindowUiState *widgets)
{
  if (!widgets || widgets->window_state.destroyed || !widgets->query.entry) {
    return;
  }

  const auto &transaction = widgets->transaction_state;
  GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(widgets->query.entry));
  if (!root || !GTK_IS_WINDOW(root)) {
    return;
  }

  GtkWidget *window = GTK_WIDGET(root);
  const bool locked = transaction.confirmation_dialog_open || transaction.apply_in_progress ||
      widgets->window_state.repository_apply_in_progress;
  gtk_widget_set_sensitive(window, !locked);
  if (locked || transaction.preview_request_in_progress) {
    gtk_widget_add_css_class(window, "operation-lock");
  } else {
    gtk_widget_remove_css_class(window, "operation-lock");
  }
}

void
window_set_repository_apply_in_progress(MainWindowUiState *widgets, bool applying)
{
  if (!widgets) {
    return;
  }

  widgets->window_state.repository_apply_in_progress = applying;
  window_update_main_window_sensitivity(widgets);
}
