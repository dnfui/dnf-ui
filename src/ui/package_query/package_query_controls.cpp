// -----------------------------------------------------------------------------
// package_query_controls.cpp
// Package query request state and shared UI completion helpers
// -----------------------------------------------------------------------------
#include "ui/package_query/package_query_controller.hpp"
#include "ui/package_query/package_query_controller_internal.hpp"
#include "ui/window/window_action_availability.hpp"
#include "ui/transaction/pending_transaction_apply.hpp"
#include "ui/transaction/pending_transaction_view.hpp"

#include "i18n.hpp"
#include "ui/details/package_details_state.hpp"
#include "ui/package_table/package_table_view.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/common/widgets_internal.hpp"
#include "upgrade/daemon_upgrade_state.hpp"

#include <vector>

// Keep the search term visible even when the status message changes.
static void
set_search_results_label(GtkLabel *label, const std::string &term)
{
  if (!label) {
    return;
  }

  std::string text;
  if (!term.empty()) {
    text = dnfui_i18n_format(_("Search results for '%s'"), term.c_str());
  }

  gtk_label_set_text(label, text.c_str());
  gtk_widget_set_tooltip_text(GTK_WIDGET(label), term.empty() ? nullptr : term.c_str());
  gtk_widget_set_visible(GTK_WIDGET(label), !text.empty());
}

void
package_query_set_displayed_query_kind(MainWindowUiState *widgets, DisplayedPackageQueryKind kind)
{
  if (!widgets) {
    return;
  }

  widgets->query_state.displayed_query = DisplayedPackageQueryState();
  widgets->query_state.displayed_query.kind = kind;
  set_search_results_label(widgets->query.search_results_label, {});
}

void
package_query_clear_results(MainWindowUiState *widgets)
{
  widgets->query_state.reload_selected_nevra.clear();
  widgets->results.selected_nevra.clear();
  set_search_results_label(widgets->query.search_results_label, {});
  const auto empty_state = widgets->query_state.displayed_query.kind == DisplayedPackageQueryKind::LIST_PENDING
      ? PackageTableEmptyState::NO_PENDING
      : PackageTableEmptyState::READY;
  package_table_fill_package_view(
      &widgets->table, std::vector<PackageRow> {}, widgets->results.selected_nevra, empty_state);
  if (empty_state == PackageTableEmptyState::NO_PENDING) {
    package_details_cancel_active_load(widgets->details_requests);
  }
  package_details_reset_details_view(widgets->details_requests, widgets->results.details);
}

static bool
package_query_displayed_view_is_upgradeable(const MainWindowUiState *widgets)
{
  return widgets && widgets->query_state.displayed_query.kind == DisplayedPackageQueryKind::LIST_UPGRADEABLE;
}

bool
package_query_clear_displayed_upgradeable_table(MainWindowUiState *widgets)
{
  if (!package_query_displayed_view_is_upgradeable(widgets)) {
    return false;
  }

  package_query_clear_results(widgets);
  return true;
}

// Save the options that produced these results, not the current checkbox values.
// The user may have changed the options while the search was running.
void
package_query_set_displayed_search_query(MainWindowUiState *widgets,
                                         const std::string &term,
                                         bool search_in_description,
                                         bool exact_match,
                                         bool latest_only,
                                         DnfBackendSearchMode mode)
{
  if (!widgets) {
    return;
  }

  widgets->query_state.displayed_query = DisplayedPackageQueryState();
  widgets->query_state.displayed_query.kind = DisplayedPackageQueryKind::SEARCH;
  widgets->query_state.displayed_query.search_term = term;
  widgets->query_state.displayed_query.search_in_description = search_in_description;
  widgets->query_state.displayed_query.exact_match = exact_match;
  widgets->query_state.displayed_query.latest_only = latest_only;
  widgets->query_state.displayed_query.mode = mode;
  set_search_results_label(widgets->query.search_results_label, term);
}

void
package_query_set_displayed_list_packages_query(MainWindowUiState *widgets, bool latest_only)
{
  if (!widgets) {
    return;
  }

  package_query_set_displayed_query_kind(widgets, DisplayedPackageQueryKind::LIST_PACKAGES);
  widgets->query_state.displayed_query.latest_only = latest_only;
}

// Preserve the details pane if the previous selection was restored during a reload.
// Otherwise reset it so details from the previous result are not left on screen.
void
package_query_finish_results_refresh(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  PackageTableRow selected;
  if (widgets->query_state.reload_selected_nevra.empty() ||
      !package_table_get_selected_package(&widgets->table, selected)) {
    package_details_reset_details_view(widgets->details_requests, widgets->results.details);
  }

  widgets->query_state.reload_selected_nevra.clear();
}

void
package_query_clear_duration_label(MainWindowUiState *widgets)
{
  if (!widgets || !widgets->window_state.query_duration_label) {
    return;
  }

  ui_helpers_clear_duration_label(widgets->window_state.query_duration_label);
}

void
package_query_show_duration_label(MainWindowUiState *widgets, const char *title, gint64 started_at_us)
{
  if (!widgets || !widgets->window_state.query_duration_label || started_at_us <= 0) {
    return;
  }

  ui_helpers_show_duration_label(widgets->window_state.query_duration_label, title, _("Query"), started_at_us);
}

bool
package_query_has_active_package_list_request(const MainWindowUiState *widgets)
{
  return widgets && widgets->query_state.active_request.cancellable;
}

void
package_query_refresh_upgrade_indicator(MainWindowUiState *widgets)
{
  if (!widgets || !widgets->query.list_upgradeable_button) {
    return;
  }

  // Do not replace Stop while List Upgradable is the active request.
  if (widgets->query_state.active_request.cancellable &&
      widgets->query_state.active_request.kind == PackageListRequestKind::LIST_UPGRADEABLE) {
    return;
  }

  std::string label = _("List Upgradable");
  const DaemonUpgradeSummary summary = DaemonUpgradeState::instance().summary();
  if (summary.status == DaemonUpgradeSnapshotStatus::REFRESHING) {
    label = _("Checking Upgrades...");
  } else if (summary.status == DaemonUpgradeSnapshotStatus::READY && summary.target_count > 0) {
    label = dnfui_i18n_format_count(summary.target_count, "List Upgradable (%zu)", "List Upgradable (%zu)");
  }

  ui_helpers_set_icon_button_with_fallback(widgets->query.list_upgradeable_button,
                                           "software-update-available-symbolic",
                                           "view-list-symbolic",
                                           label.c_str());
}

static const char *
package_list_cancelled_status(PackageListRequestKind kind)
{
  switch (kind) {
  case PackageListRequestKind::SEARCH:
    return _("Search cancelled.");
  case PackageListRequestKind::LIST_INSTALLED:
    return _("Listing installed packages cancelled.");
  case PackageListRequestKind::LIST_UNNEEDED:
    return _("Listing unneeded packages cancelled.");
  case PackageListRequestKind::LIST_PACKAGES:
    return _("Listing packages cancelled.");
  case PackageListRequestKind::LIST_UPGRADEABLE:
    return _("Listing upgradable packages cancelled.");
  case PackageListRequestKind::LIST_PENDING:
    return _("Pending package listing cancelled.");
  case PackageListRequestKind::NONE:
  default:
    return _("Operation cancelled.");
  }
}

static const char *
package_list_stopping_status(PackageListRequestKind kind)
{
  switch (kind) {
  case PackageListRequestKind::SEARCH:
    return _("Stopping search...");
  case PackageListRequestKind::LIST_INSTALLED:
    return _("Stopping installed package listing...");
  case PackageListRequestKind::LIST_UNNEEDED:
    return _("Stopping unneeded package listing...");
  case PackageListRequestKind::LIST_PACKAGES:
    return _("Stopping package listing...");
  case PackageListRequestKind::LIST_UPGRADEABLE:
    return _("Stopping upgradable package listing...");
  case PackageListRequestKind::LIST_PENDING:
    return _("Stopping pending package listing...");
  case PackageListRequestKind::NONE:
  default:
    return _("Stopping operation...");
  }
}

static void
restore_package_list_button_labels(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  ui_helpers_set_icon_button(widgets->query.search_button, "edit-find-symbolic", _("Search"));
  ui_helpers_set_icon_button_with_fallback(
      widgets->query.list_button, "drive-harddisk-system-symbolic", "view-list-symbolic", _("List Installed"));
  ui_helpers_set_icon_button_with_fallback(
      widgets->query.list_packages_button, "package-x-generic-symbolic", "view-list-symbolic", _("List Packages"));
  pending_transaction_update_pending_indicator(widgets);
  package_query_refresh_upgrade_indicator(widgets);
}

void
package_query_begin_package_list_request(MainWindowUiState *widgets,
                                         GCancellable *c,
                                         uint64_t request_id,
                                         PackageListRequestKind kind)
{
  if (!widgets || !c) {
    return;
  }

  if (widgets->query_state.active_request.cancellable) {
    g_object_unref(widgets->query_state.active_request.cancellable);
  }

  widgets->query_state.cancel_clear_base_release();
  widgets->query_state.active_request.cancellable = G_CANCELLABLE(g_object_ref(c));
  widgets->query_state.active_request.id = request_id;
  widgets->query_state.active_request.kind = kind;
  GtkButton *stop_button = window_package_list_stop_button(widgets, kind);

  package_query_clear_duration_label(widgets);

  restore_package_list_button_labels(widgets);
  ui_helpers_set_icon_button_with_fallback(
      stop_button, "process-stop-symbolic", "media-playback-stop-symbolic", _("Stop"));
  window_update_action_availability(widgets);
}

void
package_query_end_package_list_request(MainWindowUiState *widgets, uint64_t request_id, PackageListRequestKind kind)
{
  if (!widgets || !widgets->query_state.active_request.matches(request_id, kind)) {
    return;
  }

  bool request_cancelled = widgets->query_state.active_request.cancellable &&
      g_cancellable_is_cancelled(widgets->query_state.active_request.cancellable);

  if (widgets->query_state.active_request.cancellable) {
    g_object_unref(widgets->query_state.active_request.cancellable);
  }
  widgets->query_state.active_request = {};
  restore_package_list_button_labels(widgets);
  window_update_action_availability(widgets);

  // Keep a failed rebuild error visible when an older cancelled query finishes.
  if (request_cancelled &&
      widgets->transaction_state.failed_apply_refresh_state != FailedApplyRefreshState::WAITING_AFTER_FAILURE) {
    ui_helpers_set_status(widgets->query.status_label, package_list_cancelled_status(kind), "gray");
  }

  pending_transaction_on_package_query_finished(widgets);
  package_query_maybe_start_upgrade_indicator_refresh(widgets);
  package_query_maybe_release_base_after_clear(widgets);
}

void
package_query_maybe_release_base_after_clear(MainWindowUiState *widgets)
{
  if (!widgets || widgets->window_state.destroyed) {
    return;
  }

  if (GCancellable *cancellable = widgets->query_state.take_clear_base_release_request()) {
    // Trim free heap memory even if the worker has already released the Base.
    // GTK may have allocated and freed memory while building or clearing the table.
    package_query_drop_cached_base_async(cancellable, true);
  }
}

void
package_query_cancel_active_package_list_request(MainWindowUiState *widgets)
{
  if (!widgets || !widgets->query_state.active_request.cancellable) {
    return;
  }

  PackageListRequestKind kind = widgets->query_state.active_request.kind;
  GCancellable *c = widgets->query_state.active_request.cancellable;
  if (!g_cancellable_is_cancelled(c)) {
    g_cancellable_cancel(c);
  }

  ui_helpers_set_status(widgets->query.status_label, package_list_stopping_status(kind), "gray");
}
