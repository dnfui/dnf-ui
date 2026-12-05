// -----------------------------------------------------------------------------
// src/ui/details/package_details_controller.cpp
// Package details panel controller
// Handles background loading and presentation of the package details tabs.
// -----------------------------------------------------------------------------
#include "ui/details/package_details_controller.hpp"

#include "dnf_backend/base_manager.hpp"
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

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Task data for one package details load.
// Snapshot generation at dispatch time.
// Outdated results can be dropped after a Base rebuild.
struct InfoTaskData {
  std::string selected_nevra;
  std::string details_query_nevra;
  std::optional<PackageRow> upgrade_row_override;
  unsigned long long upgrade_download_size = 0;
  PackageDetailsContext details_context = PackageDetailsContext::INSTALLED_CONTEXT;
  uint64_t generation;
};

// Details tabs that load only after the user opens them.
enum class DeferredDetailsPage {
  FILES,
  DEPENDENCIES,
  CHANGELOG,
};

// Task data for one deferred details load.
// The selected NEVRA and generation are checked before the result is shown.
struct DeferredDetailsTaskData {
  std::string selected_nevra;
  std::string details_query_nevra;
  PackageDetailsContext details_context = PackageDetailsContext::INSTALLED_CONTEXT;
  uint64_t generation;
  DeferredDetailsPage page;
  std::optional<std::vector<std::string>> file_paths;
  std::vector<PackageRequirementLink> requirement_links;
};

// Request state used by one deferred details tab.
struct DeferredDetailsUiState {
  std::string *loaded_nevra = nullptr;
  GCancellable **cancellable = nullptr;
  const char *loading_text = nullptr;
  const char *error_text = nullptr;
};

static void load_visible_package_details_page(MainWindowUiState *widgets, GtkStack *stack);

// -----------------------------------------------------------------------------
// Free data owned by one package details task.
// -----------------------------------------------------------------------------
static void
info_task_data_free(gpointer p)
{
  delete static_cast<InfoTaskData *>(p);
}

// -----------------------------------------------------------------------------
// Free data owned by one deferred details task.
// -----------------------------------------------------------------------------
static void
deferred_details_task_data_free(gpointer p)
{
  delete static_cast<DeferredDetailsTaskData *>(p);
}

// -----------------------------------------------------------------------------
// Return the request state owned by one deferred details tab.
// -----------------------------------------------------------------------------
static DeferredDetailsUiState
deferred_details_ui_state(MainWindowUiState *widgets, DeferredDetailsPage page)
{
  if (!widgets) {
    return {};
  }

  switch (page) {
  case DeferredDetailsPage::FILES:
    return { &widgets->results.files_loaded_nevra,
             &widgets->results.package_files_cancellable,
             _("Fetching file list..."),
             _("Error loading file list.") };
  case DeferredDetailsPage::DEPENDENCIES:
    return { &widgets->results.deps_loaded_nevra,
             &widgets->results.package_deps_cancellable,
             _("Fetching dependencies..."),
             _("Error loading dependencies.") };
  case DeferredDetailsPage::CHANGELOG:
    return { &widgets->results.changelog_loaded_nevra,
             &widgets->results.package_changelog_cancellable,
             _("Fetching changelog..."),
             _("Error loading changelog.") };
  }

  return {};
}

// -----------------------------------------------------------------------------
// Return the NEVRA used to load one deferred details tab.
// -----------------------------------------------------------------------------
static const std::string *
deferred_details_query_nevra(const MainWindowUiState *widgets, DeferredDetailsPage page)
{
  if (!widgets) {
    return nullptr;
  }

  if (page == DeferredDetailsPage::CHANGELOG) {
    return &widgets->results.changelog_query_nevra;
  }

  return &widgets->results.details_query_nevra;
}

// -----------------------------------------------------------------------------
// Complete the package details task when the user cancels the current request.
// -----------------------------------------------------------------------------
static void
return_package_details_task_cancelled(GTask *task)
{
  g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_CANCELLED, "%s", _("Package details load was cancelled."));
}

// -----------------------------------------------------------------------------
// Replace text in a details panel buffer.
// -----------------------------------------------------------------------------
static void
set_details_text(GtkTextBuffer *buffer, const char *text)
{
  if (!buffer) {
    return;
  }

  gtk_text_buffer_set_text(buffer, text ? text : "", -1);
}

// -----------------------------------------------------------------------------
// Make the project website a link when the package supplies a web address.
// -----------------------------------------------------------------------------
static void
set_package_details_label(GtkLabel *label, const PackageInfoPresentation &info)
{
  if (info.project_website_length == 0) {
    gtk_label_set_text(label, info.name.empty() ? info.full_text.c_str() : info.common.c_str());
    return;
  }

  const std::string website = info.common.substr(info.project_website_offset, info.project_website_length);
  GUri *uri = g_uri_parse(website.c_str(), G_URI_FLAGS_ENCODED, nullptr);
  bool is_web_address = false;
  if (uri) {
    const char *scheme = g_uri_get_scheme(uri);
    const char *host = g_uri_get_host(uri);
    is_web_address = host && *host && (g_str_equal(scheme, "http") || g_str_equal(scheme, "https"));
    g_uri_unref(uri);
  }
  if (!is_web_address) {
    gtk_label_set_text(label, info.common.c_str());
    return;
  }

  const std::string before = info.common.substr(0, info.project_website_offset);
  const std::string after = info.common.substr(info.project_website_offset + info.project_website_length);
  char *markup = g_markup_printf_escaped(
      "%s<a href=\"%s\">%s</a>%s", before.c_str(), website.c_str(), website.c_str(), after.c_str());
  gtk_label_set_markup(label, markup);
  g_free(markup);
}

static void
set_package_description_header(MainWindowUiState *widgets, const std::string &name, const std::string &summary)
{
  if (!widgets || !widgets->results.details.description_header) {
    return;
  }

  gtk_label_set_text(widgets->results.details.description_name_label, name.c_str());
  gtk_label_set_text(widgets->results.details.description_summary_label, summary.c_str());
  gtk_widget_set_visible(widgets->results.details.description_header, !name.empty());
}

static void
set_package_copy_button_sensitive(MainWindowUiState *widgets, bool available)
{
  if (!widgets) {
    return;
  }

  if (widgets->results.details.copy_description_button) {
    gtk_widget_set_sensitive(GTK_WIDGET(widgets->results.details.copy_description_button), available);
  }
}

// -----------------------------------------------------------------------------
// Replace the content of one deferred details tab.
// -----------------------------------------------------------------------------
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

// -----------------------------------------------------------------------------
// Show or hide the selected package Status label in the Description tab.
// -----------------------------------------------------------------------------
static void
set_details_status_text(MainWindowUiState *widgets, const char *status_text)
{
  if (!widgets || !widgets->results.details.details_status_box || !widgets->results.details.details_status_label) {
    return;
  }

  if (package_table_column_is_visible(&widgets->table, PackageColumnKind::STATUS) || !status_text || !*status_text) {
    gtk_label_set_text(widgets->results.details.details_status_label, "");
    gtk_widget_set_visible(widgets->results.details.details_status_box, FALSE);
    return;
  }

  gtk_label_set_text(widgets->results.details.details_status_label, status_text);
  gtk_widget_set_visible(widgets->results.details.details_status_box, TRUE);
}

// -----------------------------------------------------------------------------
// Return the Status text for the selected row and current pending actions.
// -----------------------------------------------------------------------------
static const char *
selected_package_status_text(MainWindowUiState *widgets,
                             const PackageTableRow &selected,
                             const PendingTransactionActionRows &action_rows,
                             std::optional<PendingAction::Type> &pending_action)
{
  PendingAction::Type action_type;
  if (package_table_pending_action_for_resolved_row(widgets->table.status, selected, action_rows, action_type)) {
    pending_action = action_type;
    return package_table_pending_action_status_text(action_type, action_rows.state);
  }

  const bool exact_available_rows =
      widgets && displayed_package_query_uses_exact_available_rows(widgets->query_state.displayed_query);
  return package_table_status_text_for_resolved_row(selected, action_rows, exact_available_rows);
}

// -----------------------------------------------------------------------------
// Return the package version context used by the details tabs.
// -----------------------------------------------------------------------------
static PackageDetailsContext
package_details_context_for_selection(const MainWindowUiState *widgets,
                                      const PackageTableRow &selected,
                                      const InstalledPackageResolution &resolution)
{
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

// -----------------------------------------------------------------------------
// Return the visible update candidate that should be shown for this selected row.
// -----------------------------------------------------------------------------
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

// -----------------------------------------------------------------------------
// Reset the details panel after repopulating the main package view.
// -----------------------------------------------------------------------------
void
package_details_reset_details_view(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  widgets->results.files_loaded_nevra.clear();
  widgets->results.deps_loaded_nevra.clear();
  widgets->results.changelog_loaded_nevra.clear();
  widgets->results.details_query_nevra.clear();
  widgets->results.changelog_query_nevra.clear();
  set_details_status_text(widgets, nullptr);
  set_package_description_header(widgets, "", "");
  set_package_copy_button_sensitive(widgets, false);
  set_details_text(widgets->results.details.description_buffer, _("Select a package for details."));
  gtk_label_set_text(widgets->results.details.details_label, _("Select a package for details."));
  package_details_view_show_files_message(widgets->results.details,
                                          _("Select an installed package to view its file list."));
  package_details_view_show_dependencies(widgets->results.details, _("Select a package to view dependencies."));
  set_details_text(widgets->results.details.changelog_buffer, _("Select a package to view its changelog."));
}

// -----------------------------------------------------------------------------
// Clear the details state when no package row is currently selected.
// -----------------------------------------------------------------------------
void
package_details_clear_selected_package_state(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  widgets->results.selected_nevra.clear();
  widgets->results.details_query_nevra.clear();
  widgets->results.changelog_query_nevra.clear();
  widgets->results.files_loaded_nevra.clear();
  widgets->results.deps_loaded_nevra.clear();
  widgets->results.changelog_loaded_nevra.clear();
  package_details_view_clear_requirement_links(widgets->results.details);
  set_package_description_header(widgets, "", "");
  set_package_copy_button_sensitive(widgets, false);
  set_details_status_text(widgets, nullptr);
}

// -----------------------------------------------------------------------------
// Stop the active package details load, if one is still running.
// -----------------------------------------------------------------------------
void
package_details_cancel_active_load(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  if (widgets->results.package_details_cancellable) {
    g_cancellable_cancel(widgets->results.package_details_cancellable);
    g_object_unref(widgets->results.package_details_cancellable);
    widgets->results.package_details_cancellable = nullptr;
  }

  if (widgets->results.package_files_cancellable) {
    g_cancellable_cancel(widgets->results.package_files_cancellable);
    g_object_unref(widgets->results.package_files_cancellable);
    widgets->results.package_files_cancellable = nullptr;
  }

  if (widgets->results.package_deps_cancellable) {
    g_cancellable_cancel(widgets->results.package_deps_cancellable);
    g_object_unref(widgets->results.package_deps_cancellable);
    widgets->results.package_deps_cancellable = nullptr;
  }

  if (widgets->results.package_changelog_cancellable) {
    g_cancellable_cancel(widgets->results.package_changelog_cancellable);
    g_object_unref(widgets->results.package_changelog_cancellable);
    widgets->results.package_changelog_cancellable = nullptr;
  }
}

// -----------------------------------------------------------------------------
// Update the details badge from the resolved selection.
// -----------------------------------------------------------------------------
void
package_details_update_selected_status(MainWindowUiState *widgets,
                                       const PackageTableRow &selected,
                                       const PendingTransactionActionRows &action_rows)
{
  std::optional<PendingAction::Type> pending_action;
  const char *status_text = selected_package_status_text(widgets, selected, action_rows, pending_action);
  set_details_status_text(widgets, status_text);
  if (gtk_widget_get_visible(widgets->results.details.details_status_box)) {
    package_table_apply_resolved_status_label(widgets->results.details.details_status_box,
                                              widgets->table.status,
                                              selected,
                                              action_rows,
                                              status_text,
                                              pending_action);
  }
}

// -----------------------------------------------------------------------------
// Hide the status badge when there is no matching selection.
// -----------------------------------------------------------------------------
void
package_details_clear_status(MainWindowUiState *widgets)
{
  set_details_status_text(widgets, nullptr);
}

// -----------------------------------------------------------------------------
// Load package detail text on a worker thread.
// -----------------------------------------------------------------------------
static void
on_package_details_task(GTask *task, gpointer, gpointer task_data, GCancellable *cancellable)
{
  if (cancellable && g_cancellable_is_cancelled(cancellable)) {
    return_package_details_task_cancelled(task);
    return;
  }

  InfoTaskData *td = static_cast<InfoTaskData *>(task_data);
  try {
    DNFUI_TRACE("Package info task start nevra=%s", td ? td->details_query_nevra.c_str() : "");
    const PackageRow *upgrade_row_override = nullptr;
    if (td && td->upgrade_row_override.has_value()) {
      upgrade_row_override = &td->upgrade_row_override.value();
    }

    PackageInfoPresentation info =
        dnf_backend_get_package_info_presentation(td ? td->details_query_nevra : "",
                                                  td ? td->details_context : PackageDetailsContext::INSTALLED_CONTEXT,
                                                  upgrade_row_override,
                                                  td ? td->upgrade_download_size : 0);
    DNFUI_TRACE("Package info details loaded nevra=%s bytes=%zu",
                td ? td->details_query_nevra.c_str() : "",
                info.full_text.size());

    if (cancellable && g_cancellable_is_cancelled(cancellable)) {
      return_package_details_task_cancelled(task);
      return;
    }

    DNFUI_TRACE("Package info task done nevra=%s", td ? td->details_query_nevra.c_str() : "");
    g_task_return_pointer(
        task, new PackageInfoPresentation(std::move(info)), +[](gpointer p) {
          delete static_cast<PackageInfoPresentation *>(p);
        });
  } catch (const std::exception &e) {
    DNFUI_TRACE("Package info task failed nevra=%s error=%s", td ? td->details_query_nevra.c_str() : "", e.what());
    g_task_return_error(task, g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, e.what()));
  }
}

// -----------------------------------------------------------------------------
// Update the details panel after package text has loaded.
// -----------------------------------------------------------------------------
static void
on_package_details_task_finished(GObject *, GAsyncResult *res, gpointer user_data)
{
  GTask *task = G_TASK(res);
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (widgets) {
    --widgets->query_state.active_details_requests;
    package_query_maybe_release_base_after_clear(widgets);
  }
  if (widgets_task_should_skip_completion(task, widgets)) {
    return;
  }

  const InfoTaskData *td = static_cast<const InfoTaskData *>(g_task_get_task_data(task));
  GError *error = nullptr;
  std::unique_ptr<PackageInfoPresentation> info(
      static_cast<PackageInfoPresentation *>(g_task_propagate_pointer(task, &error)));

  if (!td) {
    if (error) {
      g_error_free(error);
    }
    return;
  }

  GCancellable *c = g_task_get_cancellable(task);
  if (c && widgets->results.package_details_cancellable == c) {
    g_object_unref(widgets->results.package_details_cancellable);
    widgets->results.package_details_cancellable = nullptr;
  }

  if (td->generation != BaseManager::instance().current_generation() ||
      widgets->results.selected_nevra != td->selected_nevra ||
      widgets->results.details_query_nevra != td->details_query_nevra) {
    if (error) {
      g_error_free(error);
    }
    return;
  }

  if (!info) {
    ui_helpers_set_status(widgets->query.status_label, error ? error->message : _("Error loading info."), "red");
    set_details_text(widgets->results.details.description_buffer, error ? error->message : _("Error loading info."));
    gtk_label_set_text(widgets->results.details.details_label, error ? error->message : _("Error loading info."));
    if (error) {
      g_error_free(error);
    }
    return;
  }

  // Display general package information.
  set_package_description_header(widgets, info->name, info->summary);
  set_details_text(widgets->results.details.description_buffer,
                   info->name.empty() ? info->full_text.c_str() : info->description.c_str());
  set_package_details_label(widgets->results.details.details_label, *info);
  if (!info->name.empty()) {
    set_package_copy_button_sensitive(widgets, true);
  }

  ui_helpers_set_status(widgets->query.status_label, _("Package info loaded."), "gray");

  if (widgets->results.details.details_stack) {
    load_visible_package_details_page(widgets, widgets->results.details.details_stack);
  }
}

// -----------------------------------------------------------------------------
// Load text for one deferred details tab on a worker thread.
// -----------------------------------------------------------------------------
static void
on_deferred_details_task(GTask *task, gpointer, gpointer task_data, GCancellable *cancellable)
{
  if (cancellable && g_cancellable_is_cancelled(cancellable)) {
    return_package_details_task_cancelled(task);
    return;
  }

  DeferredDetailsTaskData *td = static_cast<DeferredDetailsTaskData *>(task_data);
  try {
    std::string text;
    switch (td->page) {
    case DeferredDetailsPage::FILES:
      DNFUI_TRACE("Package file list load start nevra=%s", td->details_query_nevra.c_str());
      // NOTE: Load every file path because the list view copies one selected path at a time.
      text = dnf_backend_get_installed_package_files(td->details_query_nevra, td->details_context, 0, &td->file_paths);
      DNFUI_TRACE("Package file list loaded nevra=%s bytes=%zu", td->details_query_nevra.c_str(), text.size());
      break;
    case DeferredDetailsPage::DEPENDENCIES:
      DNFUI_TRACE("Package dependencies load start nevra=%s", td->details_query_nevra.c_str());
      text = dnf_backend_get_package_deps(td->details_query_nevra, td->details_context, &td->requirement_links);
      DNFUI_TRACE("Package dependencies loaded nevra=%s bytes=%zu", td->details_query_nevra.c_str(), text.size());
      break;
    case DeferredDetailsPage::CHANGELOG:
      DNFUI_TRACE("Package changelog load start nevra=%s", td->details_query_nevra.c_str());
      text = dnf_backend_get_package_changelog(td->details_query_nevra);
      DNFUI_TRACE("Package changelog loaded nevra=%s bytes=%zu", td->details_query_nevra.c_str(), text.size());
      break;
    }

    if (cancellable && g_cancellable_is_cancelled(cancellable)) {
      return_package_details_task_cancelled(task);
      return;
    }

    g_task_return_pointer(task, g_strdup(text.c_str()), g_free);
  } catch (const std::exception &e) {
    DNFUI_TRACE(
        "Deferred package details load failed nevra=%s error=%s", td ? td->details_query_nevra.c_str() : "", e.what());
    g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", e.what());
  }
}

// -----------------------------------------------------------------------------
// Show deferred text if it still belongs to the selected package.
// -----------------------------------------------------------------------------
static void
on_deferred_details_task_finished(GObject *, GAsyncResult *res, gpointer user_data)
{
  GTask *task = G_TASK(res);
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (widgets) {
    --widgets->query_state.active_details_requests;
    package_query_maybe_release_base_after_clear(widgets);
  }
  if (widgets_task_should_skip_completion(task, widgets)) {
    return;
  }

  const DeferredDetailsTaskData *td = static_cast<const DeferredDetailsTaskData *>(g_task_get_task_data(task));
  GError *error = nullptr;
  char *text = static_cast<char *>(g_task_propagate_pointer(task, &error));

  if (!td) {
    g_free(text);
    if (error) {
      g_error_free(error);
    }
    return;
  }

  DeferredDetailsUiState ui = deferred_details_ui_state(widgets, td->page);
  const std::string *current_query_nevra = deferred_details_query_nevra(widgets, td->page);

  GCancellable *c = g_task_get_cancellable(task);
  if (c && ui.cancellable && *ui.cancellable == c) {
    g_object_unref(*ui.cancellable);
    *ui.cancellable = nullptr;
  }

  if (td->generation != BaseManager::instance().current_generation() ||
      widgets->results.selected_nevra != td->selected_nevra || !current_query_nevra ||
      *current_query_nevra != td->details_query_nevra) {
    g_free(text);
    if (error) {
      g_error_free(error);
    }
    return;
  }

  if (!text) {
    set_deferred_details_text(widgets->results.details, td->page, ui.error_text);
    if (error && error->message) {
      ui_helpers_set_status(widgets->query.status_label, error->message, "red");
    }
    if (error) {
      g_error_free(error);
    }
    return;
  }

  *ui.loaded_nevra = td->details_query_nevra;
  if (td->page == DeferredDetailsPage::FILES && td->file_paths) {
    package_details_view_show_files(widgets->results.details, *td->file_paths, text);
  } else if (td->page == DeferredDetailsPage::DEPENDENCIES) {
    package_details_view_show_dependencies(widgets->results.details, text, td->requirement_links);
  } else {
    set_deferred_details_text(widgets->results.details, td->page, text);
  }
  g_free(text);
}

// -----------------------------------------------------------------------------
// Start loading one deferred tab for the selected package if it needs data.
// -----------------------------------------------------------------------------
static void
load_selected_package_details_page(MainWindowUiState *widgets, DeferredDetailsPage page)
{
  if (!widgets || widgets->results.selected_nevra.empty() || widgets->results.package_details_cancellable) {
    return;
  }

  const std::string *query_nevra = deferred_details_query_nevra(widgets, page);
  if (!query_nevra || query_nevra->empty()) {
    return;
  }

  PackageTableRow selected;
  if (!package_table_get_selected_package(&widgets->table, selected) ||
      selected.row.nevra != widgets->results.selected_nevra) {
    return;
  }
  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(selected.row);
  PackageDetailsContext details_context = package_details_context_for_selection(widgets, selected, resolution);

  DeferredDetailsUiState ui = deferred_details_ui_state(widgets, page);
  if (!ui.loaded_nevra || !ui.cancellable || *ui.cancellable || *ui.loaded_nevra == *query_nevra) {
    return;
  }

  set_deferred_details_text(widgets->results.details, page, ui.loading_text);

  GCancellable *c = widgets_make_task_cancellable_for(GTK_WIDGET(widgets->query.entry));
  GTask *task = widgets_task_new_for_main_window_ui_state(widgets, c, on_deferred_details_task_finished);
  *ui.cancellable = G_CANCELLABLE(g_object_ref(c));

  DeferredDetailsTaskData *td = new DeferredDetailsTaskData;
  td->selected_nevra = widgets->results.selected_nevra;
  td->details_query_nevra = *query_nevra;
  td->details_context = details_context;
  td->generation = BaseManager::instance().current_generation();
  td->page = page;
  g_task_set_task_data(task, td, deferred_details_task_data_free);

  widgets->query_state.cancel_clear_base_release();
  ++widgets->query_state.active_details_requests;
  g_task_run_in_thread(task, on_deferred_details_task);

  g_object_unref(task);
  g_object_unref(c);
}

// -----------------------------------------------------------------------------
// Load deferred content for the currently visible details tab.
// -----------------------------------------------------------------------------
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

// -----------------------------------------------------------------------------
// Start the async package details load for the newly selected package row.
// -----------------------------------------------------------------------------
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
  const DaemonUpgradeTarget *target = selected.upgrade_target();
  if (target && !target->nevra.empty()) {
    changelog_query_nevra = target->nevra;
  }
  if (target && selected_resolution.has_installed_row) {
    details_query_nevra = selected_resolution.installed_row.nevra;
  }

  widgets->results.selected_nevra = selected.row.nevra;
  widgets->results.details_query_nevra = details_query_nevra;
  widgets->results.changelog_query_nevra = changelog_query_nevra;
  widgets->results.files_loaded_nevra.clear();
  widgets->results.deps_loaded_nevra.clear();
  widgets->results.changelog_loaded_nevra.clear();
  set_package_description_header(widgets, "", "");
  set_package_copy_button_sensitive(widgets, false);
  set_details_text(widgets->results.details.description_buffer, _("Fetching package info..."));
  gtk_label_set_text(widgets->results.details.details_label, _("Fetching package info..."));
  package_details_view_show_files_message(widgets->results.details, _("Open the Files tab to load the file list."));
  package_details_view_show_dependencies(widgets->results.details,
                                         _("Open the Dependencies tab to load dependencies."));
  set_details_text(widgets->results.details.changelog_buffer, _("Open the Changelog tab to load the changelog."));
  ui_helpers_set_status(widgets->query.status_label, _("Fetching package info..."), "blue");

  GCancellable *c = widgets_make_task_cancellable_for(GTK_WIDGET(widgets->query.entry));
  GTask *task = widgets_task_new_for_main_window_ui_state(widgets, c, on_package_details_task_finished);
  widgets->results.package_details_cancellable = G_CANCELLABLE(g_object_ref(c));

  InfoTaskData *td = new InfoTaskData;
  td->selected_nevra = selected.row.nevra;
  td->details_query_nevra = details_query_nevra;
  td->upgrade_row_override = upgrade_row_override;
  td->upgrade_download_size = target ? target->download_size : 0;
  td->details_context = details_context;
  td->generation = BaseManager::instance().current_generation();
  g_task_set_task_data(task, td, info_task_data_free);

  // Run background task to fetch metadata using dnf_backend
  widgets->query_state.cancel_clear_base_release();
  ++widgets->query_state.active_details_requests;
  g_task_run_in_thread(task, on_package_details_task);

  g_object_unref(task);
  g_object_unref(c);
}

// -----------------------------------------------------------------------------
// Load deferred details content when the user opens that tab.
// -----------------------------------------------------------------------------
void
package_details_on_details_page_changed(GtkStack *stack, GParamSpec *, gpointer user_data)
{
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (!widgets || widgets->window_state.destroyed) {
    return;
  }

  load_visible_package_details_page(widgets, stack);
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
