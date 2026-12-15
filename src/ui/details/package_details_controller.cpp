// SPDX-License-Identifier: MIT
// Package details panel controller
// Handles background loading and presentation of the package details tabs.
#include "ui/details/package_details_controller.hpp"

#include "dnf_backend/dnf_backend.hpp"
#include "debug_trace.hpp"
#include "i18n.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/common/widgets_internal.hpp"
#include "ui/package_query/package_query_controller_internal.hpp"
#include "ui/package_query/package_query_state.hpp"
#include "ui/package_table/package_table_view.hpp"
#include "ui/package_table/package_table_status.hpp"

#include <optional>
#include <string>
#include <vector>

// The worker owns its query data. The completion callback rejects results from an older metadata generation.
struct InfoTaskData {
  std::string selected_nevra;
  std::string details_query_nevra;
  std::optional<PackageRow> upgrade_row_override;
  unsigned long long upgrade_download_size = 0;
  PackageDetailsContext details_context = PackageDetailsContext::INSTALLED_CONTEXT;
  uint64_t generation;
  PackageInfoPresentation info;
};

enum class DeferredDetailsPage {
  FILES,
  DEPENDENCIES,
  CHANGELOG,
};

struct DeferredDetailsTaskData {
  std::string selected_nevra;
  std::string details_query_nevra;
  PackageDetailsContext details_context = PackageDetailsContext::INSTALLED_CONTEXT;
  uint64_t generation;
  DeferredDetailsPage page;
  std::string text;
  std::optional<std::vector<std::string>> file_paths;
  std::vector<PackageRequirementLink> requirement_links;
  std::vector<int> heading_offsets;
};

struct DeferredDetailsUiState {
  // Borrow the controller's request fields so each tab retains its own load and cancellation state.
  std::string *loaded_nevra = nullptr;
  GCancellable **cancellable = nullptr;
  const char *loading_text = nullptr;
  const char *error_text = nullptr;
};

static void load_visible_package_details_page(MainWindowUiState *widgets, GtkStack *stack);

static void
info_task_data_free(gpointer p)
{
  delete static_cast<InfoTaskData *>(p);
}

static void
deferred_details_task_data_free(gpointer p)
{
  delete static_cast<DeferredDetailsTaskData *>(p);
}

static DeferredDetailsUiState
deferred_details_ui_state(PackageDetailsRequestState &requests, DeferredDetailsPage page)
{
  switch (page) {
  case DeferredDetailsPage::FILES:
    return { &requests.files_loaded_nevra,
             &requests.package_files_cancellable,
             _("Fetching file list..."),
             _("Error loading file list.") };
  case DeferredDetailsPage::DEPENDENCIES:
    return { &requests.deps_loaded_nevra,
             &requests.package_deps_cancellable,
             _("Fetching dependencies..."),
             _("Error loading dependencies.") };
  case DeferredDetailsPage::CHANGELOG:
    return { &requests.changelog_loaded_nevra,
             &requests.package_changelog_cancellable,
             _("Fetching changelog..."),
             _("Error loading changelog.") };
  }

  return {};
}

static const std::string &
deferred_details_query_nevra(const PackageDetailsRequestState &requests, DeferredDetailsPage page)
{
  if (page == DeferredDetailsPage::CHANGELOG) {
    return requests.changelog_query_nevra;
  }

  return requests.details_query_nevra;
}

static void
return_package_details_task_cancelled(GTask *task)
{
  g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_CANCELLED, "%s", _("Package details load was cancelled."));
}

static void
package_details_start_worker(GTask *task, MainWindowUiState *widgets, GTaskThreadFunc worker)
{
  // A new detail query may need the metadata that Clear was about to release.
  widgets->query_state.cancel_clear_base_release();
  ++widgets->query_state.active_details_requests;
  g_task_run_in_thread(task, worker);
}

static void
package_details_finish_worker(MainWindowUiState *widgets)
{
  if (widgets) {
    --widgets->query_state.active_details_requests;
    package_query_maybe_release_base_after_clear(widgets);
  }
}

static void
release_completed_details_request(GTask *task, GCancellable **current)
{
  // An older task may finish after a replacement request has already stored its cancellable.
  GCancellable *c = g_task_get_cancellable(task);
  if (c && current && *current == c) {
    g_object_unref(*current);
    *current = nullptr;
  }
}

static void
set_details_text(GtkTextBuffer *buffer, const char *text)
{
  if (!buffer) {
    return;
  }

  gtk_text_buffer_set_text(buffer, text ? text : "", -1);
}

static void
set_deferred_details_text(PackageDetailsView &view, DeferredDetailsPage page, const char *text)
{
  switch (page) {
  case DeferredDetailsPage::FILES:
    package_details_view_show_files_message(view, text);
    break;
  case DeferredDetailsPage::DEPENDENCIES:
    package_details_view_show_dependencies(view, text);
    break;
  case DeferredDetailsPage::CHANGELOG:
    set_details_text(view.changelog_buffer, text);
    break;
  }
}

static const char *
selected_package_status_text(MainWindowUiState *widgets,
                             const PackageTableRow &selected,
                             const PendingTransactionActionRows &action_rows,
                             std::optional<PendingAction::Type> &pending_action)
{
  if (widgets->query_state.displayed_query.kind == DisplayedPackageQueryKind::LIST_PENDING) {
    const PendingAction *action =
        pending_transaction_find_action(widgets->transaction_state.actions, selected.row.nevra);
    if (action) {
      pending_action = action->type;
      return package_table_pending_view_status_text(*action);
    }

    return package_table_status_text(action_rows.state);
  }

  PendingAction::Type action_type;
  if (package_table_pending_action_for_resolved_row(widgets->table.status, selected, action_rows, action_type)) {
    pending_action = action_type;
    return package_table_pending_action_status_text(action_type, action_rows.state);
  }

  const bool exact_available_rows =
      widgets && displayed_package_query_uses_exact_available_rows(widgets->query_state.displayed_query);
  return package_table_status_text_for_resolved_row(selected, action_rows, exact_available_rows);
}

static PackageDetailsContext
package_details_context_for_selection(const MainWindowUiState *widgets,
                                      const PackageTableRow &selected,
                                      const InstalledPackageResolution &resolution)
{
  // Daemon upgrade rows and compact update rows describe the installed package, not just the available version.
  if (selected.upgrade_target()) {
    return PackageDetailsContext::INSTALLED_CONTEXT;
  }

  if (resolution.exact_installed) {
    return PackageDetailsContext::INSTALLED_CONTEXT;
  }

  const bool compact_view = widgets && displayed_package_query_uses_compact_rows(widgets->query_state.displayed_query);

  if (compact_view && resolution.state == PackageInstallState::UPGRADEABLE && selected.row.is_newest_available) {
    return PackageDetailsContext::INSTALLED_CONTEXT;
  }

  return PackageDetailsContext::SELECTED_VERSION;
}

static std::optional<PackageRow>
package_details_upgrade_override_for_selection(const PackageTableRow &selected,
                                               const InstalledPackageResolution &resolution)
{
  if (const DaemonUpgradeTarget *target = selected.upgrade_target()) {
    PackageRow update_row = selected.row;
    update_row.repo = target->repo_id;
    return update_row;
  }

  const auto *candidate = selected.row.repo_candidate.get();
  if (!resolution.exact_installed || selected.row.repo_candidate_relation != PackageRepoCandidateRelation::NEWER ||
      !candidate || candidate->nevra.empty()) {
    return std::nullopt;
  }

  // Let the backend find the newest candidate normally. Supply an override when the row has another candidate.
  if (candidate->is_newest_available) {
    return std::nullopt;
  }

  PackageRow update_row;
  update_row.nevra = candidate->nevra;
  update_row.name = selected.row.name;
  update_row.epoch = candidate->epoch;
  update_row.version = candidate->version;
  update_row.release = candidate->release;
  update_row.arch = selected.row.arch;
  update_row.repo = candidate->repo;
  return update_row;
}

void
package_details_update_selected_status(MainWindowUiState *widgets,
                                       const PackageTableRow &selected,
                                       const PendingTransactionActionRows &action_rows)
{
  std::optional<PendingAction::Type> pending_action;
  const char *status_text = selected_package_status_text(widgets, selected, action_rows, pending_action);
  // Show the details badge only when the Status column is hidden, rather than displaying the same status twice.
  if (package_table_column_is_visible(&widgets->table, PackageColumnKind::STATUS)) {
    package_details_view_set_status_text(widgets->results.details, nullptr);
  } else {
    package_details_view_set_status_text(widgets->results.details, status_text);
  }
  if (gtk_widget_get_visible(widgets->results.details.details_status_box)) {
    package_table_apply_resolved_status_label(widgets->results.details.details_status_box,
                                              widgets->table.status,
                                              selected,
                                              action_rows,
                                              status_text,
                                              pending_action);
  }
}

static void
on_package_details_task(GTask *task, gpointer, gpointer task_data, GCancellable *cancellable)
{
  if (cancellable && g_cancellable_is_cancelled(cancellable)) {
    return_package_details_task_cancelled(task);
    return;
  }

  InfoTaskData *td = static_cast<InfoTaskData *>(task_data);
  try {
    DNFUI_TRACE("Package info task start nevra=%s", td->details_query_nevra.c_str());
    const PackageRow *upgrade_row_override = nullptr;
    if (td->upgrade_row_override.has_value()) {
      upgrade_row_override = &td->upgrade_row_override.value();
    }

    td->info = dnf_backend_get_package_info_presentation(
        td->details_query_nevra, td->details_context, upgrade_row_override, td->upgrade_download_size, cancellable);
    DNFUI_TRACE(
        "Package info details loaded nevra=%s fields=%zu", td->details_query_nevra.c_str(), td->info.fields.size());

    if (cancellable && g_cancellable_is_cancelled(cancellable)) {
      return_package_details_task_cancelled(task);
      return;
    }

    DNFUI_TRACE("Package info task done nevra=%s", td->details_query_nevra.c_str());
    g_task_return_boolean(task, TRUE);
  } catch (const BaseOperationCancelled &) {
    return_package_details_task_cancelled(task);
  } catch (const std::exception &e) {
    DNFUI_TRACE("Package info task failed nevra=%s error=%s", td->details_query_nevra.c_str(), e.what());
    g_task_return_error(task, g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, e.what()));
  }
}

static void
on_package_details_task_finished(GObject *, GAsyncResult *res, gpointer user_data)
{
  GTask *task = G_TASK(res);
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  // Cancelled workers may still use backend metadata, so record their completion before discarding their results.
  package_details_finish_worker(widgets);
  if (widgets_task_should_skip_completion(task, widgets)) {
    return;
  }

  const InfoTaskData *td = static_cast<const InfoTaskData *>(g_task_get_task_data(task));
  GError *error = nullptr;
  const bool loaded = g_task_propagate_boolean(task, &error);

  if (!td) {
    g_clear_error(&error);
    return;
  }

  release_completed_details_request(task, &widgets->details_requests.package_details_cancellable);

  if (td->generation != dnf_backend_current_generation() || widgets->results.selected_nevra != td->selected_nevra ||
      widgets->details_requests.details_query_nevra != td->details_query_nevra) {
    g_clear_error(&error);
    return;
  }

  if (!loaded) {
    ui_helpers_set_status(widgets->query.status_label, error ? error->message : _("Error loading info."), "red");
    package_details_view_show_info_message(widgets->results.details, error ? error->message : _("Error loading info."));
    g_clear_error(&error);
    return;
  }

  package_details_view_show_info(widgets->results.details, td->info);

  ui_helpers_set_status(widgets->query.status_label, _("Package info loaded."), "gray");

  if (widgets->results.details.details_stack) {
    load_visible_package_details_page(widgets, widgets->results.details.details_stack);
  }
}

static void
on_deferred_details_task(GTask *task, gpointer, gpointer task_data, GCancellable *cancellable)
{
  if (cancellable && g_cancellable_is_cancelled(cancellable)) {
    return_package_details_task_cancelled(task);
    return;
  }

  DeferredDetailsTaskData *td = static_cast<DeferredDetailsTaskData *>(task_data);
  try {
    switch (td->page) {
    case DeferredDetailsPage::FILES:
      DNFUI_TRACE("Package file list load start nevra=%s", td->details_query_nevra.c_str());
      td->file_paths =
          dnf_backend_get_installed_package_files(td->details_query_nevra, td->details_context, cancellable);
      DNFUI_TRACE("Package file list loaded nevra=%s paths=%zu",
                  td->details_query_nevra.c_str(),
                  td->file_paths ? td->file_paths->size() : size_t { 0 });
      break;
    case DeferredDetailsPage::DEPENDENCIES:
      DNFUI_TRACE("Package dependencies load start nevra=%s", td->details_query_nevra.c_str());
      td->text = dnf_backend_get_package_deps(
          td->details_query_nevra, td->details_context, &td->requirement_links, &td->heading_offsets, cancellable);
      DNFUI_TRACE("Package dependencies loaded nevra=%s bytes=%zu", td->details_query_nevra.c_str(), td->text.size());
      break;
    case DeferredDetailsPage::CHANGELOG:
      DNFUI_TRACE("Package changelog load start nevra=%s", td->details_query_nevra.c_str());
      td->text = dnf_backend_get_package_changelog(td->details_query_nevra, cancellable);
      DNFUI_TRACE("Package changelog loaded nevra=%s bytes=%zu", td->details_query_nevra.c_str(), td->text.size());
      break;
    }

    if (cancellable && g_cancellable_is_cancelled(cancellable)) {
      return_package_details_task_cancelled(task);
      return;
    }

    g_task_return_boolean(task, TRUE);
  } catch (const BaseOperationCancelled &) {
    return_package_details_task_cancelled(task);
  } catch (const std::exception &e) {
    DNFUI_TRACE(
        "Deferred package details load failed nevra=%s error=%s", td ? td->details_query_nevra.c_str() : "", e.what());
    g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", e.what());
  }
}

static void
on_deferred_details_task_finished(GObject *, GAsyncResult *res, gpointer user_data)
{
  GTask *task = G_TASK(res);
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  // Cancelled workers may still use backend metadata, so record their completion before discarding their results.
  package_details_finish_worker(widgets);
  if (widgets_task_should_skip_completion(task, widgets)) {
    return;
  }

  const DeferredDetailsTaskData *td = static_cast<const DeferredDetailsTaskData *>(g_task_get_task_data(task));
  GError *error = nullptr;
  const bool loaded = g_task_propagate_boolean(task, &error);

  if (!td) {
    g_clear_error(&error);
    return;
  }

  DeferredDetailsUiState ui = deferred_details_ui_state(widgets->details_requests, td->page);
  const std::string &current_query_nevra = deferred_details_query_nevra(widgets->details_requests, td->page);

  release_completed_details_request(task, ui.cancellable);

  if (td->generation != dnf_backend_current_generation() || widgets->results.selected_nevra != td->selected_nevra ||
      current_query_nevra != td->details_query_nevra) {
    g_clear_error(&error);
    return;
  }

  if (!loaded) {
    set_deferred_details_text(widgets->results.details, td->page, ui.error_text);
    if (error && error->message) {
      ui_helpers_set_status(widgets->query.status_label, error->message, "red");
    }
    g_clear_error(&error);
    return;
  }

  *ui.loaded_nevra = td->details_query_nevra;
  const char *text = td->text.c_str();
  if (td->page == DeferredDetailsPage::FILES) {
    if (td->file_paths) {
      package_details_view_show_files(
          widgets->results.details, *td->file_paths, _("No files recorded for this installed package."));
    } else {
      package_details_view_show_files_message(widgets->results.details,
                                              _("File list available only for installed packages."));
    }
  } else if (td->page == DeferredDetailsPage::DEPENDENCIES) {
    package_details_view_show_dependencies(widgets->results.details, text, td->requirement_links, td->heading_offsets);
  } else {
    set_deferred_details_text(widgets->results.details, td->page, text);
  }
}

static void
load_selected_package_details_page(MainWindowUiState *widgets, DeferredDetailsPage page)
{
  // Start deferred tabs only after the main information request has completed.
  if (!widgets || widgets->results.selected_nevra.empty() || widgets->details_requests.package_details_cancellable) {
    return;
  }

  const std::string &query_nevra = deferred_details_query_nevra(widgets->details_requests, page);
  if (query_nevra.empty()) {
    return;
  }

  PackageTableRow selected;
  if (!package_table_get_selected_package(&widgets->table, selected) ||
      selected.row.nevra != widgets->results.selected_nevra) {
    return;
  }
  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(selected.row);
  PackageDetailsContext details_context = package_details_context_for_selection(widgets, selected, resolution);

  DeferredDetailsUiState ui = deferred_details_ui_state(widgets->details_requests, page);
  if (!ui.loaded_nevra || !ui.cancellable || *ui.cancellable || *ui.loaded_nevra == query_nevra) {
    return;
  }

  set_deferred_details_text(widgets->results.details, page, ui.loading_text);

  GCancellable *c = widgets_make_task_cancellable_for(GTK_WIDGET(widgets->query.entry));
  GTask *task = widgets_task_new_for_main_window_ui_state(widgets, c, on_deferred_details_task_finished);
  *ui.cancellable = G_CANCELLABLE(g_object_ref(c));

  DeferredDetailsTaskData *td = new DeferredDetailsTaskData;
  td->selected_nevra = widgets->results.selected_nevra;
  td->details_query_nevra = query_nevra;
  td->details_context = details_context;
  td->generation = dnf_backend_current_generation();
  td->page = page;
  g_task_set_task_data(task, td, deferred_details_task_data_free);

  package_details_start_worker(task, widgets, on_deferred_details_task);

  g_object_unref(task);
  g_object_unref(c);
}

static void
load_visible_package_details_page(MainWindowUiState *widgets, GtkStack *stack)
{
  const char *page = stack ? gtk_stack_get_visible_child_name(stack) : nullptr;
  if (g_strcmp0(page, "files") == 0) {
    load_selected_package_details_page(widgets, DeferredDetailsPage::FILES);
  } else if (g_strcmp0(page, "dependencies") == 0) {
    load_selected_package_details_page(widgets, DeferredDetailsPage::DEPENDENCIES);
  } else if (g_strcmp0(page, "changelog") == 0) {
    load_selected_package_details_page(widgets, DeferredDetailsPage::CHANGELOG);
  }
}

void
package_details_load_selected_package_info(MainWindowUiState *widgets,
                                           const PackageTableRow &selected,
                                           const InstalledPackageResolution &selected_resolution)
{
  if (!widgets) {
    return;
  }

  std::string details_query_nevra = selected.row.nevra;
  std::string changelog_query_nevra = selected.row.nevra;
  PackageDetailsContext details_context = package_details_context_for_selection(widgets, selected, selected_resolution);
  std::optional<PackageRow> upgrade_row_override =
      package_details_upgrade_override_for_selection(selected, selected_resolution);
  // For a daemon upgrade, describe the installed package but load the changelog of the target version.
  const DaemonUpgradeTarget *target = selected.upgrade_target();
  if (target && !target->nevra.empty()) {
    changelog_query_nevra = target->nevra;
  }
  if (target && selected_resolution.has_installed_row) {
    details_query_nevra = selected_resolution.installed_row.nevra;
  }

  widgets->results.selected_nevra = selected.row.nevra;
  widgets->details_requests.details_query_nevra = details_query_nevra;
  widgets->details_requests.changelog_query_nevra = changelog_query_nevra;
  widgets->details_requests.clear_loaded_nevras();
  package_details_view_show_info_message(widgets->results.details, _("Fetching package info..."));
  package_details_view_show_files_message(widgets->results.details, _("Open the Files tab to load the file list."));
  package_details_view_show_dependencies(widgets->results.details,
                                         _("Open the Dependencies tab to load dependencies."));
  set_details_text(widgets->results.details.changelog_buffer, _("Open the Changelog tab to load the changelog."));
  ui_helpers_set_status(widgets->query.status_label, _("Fetching package info..."), "gray");

  GCancellable *c = widgets_make_task_cancellable_for(GTK_WIDGET(widgets->query.entry));
  GTask *task = widgets_task_new_for_main_window_ui_state(widgets, c, on_package_details_task_finished);
  widgets->details_requests.package_details_cancellable = G_CANCELLABLE(g_object_ref(c));

  InfoTaskData *td = new InfoTaskData;
  td->selected_nevra = selected.row.nevra;
  td->details_query_nevra = details_query_nevra;
  td->upgrade_row_override = upgrade_row_override;
  td->upgrade_download_size = target ? target->download_size : 0;
  td->details_context = details_context;
  td->generation = dnf_backend_current_generation();
  g_task_set_task_data(task, td, info_task_data_free);

  package_details_start_worker(task, widgets, on_package_details_task);

  g_object_unref(task);
  g_object_unref(c);
}

void
package_details_on_details_page_changed(GtkStack *stack, GParamSpec *, gpointer user_data)
{
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (!widgets || widgets->window_state.destroyed) {
    return;
  }

  load_visible_package_details_page(widgets, stack);
}
