// -----------------------------------------------------------------------------
// pending_transaction_apply.cpp
// Pending transaction preview and apply helpers
//
// Keeps service preview, service apply, and post-transaction refresh code separate from package action button handlers.
// -----------------------------------------------------------------------------
#include "ui/transaction/pending_transaction_apply.hpp"
#include "ui/window/window_action_availability.hpp"
#include "ui/transaction/failed_apply_refresh_state.hpp"

#include "dnf_backend/base_manager.hpp"
#include "debug_trace.hpp"
#include "dnf_backend/dnf_backend.hpp"
#include "i18n.hpp"
#include "transaction/transaction_preview.hpp"
#include "ui/details/package_details_state.hpp"
#include "ui/window/package_selection_controller.hpp"
#include "ui/package_table/package_table_view.hpp"
#include "ui/history/transaction_history_view.hpp"
#include "ui/package_query/package_query_controller.hpp"
#include "ui/package_query/package_query_controller_internal.hpp"
#include "ui/transaction/pending_transaction_controller.hpp"
#include "ui/transaction/pending_transaction_request.hpp"
#include "ui/transaction/pending_transaction_view.hpp"
#include "ui/refresh/repository_refresh_controller.hpp"
#include "ui/transaction/transaction_progress.hpp"
#include "ui/transaction/transaction_dialogs.hpp"
#include "dnf5daemon_client/transaction_service_client.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/common/widgets_internal.hpp"
#include "upgrade/daemon_upgrade_state.hpp"

#include <memory>
#include <utility>
#include <vector>

struct ApplyTaskData {
  MainWindowUiState *widgets = nullptr;
  std::string transaction_path;
  TransactionProgressWindow *progress_window;
  bool transaction_started = false;
  bool offline = false;
};

struct PreviewTaskData {
  MainWindowUiState *widgets = nullptr;
  TransactionRequest request;
  TransactionPreview preview;
  std::string transaction_path;
};

#ifdef DNFUI_DEBUG_TRACE
static long long
elapsed_ms_since(gint64 started_at_us)
{
  return static_cast<long long>((g_get_monotonic_time() - started_at_us) / 1000);
}
#endif

static void
apply_task_data_free(gpointer p)
{
  ApplyTaskData *d = static_cast<ApplyTaskData *>(p);
  if (!d) {
    return;
  }

  if (!d->transaction_path.empty()) {
    transaction_service_client_release_request_async(d->transaction_path);
  }

  // Queued progress updates hold their own references until the GTK callbacks have finished.
  transaction_progress_release(d->progress_window);
  delete d;
}

static void
preview_task_data_free(gpointer p)
{
  PreviewTaskData *d = static_cast<PreviewTaskData *>(p);
  // Release the session here if the preview failed or was discarded before reaching the confirmation dialog.
  if (d && !d->transaction_path.empty()) {
    transaction_service_client_release_request_async(d->transaction_path);
  }
  delete d;
}

void
pending_transaction_invalidate_service_preview(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  if (!widgets->transaction_state.preview_transaction_path.empty()) {
    // Release the session asynchronously so GTK does not wait for D-Bus.
    transaction_service_client_release_request_async(widgets->transaction_state.preview_transaction_path);
  }

  widgets->transaction_state.preview_transaction_path.clear();
  widgets->transaction_state.preview_upgrade_all = false;
  widgets->transaction_state.preview_requires_offline = false;
}

static void
pending_transaction_cancel_service_preview(MainWindowUiState *widgets)
{
  pending_transaction_invalidate_service_preview(widgets);
  if (widgets) {
    ui_helpers_set_status(widgets->query.status_label, _("Ready."), "gray");
  }
}

// IMPORTANT: A live Apply can change installed packages even when the daemon reports failure.
static void
mark_package_state_uncertain_after_apply(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  DaemonUpgradeState::instance().mark_stale();
  package_query_refresh_upgrade_indicator(widgets);
  package_query_clear_search_cache();
  package_query_clear_displayed_upgradeable_table(widgets);
}

// Do not leave potentially outdated package rows visible when the rebuild fails.
static void
clear_package_view_after_apply_refresh_failure(MainWindowUiState *widgets, const char *status_message)
{
  if (!widgets) {
    return;
  }

  package_query_clear_search_cache();
  package_query_clear_duration_label(widgets);
  package_query_clear_results(widgets);
  ui_helpers_set_status(widgets->query.status_label, status_message, "red");
}

static void
finish_failed_apply_refresh(MainWindowUiState *widgets)
{
  widgets_spinner_release(widgets->query);
  window_update_action_availability(widgets);
}

static void
start_failed_apply_reload(MainWindowUiState *widgets)
{
  package_query_reload_current_view(widgets);
  // Reloading an empty view may not start a query, so recovery cannot always wait for a completion callback.
  FailedApplyRefreshAction action = failed_apply_refresh_after_reload_start(
      widgets->transaction_state.failed_apply_refresh_state, package_query_has_active_package_list_request(widgets));
  if (action == FailedApplyRefreshAction::FINISH) {
    finish_failed_apply_refresh(widgets);
  } else {
    window_update_action_availability(widgets);
  }
}

void
pending_transaction_on_package_query_finished(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  FailedApplyRefreshAction action =
      failed_apply_refresh_after_query(widgets->transaction_state.failed_apply_refresh_state);
  switch (action) {
  case FailedApplyRefreshAction::RELOAD:
    start_failed_apply_reload(widgets);
    break;
  case FailedApplyRefreshAction::FINISH:
    finish_failed_apply_refresh(widgets);
    break;
  default:
    break;
  }
}

const char *
pending_transaction_preview_busy_message()
{
  return _("Wait for the current transaction preview to finish.");
}

static const char *
empty_preview_status_message(const TransactionRequest &request)
{
  if (request.upgrade_all) {
    return _("All packages are already up to date.");
  }

  return _("No transaction changes were returned.");
}

bool
pending_transaction_preview_is_busy(MainWindowUiState *widgets)
{
  return widgets && widgets->transaction_state.preview_request_in_progress;
}

const char *
pending_transaction_apply_busy_message()
{
  return _("Wait for the current transaction to finish.");
}

bool
pending_transaction_apply_is_busy(MainWindowUiState *widgets)
{
  return widgets &&
      (widgets->transaction_state.apply_in_progress ||
       widgets->transaction_state.failed_apply_refresh_state != FailedApplyRefreshState::IDLE);
}

bool
pending_transaction_report_busy(MainWindowUiState *widgets)
{
  if (pending_transaction_preview_is_busy(widgets)) {
    ui_helpers_set_status(widgets->query.status_label, pending_transaction_preview_busy_message(), "blue");
    return true;
  }

  if (pending_transaction_apply_is_busy(widgets)) {
    ui_helpers_set_status(widgets->query.status_label, pending_transaction_apply_busy_message(), "blue");
    return true;
  }

  if (repository_refresh_is_running()) {
    ui_helpers_set_status(widgets->query.status_label, _("Wait for repository refresh to finish."), "blue");
    return true;
  }

  // Keep the pending identities unchanged while their metadata is loading.
  if (widgets->query_state.active_request.kind == PackageListRequestKind::LIST_PENDING) {
    ui_helpers_set_status(widgets->query.status_label, _("Wait for the current package query to finish."), "blue");
    return true;
  }

  return false;
}

static void
set_preview_request_busy_state(MainWindowUiState *widgets, bool busy)
{
  if (!widgets) {
    return;
  }

  widgets->transaction_state.preview_request_in_progress = busy;
  pending_transaction_update_footer(widgets);
  window_update_action_availability(widgets);
}

static void
set_prepared_updates_indicator_visible(MainWindowUiState *widgets, bool visible)
{
  if (!widgets) {
    return;
  }

  // A confirmed change must take precedence over any older status check still running.
  ++widgets->window_state.prepared_updates_revision;
  if (widgets->window_state.prepared_updates_banner) {
    gtk_widget_set_visible(widgets->window_state.prepared_updates_banner, visible);
  }
}

void
pending_transaction_refresh_prepared_updates_indicator(MainWindowUiState *widgets)
{
  if (!widgets || !widgets->query.entry || widgets->window_state.destroyed) {
    return;
  }

  GCancellable *c = widgets_make_task_cancellable_for(GTK_WIDGET(widgets->query.entry));
  GTask *task = widgets_task_new_for_main_window_ui_state(
      widgets, c, +[](GObject *, GAsyncResult *result, gpointer user_data) {
        GTask *task = G_TASK(result);
        auto *widgets = static_cast<MainWindowUiState *>(user_data);
        if (widgets_task_should_skip_completion(task, widgets)) {
          return;
        }

        const auto *revision = static_cast<const uint64_t *>(g_task_get_task_data(task));
        if (*revision != widgets->window_state.prepared_updates_revision) {
          return;
        }

        GError *error = nullptr;
        const gssize prepared = g_task_propagate_int(task, &error);
        if (error) {
          DNFUI_TRACE("Prepared-update status check failed: %s", error->message);
          g_clear_error(&error);
          return;
        }

        set_prepared_updates_indicator_visible(widgets, prepared != 0);
      });
  auto *revision = new uint64_t(++widgets->window_state.prepared_updates_revision);
  g_task_set_task_data(task, revision, +[](gpointer data) { delete static_cast<uint64_t *>(data); });

  g_task_run_in_thread(
      task, +[](GTask *task, gpointer, gpointer, GCancellable *cancellable) {
        bool prepared = false;
        std::string error;
        if (!transaction_service_client_has_prepared_offline_updates(prepared, error, cancellable)) {
          g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", error.c_str());
          return;
        }
        g_task_return_int(task, prepared ? 1 : 0);
      });
  g_object_unref(task);
  g_object_unref(c);
}

// Discarding an offline transaction leaves installed packages and the user's current marks unchanged.
static void
discard_prepared_updates_async(MainWindowUiState *widgets)
{
  if (pending_transaction_preview_is_busy(widgets) || pending_transaction_apply_is_busy(widgets)) {
    return;
  }

  if (repository_refresh_is_running()) {
    ui_helpers_set_status(widgets->query.status_label, _("Wait for repository refresh to finish."), "blue");
    return;
  }

  // Use the Apply restrictions while the daemon removes the stored offline transaction.
  pending_transaction_invalidate_service_preview(widgets);
  widgets->transaction_state.apply_in_progress = true;
  window_update_action_availability(widgets);
  widgets_spinner_acquire(widgets->query);
  ui_helpers_set_status(widgets->query.status_label, _("Discarding prepared updates..."), "blue");

  GCancellable *c = widgets_make_task_cancellable_for(GTK_WIDGET(widgets->query.entry));
  GTask *task = widgets_task_new_for_main_window_ui_state(
      widgets, c, +[](GObject *, GAsyncResult *result, gpointer user_data) {
        GTask *task = G_TASK(result);
        auto *widgets = static_cast<MainWindowUiState *>(user_data);
        if (widgets_task_should_skip_completion(task, widgets)) {
          return;
        }

        GError *error = nullptr;
        bool success = g_task_propagate_boolean(task, &error);
        widgets->transaction_state.apply_in_progress = false;
        pending_transaction_refresh_pending_view(widgets);
        window_update_action_availability(widgets);
        widgets_spinner_release(widgets->query);
        if (success) {
          set_prepared_updates_indicator_visible(widgets, false);
          ui_helpers_set_status(widgets->query.status_label, _("Prepared updates discarded."), "green");
        } else {
          ui_helpers_set_status(widgets->query.status_label, _("Could not discard the prepared updates."), "red");
          transaction_dialogs_show_error_dialog(
              widgets,
              _("Could Not Discard Prepared Updates"),
              _("DNF UI could not remove the stored offline transaction. Use 'dnf5 offline status' to inspect it and "
                "'dnf5 offline clean' for manual recovery."),
              error ? error->message : _("Could not discard the prepared updates."));
        }
        g_clear_error(&error);
      });
  g_task_run_in_thread(
      task, +[](GTask *task, gpointer, gpointer, GCancellable *cancellable) {
        std::string error;
        if (transaction_service_client_discard_offline_transaction(error, cancellable)) {
          g_task_return_boolean(task, TRUE);
        } else {
          g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", error.c_str());
        }
      });
  g_object_unref(task);
  g_object_unref(c);
}

void
pending_transaction_discard_prepared_updates(MainWindowUiState *widgets)
{
  if (!widgets || !widgets->query.entry || widgets->window_state.destroyed) {
    return;
  }
  if (pending_transaction_preview_is_busy(widgets) || pending_transaction_apply_is_busy(widgets)) {
    ui_helpers_set_status(widgets->query.status_label, _("Wait for the current transaction to finish."), "blue");
    return;
  }
  if (repository_refresh_is_running()) {
    ui_helpers_set_status(widgets->query.status_label, _("Wait for repository refresh to finish."), "blue");
    return;
  }
  transaction_dialogs_confirm_discard(widgets, discard_prepared_updates_async);
}

static void
rebuild_after_tx_finished(GObject *, GAsyncResult *res, gpointer user_data)
{
  GTask *task = G_TASK(res);
#ifdef DNFUI_DEBUG_TRACE
  auto *rebuild_started_at_us = static_cast<gint64 *>(g_task_get_task_data(task));
#endif
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (widgets_task_should_skip_completion(task, widgets)) {
    return;
  }

  GError *error = nullptr;
  const bool refreshed = g_task_propagate_boolean(task, &error);

  if (!refreshed) {
#ifdef DNFUI_DEBUG_TRACE
    if (rebuild_started_at_us) {
      DNFUI_TRACE("Post-apply Base rebuild failed elapsed_ms=%lld", elapsed_ms_since(*rebuild_started_at_us));
    }
#endif
    const char *message = error ? error->message : _("Repository refresh failed after transaction.");
    clear_package_view_after_apply_refresh_failure(widgets, message);
    FailedApplyRefreshAction action =
        failed_apply_refresh_after_rebuild(widgets->transaction_state.failed_apply_refresh_state,
                                           false,
                                           package_query_has_active_package_list_request(widgets));
    if (action == FailedApplyRefreshAction::FINISH) {
      finish_failed_apply_refresh(widgets);
    }
    g_clear_error(&error);
    package_query_maybe_start_upgrade_indicator_refresh(widgets);
    return;
  }

#ifdef DNFUI_DEBUG_TRACE
  if (rebuild_started_at_us) {
    DNFUI_TRACE("Post-apply Base rebuild done elapsed_ms=%lld", elapsed_ms_since(*rebuild_started_at_us));
  }
#endif

  // A search may have populated the cache while the Base was being rebuilt.
  package_query_clear_search_cache();

  // After failed Apply, let an older cancelled query finish before reloading the rebuilt package list.
  if (widgets->transaction_state.failed_apply_refresh_state != FailedApplyRefreshState::IDLE) {
    FailedApplyRefreshAction action =
        failed_apply_refresh_after_rebuild(widgets->transaction_state.failed_apply_refresh_state,
                                           true,
                                           package_query_has_active_package_list_request(widgets));
    if (action == FailedApplyRefreshAction::RELOAD) {
      start_failed_apply_reload(widgets);
    }
  } else {
    package_query_reload_current_view(widgets);
  }
  package_query_start_upgrade_indicator_refresh(widgets);
}

static void
rebuild_after_tx_async(MainWindowUiState *widgets)
{
  // Do not serve cached search results from before the transaction while the rebuild is running.
  package_query_clear_search_cache();

  GCancellable *c = widgets_make_task_cancellable_for(GTK_WIDGET(widgets->query.entry));
  GTask *task = widgets_task_new_for_main_window_ui_state(widgets, c, rebuild_after_tx_finished);
#ifdef DNFUI_DEBUG_TRACE
  auto *rebuild_started_at_us = new gint64(g_get_monotonic_time());
  g_task_set_task_data(task, rebuild_started_at_us, [](gpointer p) { delete static_cast<gint64 *>(p); });
#endif
  g_task_run_in_thread(task, repository_refresh_on_rebuild_task);
  g_object_unref(task);
  g_object_unref(c);
}

static void
clear_pending_actions_after_apply(MainWindowUiState *widgets)
{
  pending_transaction_invalidate_service_preview(widgets);
  widgets->transaction_state.actions.clear();
  pending_transaction_refresh_pending_view(widgets);

#ifdef DNFUI_DEBUG_TRACE
  const gint64 started_at_us = g_get_monotonic_time();
#endif
  package_table_refresh_statuses(&widgets->table);
#ifdef DNFUI_DEBUG_TRACE
  DNFUI_TRACE("Post-apply package table status refresh done elapsed_ms=%lld", elapsed_ms_since(started_at_us));
#endif
  package_selection_refresh_actions(widgets);
}

static void
on_apply_task_finished(GObject *, GAsyncResult *res, gpointer user_data)
{
  GTask *task = G_TASK(res);
  ApplyTaskData *td = static_cast<ApplyTaskData *>(g_task_get_task_data(task));
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (widgets_task_should_skip_completion(task, widgets)) {
    return;
  }

  GError *error = nullptr;
  gboolean success = g_task_propagate_boolean(task, &error);

  widgets_spinner_release(widgets->query);
  widgets->transaction_state.apply_in_progress = false;
  transaction_history_set_transaction_busy(false);

  // Offline preparation has not changed installed packages, so there is no package data to rebuild yet.
  if (success && td && td->offline) {
    transaction_progress_finish(
        td->progress_window,
        true,
        _("No packages have been changed yet. Restart when you are ready to install the prepared changes. "
          "To change the selection, use Package > Discard Prepared Updates."));
    clear_pending_actions_after_apply(widgets);
    set_prepared_updates_indicator_visible(widgets, true);
    ui_helpers_set_status(widgets->query.status_label, _("Updates prepared. Restart to install them."), "blue");
    return;
  }

  if (success) {
    transaction_progress_finish(td ? td->progress_window : nullptr, true, "");
    mark_package_state_uncertain_after_apply(widgets);
    clear_pending_actions_after_apply(widgets);

    ui_helpers_set_status(widgets->query.status_label, _("Transaction successful."), "green");

    rebuild_after_tx_async(widgets);
  } else {
    std::string details = error ? error->message : _("Transaction failed.");
    if (td && td->offline) {
      details += "\n";
      details += _("Preparation did not complete normally. The daemon may have stored all or part of the transaction. "
                   "Use Package > Discard Prepared Updates before retrying. If that fails, use "
                   "'dnf5 offline status' and 'dnf5 offline clean' for manual recovery.");
      transaction_progress_finish(td->progress_window, false, details);
      // NOTE: Offline preparation does not run an RPM transaction, so preserve marks and installed package state.
      pending_transaction_invalidate_service_preview(widgets);
      pending_transaction_refresh_pending_view(widgets);
      window_update_action_availability(widgets);
      ui_helpers_set_status(
          widgets->query.status_label, _("Preparation failed. See the transaction window for details."), "red");
      g_clear_error(&error);
      return;
    }
    DNFUI_TRACE("Transaction apply failed transaction_started=%d", td && td->transaction_started ? 1 : 0);
    details += "\n";
    details += _("Installed packages may have changed. Pending actions were cleared. "
                 "Review the installed packages before trying again.");
    transaction_progress_finish(td ? td->progress_window : nullptr, false, details);
    mark_package_state_uncertain_after_apply(widgets);
    pending_transaction_invalidate_service_preview(widgets);
    // IMPORTANT: A missing transaction-started signal does not prove that RPM left the system unchanged.
    widgets->transaction_state.failed_apply_refresh_state = FailedApplyRefreshState::REBUILDING;
    // Keep the spinner visible throughout recovery, including any subsequent package query.
    widgets_spinner_acquire(widgets->query);
    package_query_cancel_active_package_list_request(widgets);
    widgets->transaction_state.actions.clear();
    pending_transaction_refresh_pending_view(widgets);
    if (widgets->query_state.displayed_query.kind != DisplayedPackageQueryKind::LIST_PENDING) {
      package_query_clear_results(widgets);
    }
    window_update_action_availability(widgets);
    ui_helpers_set_status(
        widgets->query.status_label, _("Transaction failed. See the transaction window for details."), "red");
    g_clear_error(&error);

    rebuild_after_tx_async(widgets);
  }
}

static void
on_apply_task(GTask *t, gpointer, gpointer task_data, GCancellable *cancellable)
{
  ApplyTaskData *td = static_cast<ApplyTaskData *>(task_data);
  std::string err;
  // The daemon client calls these progress handlers from the worker. They queue GTK updates on the main thread.
  bool ok = transaction_service_client_apply_started_request(
      td->transaction_path,
      [td](const std::string &message) { transaction_progress_append(td->progress_window, message); },
      [td](const TransactionApplyProgress &progress) { transaction_progress_update(td->progress_window, progress); },
      [td, cancellable](const TransactionKeyImportRequest &request) {
        return transaction_dialogs_confirm_key_import(td->widgets, request, cancellable);
      },
      err,
      td->transaction_started,
      cancellable,
      td->offline);
  if (ok) {
    g_task_return_boolean(t, TRUE);
  } else {
    g_task_return_error(t, g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, err.c_str()));
  }
}

static void
start_apply_transaction(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  if (widgets->transaction_state.preview_transaction_path.empty()) {
    ui_helpers_set_status(widgets->query.status_label, _("No prepared transaction request is available."), "red");
    return;
  }

  package_details_cancel_active_load(widgets->details_requests);
  transaction_history_set_transaction_busy(true);

  widgets->transaction_state.apply_in_progress = true;
  window_update_action_availability(widgets);

  ApplyTaskData *td = new ApplyTaskData;
  td->widgets = widgets;
  td->offline = widgets->transaction_state.preview_requires_offline;
  // IMPORTANT: Transfer ownership of the session to the Apply task so invalidating a preview cannot release it during
  // Apply.
  td->transaction_path = std::move(widgets->transaction_state.preview_transaction_path);
  widgets->transaction_state.preview_transaction_path.clear();
  size_t pending_count = widgets->transaction_state.preview_upgrade_all ? 0 : widgets->transaction_state.actions.size();
  td->progress_window = transaction_progress_create_window(widgets, pending_count, td->offline);
  // The worker still needs the progress state if the GTK window is destroyed before Apply finishes.
  transaction_progress_retain(td->progress_window);

  transaction_progress_append(td->progress_window, _("Queued transaction request."));
  const char *status_message = widgets->transaction_state.preview_upgrade_all
      ? _("Applying package upgrades. See transaction window for details.")
      : _("Applying pending changes. See transaction window for details.");
  if (td->offline) {
    status_message = _("Preparing changes for reboot. See transaction window for details.");
  }
  ui_helpers_set_status(widgets->query.status_label, status_message, "blue");
  widgets_spinner_acquire(widgets->query);

  GCancellable *c = widgets_make_task_cancellable_for(GTK_WIDGET(widgets->query.entry));
  GTask *task = widgets_task_new_for_main_window_ui_state(widgets, c, on_apply_task_finished);

  g_task_set_task_data(task, td, apply_task_data_free);

  g_task_run_in_thread(task, on_apply_task);

  g_object_unref(task);
  g_object_unref(c);
}

static void
on_preview_task_finished(GObject *, GAsyncResult *res, gpointer user_data)
{
  GTask *task = G_TASK(res);
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  PreviewTaskData *td = static_cast<PreviewTaskData *>(g_task_get_task_data(task));

  if (widgets_task_should_skip_completion(task, widgets)) {
    return;
  }

  widgets_spinner_release(widgets->query);
  set_preview_request_busy_state(widgets, false);
  package_query_maybe_start_upgrade_indicator_refresh(widgets);

  GError *error = nullptr;
  gboolean success = g_task_propagate_boolean(task, &error);
  if (!success || !td) {
    const char *status_message = error && error->message ? error->message : _("Unable to prepare transaction preview.");
    DNFUI_TRACE("Transaction preview request failed error=%s", status_message);
    // Another process may have prepared an offline transaction while DNF UI was open.
    pending_transaction_refresh_prepared_updates_indicator(widgets);
    ui_helpers_set_status(widgets->query.status_label, status_message, "red");
    transaction_dialogs_show_error_dialog(widgets,
                                          _("Transaction Preview Failed"),
                                          _("The transaction could not be prepared. Review the details below."),
                                          status_message);
    g_clear_error(&error);
    return;
  }

  // Preview success means the daemon had no prepared offline transaction when checked.
  // Clear an old banner if another tool has discarded the transaction.
  set_prepared_updates_indicator_visible(widgets, false);

  if (td->preview.empty()) {
    DNFUI_TRACE("Transaction preview request empty upgrade_all=%d install=%zu upgrade=%zu downgrade=%zu remove=%zu "
                "reinstall=%zu path=%s",
                td->request.upgrade_all ? 1 : 0,
                td->request.install.size(),
                td->request.upgrade.size(),
                td->request.downgrade.size(),
                td->request.remove.size(),
                td->request.reinstall.size(),
                td->transaction_path.c_str());
    if (!td->transaction_path.empty()) {
      transaction_service_client_release_request_async(td->transaction_path);
      td->transaction_path.clear();
    }
    widgets->transaction_state.preview_transaction_path.clear();
    const char *status_message = empty_preview_status_message(td->request);
    const char *status_color = "green";
    if (!td->preview.resolve_warnings.empty()) {
      status_message = _("No package changes were prepared. The resolver reported a warning.");
      status_color = "yellow";
      transaction_dialogs_show_error_dialog(
          widgets,
          _("Transaction Preview Warning"),
          _("No packages were changed. The package resolver reported the following warning:"),
          td->preview.resolve_warnings,
          "dialog-warning-symbolic");
    }
    ui_helpers_set_status(widgets->query.status_label, status_message, status_color);
    return;
  }

  // IMPORTANT: Keep the resolved daemon session for confirmation instead of preparing a different transaction on Apply.
  widgets->transaction_state.preview_transaction_path = std::move(td->transaction_path);
  td->transaction_path.clear();
  widgets->transaction_state.preview_upgrade_all = td->request.upgrade_all;
  widgets->transaction_state.preview_requires_offline = td->preview.requires_offline;
  DNFUI_TRACE("Transaction preview request ready upgrade_all=%d path=%s",
              td->request.upgrade_all ? 1 : 0,
              widgets->transaction_state.preview_transaction_path.c_str());
  ui_helpers_set_status(widgets->query.status_label, _("Ready."), "gray");
  transaction_dialogs_show_summary_dialog(
      widgets, td->preview, start_apply_transaction, pending_transaction_cancel_service_preview);
}

static void
on_preview_task(GTask *task, gpointer, gpointer task_data, GCancellable *cancellable)
{
  PreviewTaskData *td = static_cast<PreviewTaskData *>(task_data);
  std::string error;
  bool ok = false;
  if (td && td->request.upgrade_all) {
    DNFUI_TRACE("Transaction preview worker start upgrade_all=1");
    ok = transaction_service_client_preview_upgrade_all_request(
        td->preview,
        td->transaction_path,
        error,
        [td, cancellable](const TransactionKeyImportRequest &request) {
          return transaction_dialogs_confirm_key_import(td->widgets, request, cancellable);
        },
        cancellable);
  } else if (td) {
    DNFUI_TRACE("Transaction preview worker start upgrade_all=0 install=%zu upgrade=%zu downgrade=%zu remove=%zu "
                "reinstall=%zu",
                td->request.install.size(),
                td->request.upgrade.size(),
                td->request.downgrade.size(),
                td->request.remove.size(),
                td->request.reinstall.size());
    if (!pending_transaction_validate_request(td->request, error)) {
      ok = false;
    } else {
      ok = transaction_service_client_preview_request(
          td->request,
          td->preview,
          td->transaction_path,
          error,
          [td, cancellable](const TransactionKeyImportRequest &request) {
            return transaction_dialogs_confirm_key_import(td->widgets, request, cancellable);
          },
          cancellable);
    }
  }

  if (!ok) {
    DNFUI_TRACE("Transaction preview worker failed error=%s", error.c_str());
    g_task_return_new_error(task,
                            G_IO_ERROR,
                            G_IO_ERROR_FAILED,
                            "%s",
                            error.empty() ? _("Unable to prepare transaction preview.") : error.c_str());
    return;
  }

  td->preview.identify_additional_removals(td->request.remove);
  DNFUI_TRACE("Transaction preview worker done path=%s empty=%d",
              td ? td->transaction_path.c_str() : "",
              td && td->preview.empty() ? 1 : 0);
  g_task_return_boolean(task, TRUE);
}

static void
start_preview_request(MainWindowUiState *widgets, TransactionRequest request)
{
  package_details_cancel_active_load(widgets->details_requests);
  pending_transaction_invalidate_service_preview(widgets);
  DNFUI_TRACE("Transaction preview request start upgrade_all=%d install=%zu upgrade=%zu downgrade=%zu remove=%zu "
              "reinstall=%zu",
              request.upgrade_all ? 1 : 0,
              request.install.size(),
              request.upgrade.size(),
              request.downgrade.size(),
              request.remove.size(),
              request.reinstall.size());
  ui_helpers_set_status(widgets->query.status_label, _("Preparing transaction preview..."), "blue");
  widgets_spinner_acquire(widgets->query);
  set_preview_request_busy_state(widgets, true);

  PreviewTaskData *td = new PreviewTaskData();
  td->widgets = widgets;
  td->request = std::move(request);

  GCancellable *c = widgets_make_task_cancellable_for(GTK_WIDGET(widgets->query.entry));
  GTask *task = widgets_task_new_for_main_window_ui_state(widgets, c, on_preview_task_finished);

  g_task_set_task_data(task, td, preview_task_data_free);
  g_task_run_in_thread(task, on_preview_task);

  g_object_unref(task);
  g_object_unref(c);
}

void
pending_transaction_on_upgrade_all_button_clicked(GtkButton *, gpointer user_data)
{
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (pending_transaction_report_busy(widgets)) {
    return;
  }

  if (!widgets->transaction_state.actions.empty()) {
    ui_helpers_set_status(
        widgets->query.status_label, _("Clear pending package actions before upgrading all packages."), "yellow");
    return;
  }

  TransactionRequest request;
  request.upgrade_all = true;
  std::string error;
  if (!request.validate(error)) {
    ui_helpers_set_status(widgets->query.status_label, error.c_str(), "red");
    return;
  }

  start_preview_request(widgets, std::move(request));
}

void
pending_transaction_on_apply_button_clicked(GtkButton *, gpointer user_data)
{
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (pending_transaction_report_busy(widgets)) {
    return;
  }

  if (widgets->transaction_state.actions.empty()) {
    ui_helpers_set_status(widgets->query.status_label, _("No pending changes."), "gray");
    return;
  }

  TransactionRequest request;
  std::string error;
  if (!pending_transaction_build_request(widgets->transaction_state.actions, request, error)) {
    ui_helpers_set_status(widgets->query.status_label, error.c_str(), "red");
    return;
  }

  start_preview_request(widgets, std::move(request));
}
