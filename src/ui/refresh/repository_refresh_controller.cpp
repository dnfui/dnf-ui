// -----------------------------------------------------------------------------
// src/ui/refresh/repository_refresh_controller.cpp
// Repository refresh controller
//
// Keeps manual repository refresh and post-transaction repository rebuild work
// separate from shared widget task helpers.
// -----------------------------------------------------------------------------
#include "ui/refresh/repository_refresh_controller.hpp"
#include "ui/window/window_action_availability.hpp"

#include "dnf_backend/base_manager.hpp"
#include "debug_trace.hpp"
#include "i18n.hpp"
#include "logging.hpp"
#include "ui/details/package_details_controller.hpp"
#include "ui/package_query/package_query_controller.hpp"
#include "ui/package_query/package_query_controller_internal.hpp"
#include "ui/package_table/package_table_view.hpp"
#include "ui/transaction/pending_transaction_apply.hpp"
#include "dnf5daemon_client/transaction_service_client.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/common/widgets_internal.hpp"
#include "upgrade/daemon_upgrade_state.hpp"

namespace {

struct RepositoryRefreshOperation {
  // True from task start until completion, accessed only on the GTK thread.
  bool running = false;
  // Cancels dnf5daemon refresh and BaseManager rebuild work.
  GCancellable *operation_cancellable = nullptr;
};

RepositoryRefreshOperation repository_refresh;

struct RepositoryRefreshTaskData {
  GCancellable *operation_cancellable = nullptr;
  GtkLabel *progress_label = nullptr;
  gint64 started_at_us = 0;
};

struct RepositoryRefreshPhaseLabelUpdate {
  GtkLabel *label = nullptr;
  std::string message;
};

}

bool
repository_refresh_is_running()
{
  return repository_refresh.running;
}

bool
repository_refresh_is_stopping()
{
  return g_cancellable_is_cancelled(repository_refresh.operation_cancellable);
}

void
repository_refresh_cancel_active()
{
  if (repository_refresh.operation_cancellable) {
    g_cancellable_cancel(repository_refresh.operation_cancellable);
  }
}

static void
repository_refresh_task_data_free(gpointer p)
{
  RepositoryRefreshTaskData *data = static_cast<RepositoryRefreshTaskData *>(p);
  if (!data) {
    return;
  }

  if (data->operation_cancellable) {
    g_object_unref(data->operation_cancellable);
  }
  if (data->progress_label) {
    g_object_unref(data->progress_label);
  }
  delete data;
}

// Runs on the GTK thread to display a phase reported by the worker.
static gboolean
repository_refresh_phase_label_update_on_main(gpointer user_data)
{
  RepositoryRefreshPhaseLabelUpdate *update = static_cast<RepositoryRefreshPhaseLabelUpdate *>(user_data);
  if (update && update->label && !update->message.empty()) {
    gtk_label_set_text(update->label, update->message.c_str());
    gtk_widget_set_visible(GTK_WIDGET(update->label), TRUE);
  }

  if (update && update->label) {
    g_object_unref(update->label);
  }
  delete update;
  return G_SOURCE_REMOVE;
}

// Queue GTK updates from the worker and keep the label alive until each update is delivered.
static void
queue_repository_refresh_phase_label(GtkLabel *label, const std::string &message)
{
  if (!label || message.empty()) {
    return;
  }

  RepositoryRefreshPhaseLabelUpdate *update = new RepositoryRefreshPhaseLabelUpdate;
  update->label = GTK_LABEL(g_object_ref(label));
  update->message = message;
  g_main_context_invoke(nullptr, repository_refresh_phase_label_update_on_main, update);
}

static void
repository_refresh_finish_operation(MainWindowUiState *widgets)
{
  if (widgets) {
    widgets_spinner_release(widgets->query);
  }

  if (repository_refresh.operation_cancellable) {
    g_object_unref(repository_refresh.operation_cancellable);
    repository_refresh.operation_cancellable = nullptr;
  }
  repository_refresh.running = false;
}

static void
repository_refresh_set_button_idle(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  ui_helpers_set_icon_button(widgets->query.refresh_button, "view-refresh-symbolic", _("Refresh Repositories"));
}

static void
repository_refresh_set_button_stop(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  ui_helpers_set_icon_button_with_fallback(
      widgets->query.refresh_button, "process-stop-symbolic", "media-playback-stop-symbolic", _("Stop"));
}

void
repository_refresh_on_rebuild_task(GTask *task, gpointer, gpointer, GCancellable *)
{
  try {
    dnfui_log(DnfuiLogLevel::MESSAGE, "Reloading package data after the transaction.");
    BaseManager::instance().rebuild();
    dnfui_log(DnfuiLogLevel::MESSAGE, "Package data reloaded after the transaction.");
    g_task_return_boolean(task, TRUE);
  } catch (const std::exception &e) {
    dnfui_log(DnfuiLogLevel::ERROR, std::string("Post-transaction package data reload failed: ") + e.what());
    // IMPORTANT: The old Base may no longer match the installed packages after the transaction.
    BaseManager::instance().drop_cached_base();
    g_task_return_error(task, g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, e.what()));
  }
}

// Manual refresh runs on a worker thread and refreshes the daemon before rebuilding the local Base.
static void
repository_refresh_on_force_rebuild_task(GTask *task, gpointer, gpointer task_data, GCancellable *cancellable)
{
  auto *refresh_data = static_cast<RepositoryRefreshTaskData *>(task_data);
  GCancellable *operation_cancellable = refresh_data ? refresh_data->operation_cancellable : nullptr;

  try {
    DNFUI_TRACE("Repository refresh worker start");
    queue_repository_refresh_phase_label(refresh_data ? refresh_data->progress_label : nullptr,
                                         _("Refreshing dnf5daemon metadata..."));
    std::string daemon_error;
    if (!transaction_service_client_refresh_repositories(daemon_error, operation_cancellable)) {
      if (operation_cancellable && g_cancellable_is_cancelled(operation_cancellable)) {
        throw BaseOperationCancelled(daemon_error.empty() ? _("Repository refresh was cancelled.") : daemon_error);
      }
      if (cancellable && g_cancellable_is_cancelled(cancellable)) {
        throw BaseOperationCancelled(_("Repository refresh was cancelled."));
      }
      throw std::runtime_error(daemon_error);
    }

    DNFUI_TRACE("Repository refresh daemon metadata done");
    queue_repository_refresh_phase_label(refresh_data ? refresh_data->progress_label : nullptr,
                                         _("Loading refreshed metadata..."));
    auto progress_callback = [refresh_data](const std::string &message) {
      queue_repository_refresh_phase_label(refresh_data ? refresh_data->progress_label : nullptr, message);
    };
    BaseRepoState refresh_state = BaseManager::instance().rebuild(
        BaseRefreshMode::FORCE_METADATA_CHECK, operation_cancellable, progress_callback);
    DNFUI_TRACE("Repository refresh worker done state=%d", static_cast<int>(refresh_state));
    g_task_return_int(task, static_cast<int>(refresh_state));
  } catch (const BaseOperationCancelled &e) {
    DNFUI_TRACE("Repository refresh worker stopped: %s", e.what());
    g_task_return_error(task, g_error_new_literal(G_IO_ERROR, G_IO_ERROR_CANCELLED, e.what()));
  } catch (const std::exception &e) {
    DNFUI_TRACE("Repository refresh worker failed: %s", e.what());
    g_task_return_error(task, g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, e.what()));
  }
}

// Runs on the GTK thread. Release the operation state even if the window is no longer available.
static void
repository_refresh_on_force_rebuild_task_finished(GObject *, GAsyncResult *res, gpointer user_data)
{
  GTask *task = G_TASK(res);
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  DNFUI_TRACE("Repository refresh completion start");
  if (widgets_task_should_skip_completion(task, widgets)) {
    DNFUI_TRACE("Repository refresh completion skipped");
    repository_refresh_finish_operation(nullptr);
    return;
  }

  GError *error = nullptr;
  const gssize state = g_task_propagate_int(task, &error);

  repository_refresh_set_button_idle(widgets);
  repository_refresh_finish_operation(widgets);
  window_update_action_availability(widgets);
  DaemonUpgradeState::instance().mark_stale();
  // Discard older pending upgrade count requests. Only a live refresh starts a new count.
  widgets->query_state.upgrade_indicator_refresh_pending = false;
  package_query_refresh_upgrade_indicator(widgets);

  if (error && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
    DNFUI_TRACE("Repository refresh completion stopped");
    package_query_clear_duration_label(widgets);
    ui_helpers_set_status(widgets->query.status_label, _("Repository refresh stopped."), "gray");
    g_error_free(error);
    return;
  }

  if (state != -1) {
    const BaseRepoState refresh_state = static_cast<BaseRepoState>(state);
    DNFUI_TRACE("Repository refresh completion done state=%d", static_cast<int>(refresh_state));
    // Discard search results tied to the previous Base generation.
    package_query_clear_search_cache();
    bool cleared_upgradeable_table = package_query_clear_displayed_upgradeable_table(widgets);
    if (refresh_state == BaseRepoState::LIVE_METADATA) {
      if (cleared_upgradeable_table) {
        ui_helpers_set_status(widgets->query.status_label,
                              _("Repositories refreshed. Press List Upgradable to load updated upgrades."),
                              "green");
      } else {
        ui_helpers_set_status(widgets->query.status_label, _("Repositories refreshed."), "green");
      }
    } else if (refresh_state == BaseRepoState::CACHED_METADATA) {
      ui_helpers_set_status(
          widgets->query.status_label, _("Live repo refresh failed. Using cached repository metadata."), "blue");
    } else {
      ui_helpers_set_status(
          widgets->query.status_label, _("Live repo refresh failed. Showing installed packages only."), "blue");
    }
    if (!cleared_upgradeable_table) {
      package_query_reload_current_view(widgets);
    }
    if (refresh_state == BaseRepoState::LIVE_METADATA) {
      package_query_start_upgrade_indicator_refresh(widgets);
    }
  } else {
    DNFUI_TRACE("Repository refresh completion failed: %s", error ? error->message : "unknown error");
    ui_helpers_set_status(widgets->query.status_label, error ? error->message : _("Repo refresh failed."), "red");
    g_clear_error(&error);
    return;
  }

  const auto *refresh_data = static_cast<const RepositoryRefreshTaskData *>(g_task_get_task_data(task));
  package_query_show_duration_label(widgets, _("Refresh Repositories"), refresh_data ? refresh_data->started_at_us : 0);
}

void
repository_refresh_on_button_clicked(GtkButton *, gpointer user_data)
{
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (!widgets) {
    return;
  }

  // Queries and rebuilds share the same Base lock. Do not start a refresh while a query is running.
  if (package_query_has_active_package_list_request(widgets)) {
    ui_helpers_set_status(widgets->query.status_label, _("Wait for the current package query to finish."), "blue");
    return;
  }

  // Let preview preparation finish before rebuilding the Base it uses.
  if (pending_transaction_preview_is_busy(widgets)) {
    ui_helpers_set_status(widgets->query.status_label, pending_transaction_preview_busy_message(), "blue");
    return;
  }

  // Apply may change installed packages while the Base is being rebuilt.
  if (pending_transaction_apply_is_busy(widgets)) {
    ui_helpers_set_status(widgets->query.status_label, pending_transaction_apply_busy_message(), "blue");
    return;
  }

  // While a refresh is running, the button requests cancellation instead of starting another task.
  if (repository_refresh.running) {
    if (repository_refresh.operation_cancellable && !repository_refresh_is_stopping()) {
      DNFUI_TRACE("Repository refresh stop requested from button");
      repository_refresh_cancel_active();
      repository_refresh_set_button_idle(widgets);
      window_update_action_availability(widgets);
      ui_helpers_set_status(widgets->query.status_label, _("Stopping repository refresh..."), "gray");
    } else {
      // IMPORTANT: Wait for task completion to clear the running flag, even after cancellation.
      DNFUI_TRACE("Repository refresh stop requested again");
      ui_helpers_set_status(widgets->query.status_label, _("Repository refresh is stopping."), "gray");
    }
    return;
  }
  repository_refresh.running = true;

  // Stop serving cached results from repository state that is about to change.
  package_query_clear_search_cache();
  DaemonUpgradeState::instance().mark_stale();
  package_query_refresh_upgrade_indicator(widgets);
  package_query_clear_displayed_upgradeable_table(widgets);
  DNFUI_TRACE("Repository refresh start requested from button");
  package_query_clear_duration_label(widgets);
  ui_helpers_set_status(widgets->query.status_label, _("Refreshing repositories..."), "blue");
  widgets_spinner_acquire(widgets->query);
  repository_refresh_set_button_stop(widgets);
  // Disable conflicting query and preview controls so work does not queue behind the rebuild.
  window_update_action_availability(widgets);

  GCancellable *c = widgets_make_task_cancellable_for(GTK_WIDGET(widgets->query.entry));
  GTask *task =
      widgets_task_new_for_main_window_ui_state(widgets, c, repository_refresh_on_force_rebuild_task_finished);
  // The task cancellable follows widget lifetime. The separate operation cancellable handles Stop and shutdown.
  repository_refresh.operation_cancellable = g_cancellable_new();
  auto *refresh_data = new RepositoryRefreshTaskData;
  refresh_data->operation_cancellable = G_CANCELLABLE(g_object_ref(repository_refresh.operation_cancellable));
  if (widgets->window_state.query_duration_label) {
    refresh_data->progress_label = GTK_LABEL(g_object_ref(widgets->window_state.query_duration_label));
  }
  g_task_set_task_data(task, refresh_data, repository_refresh_task_data_free);
  refresh_data->started_at_us = g_get_monotonic_time();
  g_task_run_in_thread(task, repository_refresh_on_force_rebuild_task);
  g_object_unref(task);
  g_object_unref(c);
}
