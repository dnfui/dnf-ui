// SPDX-License-Identifier: MIT
// Pending package action button controller
//
// Handles the install, remove, reinstall, and clear buttons.
// Preview and apply handling lives in pending_transaction_apply.cpp
#include "ui/common/widgets.hpp"

#include "dnf_backend/dnf_backend.hpp"
#include "i18n.hpp"
#include "ui/window/package_selection_controller.hpp"
#include "ui/refresh/repository_refresh_controller.hpp"
#include "ui/package_query/package_query_controller_internal.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"
#include "ui/package_table/package_table_view.hpp"
#include "ui/transaction/pending_transaction_apply.hpp"
#include "ui/transaction/pending_transaction_controller.hpp"
#include "ui/transaction/pending_transaction_view.hpp"
#include "ui/common/ui_helpers.hpp"

#include <set>
#include <vector>

static std::string
self_protected_transaction_message(const PackageRow &pkg)
{
  return dnfui_i18n_format(_("Cannot modify %s while DNF UI is running. Close the application and use another tool."),
                           pkg.name.c_str());
}

static void
pending_transaction_marks_changed(MainWindowUiState *widgets)
{
  // IMPORTANT: A prepared preview no longer represents the user's request once the marks change.
  pending_transaction_invalidate_service_preview(widgets);
  pending_transaction_refresh_pending_view(widgets);

  // Remaining marks in Pending are unchanged, so only other views need a status refresh.
  if (widgets->query_state.displayed_query.kind != DisplayedPackageQueryKind::LIST_PENDING) {
    package_table_refresh_statuses(&widgets->table);
  }
  package_selection_refresh_actions(widgets);
}

// Pending rows represent stored actions, even if current package metadata would suggest a different action.
// Return true for any Pending row so the caller never falls through to marking a new action.
static bool
pending_transaction_unmark_from_pending_view(MainWindowUiState *widgets,
                                             const PackageTableRow &selected,
                                             PendingAction::Type requested)
{
  if (widgets->query_state.displayed_query.kind != DisplayedPackageQueryKind::LIST_PENDING) {
    return false;
  }

  auto &actions = widgets->transaction_state.actions;
  const PendingAction *action = pending_transaction_find_action(actions, selected.row.nevra);
  if (!action) {
    return true;
  }
  // The Install button also handles upgrade and downgrade marks.
  const bool matches = requested == PendingAction::INSTALL ? action->is_install_side() : action->type == requested;
  if (!matches) {
    return true;
  }

  if (pending_transaction_unmark_action(actions, selected.row.nevra, action->type)) {
    pending_transaction_marks_changed(widgets);
    ui_helpers_set_status(widgets->query.status_label, std::string(_("Unmarked: ")) + selected.row.name, "gray");
  }
  return true;
}

void
pending_transaction_activate_package(MainWindowUiState *widgets, const PackageTableRow &row)
{
  if (widgets->query_state.displayed_query.kind == DisplayedPackageQueryKind::LIST_PENDING) {
    if (pending_transaction_report_busy(widgets)) {
      return;
    }
    const auto *action = pending_transaction_find_action(widgets->transaction_state.actions, row.row.nevra);
    if (action) {
      pending_transaction_unmark_from_pending_view(widgets, row, action->type);
    }
    return;
  }

  PendingTransactionSelectionActions actions =
      pending_transaction_actions_for_selection(row.row,
                                                row.upgrade_target(),
                                                row.upgrade_generation(),
                                                widgets->query_state.displayed_query,
                                                widgets->transaction_state.actions);

  // Prefer an install-side action. Otherwise, activation may remove only the exact installed version.
  if (actions.can_install) {
    pending_transaction_on_install_button_clicked(nullptr, widgets);
  } else if (actions.can_remove && pending_transaction_activation_should_remove(row.row, actions.rows)) {
    pending_transaction_on_remove_button_clicked(nullptr, widgets);
  }
}

void
pending_transaction_on_primary_mark_button_clicked(GtkButton *button, gpointer user_data)
{
  auto *widgets = static_cast<MainWindowUiState *>(user_data);
  switch (widgets->transaction_state.primary_mark_action) {
  case PrimaryMarkAction::INSTALL_SIDE:
    pending_transaction_on_install_button_clicked(button, widgets);
    break;
  case PrimaryMarkAction::REMOVE:
    pending_transaction_on_remove_button_clicked(button, widgets);
    break;
  case PrimaryMarkAction::NONE:
    break;
  }
}

void
pending_transaction_on_install_button_clicked(GtkButton *, gpointer user_data)
{
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (pending_transaction_report_busy(widgets)) {
    return;
  }

  PackageTableRow selected;
  if (!package_table_get_selected_package(&widgets->table, selected)) {
    ui_helpers_set_status(widgets->query.status_label, _("No package selected."), "gray");
    return;
  }
  if (pending_transaction_unmark_from_pending_view(widgets, selected, PendingAction::INSTALL)) {
    return;
  }
  PackageRow pkg = selected.row;

  PendingTransactionSelectionActions actions =
      pending_transaction_actions_for_selection(pkg,
                                                selected.upgrade_target(),
                                                selected.upgrade_generation(),
                                                widgets->query_state.displayed_query,
                                                widgets->transaction_state.actions);
  const PendingTransactionActionRows &action_rows = actions.rows;
  if (!actions.has_install_action) {
    ui_helpers_set_status(
        widgets->query.status_label, _("No install, upgrade, or downgrade action is available."), "gray");
    return;
  }

  if (actions.install_blocked_by_self_protection) {
    ui_helpers_set_status(
        widgets->query.status_label, self_protected_transaction_message(action_rows.installed_row).c_str(), "red");
    return;
  }

  const PendingAction::Type action_type = action_rows.install_action_type();
  if (pending_transaction_unmark_action(
          widgets->transaction_state.actions, action_rows.install_row.nevra, action_type)) {
    ui_helpers_set_status(widgets->query.status_label, (std::string(_("Unmarked: ")) + pkg.name).c_str(), "gray");
  } else {
    bool marked = pending_transaction_mark_install_side_action(widgets->transaction_state.actions, action_rows);
    if (!marked) {
      package_query_clear_displayed_upgradeable_table(widgets);
      ui_helpers_set_status(
          widgets->query.status_label, _("Upgrade information changed. Press List Upgradable to reload."), "yellow");
      return;
    }
    const char *message = _("Marked for install: ");
    if (action_rows.install_is_upgrade) {
      message = _("Marked for upgrade: ");
    } else if (action_rows.install_is_downgrade) {
      message = _("Marked for downgrade: ");
    }
    ui_helpers_set_status(widgets->query.status_label, (std::string(message) + pkg.name).c_str(), "blue");
  }

  pending_transaction_marks_changed(widgets);
}

void
pending_transaction_on_remove_button_clicked(GtkButton *, gpointer user_data)
{
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (pending_transaction_report_busy(widgets)) {
    return;
  }

  PackageTableRow selected;
  if (!package_table_get_selected_package(&widgets->table, selected)) {
    ui_helpers_set_status(widgets->query.status_label, _("No package selected."), "gray");
    return;
  }
  if (pending_transaction_unmark_from_pending_view(widgets, selected, PendingAction::REMOVE)) {
    return;
  }
  PackageRow pkg = selected.row;

  PendingTransactionSelectionActions actions =
      pending_transaction_actions_for_selection(pkg,
                                                selected.upgrade_target(),
                                                selected.upgrade_generation(),
                                                widgets->query_state.displayed_query,
                                                widgets->transaction_state.actions);
  const PendingTransactionActionRows &action_rows = actions.rows;

  if (!actions.has_installed_action) {
    ui_helpers_set_status(widgets->query.status_label, _("Package is not installed."), "gray");
    return;
  }

  if (actions.installed_action_blocked_by_self_protection) {
    ui_helpers_set_status(
        widgets->query.status_label, self_protected_transaction_message(action_rows.installed_row).c_str(), "red");
    return;
  }

  if (pending_transaction_unmark_action(
          widgets->transaction_state.actions, action_rows.installed_row.nevra, PendingAction::REMOVE)) {
    ui_helpers_set_status(widgets->query.status_label, (std::string(_("Unmarked: ")) + pkg.name).c_str(), "gray");
  } else {
    pending_transaction_mark_remove_action(widgets->transaction_state.actions, action_rows);
    ui_helpers_set_status(
        widgets->query.status_label, (std::string(_("Marked for removal: ")) + pkg.name).c_str(), "blue");
  }

  pending_transaction_marks_changed(widgets);
}

void
pending_transaction_on_reinstall_button_clicked(GtkButton *, gpointer user_data)
{
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (pending_transaction_report_busy(widgets)) {
    return;
  }

  PackageTableRow selected;
  if (!package_table_get_selected_package(&widgets->table, selected)) {
    ui_helpers_set_status(widgets->query.status_label, _("No package selected."), "gray");
    return;
  }
  if (pending_transaction_unmark_from_pending_view(widgets, selected, PendingAction::REINSTALL)) {
    return;
  }
  PackageRow pkg = selected.row;

  PendingTransactionSelectionActions actions =
      pending_transaction_actions_for_selection(pkg,
                                                selected.upgrade_target(),
                                                selected.upgrade_generation(),
                                                widgets->query_state.displayed_query,
                                                widgets->transaction_state.actions);
  const PendingTransactionActionRows &action_rows = actions.rows;

  if (!actions.has_installed_action) {
    ui_helpers_set_status(widgets->query.status_label, _("Package is not installed."), "gray");
    return;
  }

  if (actions.installed_action_blocked_by_self_protection) {
    ui_helpers_set_status(
        widgets->query.status_label, self_protected_transaction_message(action_rows.installed_row).c_str(), "red");
    return;
  }

  if (!action_rows.exact_reinstall_available) {
    ui_helpers_set_status(
        widgets->query.status_label, _("Package cannot be reinstalled from current repositories."), "gray");
    return;
  }

  if (pending_transaction_unmark_action(
          widgets->transaction_state.actions, action_rows.installed_row.nevra, PendingAction::REINSTALL)) {
    ui_helpers_set_status(widgets->query.status_label, (std::string(_("Unmarked: ")) + pkg.name).c_str(), "gray");
  } else {
    pending_transaction_mark_reinstall_action(widgets->transaction_state.actions, action_rows);
    ui_helpers_set_status(
        widgets->query.status_label, (std::string(_("Marked for reinstall: ")) + pkg.name).c_str(), "blue");
  }

  pending_transaction_marks_changed(widgets);
}

static bool
pending_transaction_can_mark_listed_packages(MainWindowUiState *widgets)
{
  if (widgets->query_state.displayed_query.kind == DisplayedPackageQueryKind::LIST_PENDING) {
    return false;
  }
  if (pending_transaction_report_busy(widgets)) {
    return false;
  }
  if (package_query_has_active_package_list_request(widgets)) {
    ui_helpers_set_status(widgets->query.status_label, _("Wait for the current package query to finish."), "blue");
    return false;
  }
  // IMPORTANT: Bulk actions must use the complete filtered result, not a partially filtered list.
  if (package_table_quick_filter_is_pending(&widgets->table)) {
    ui_helpers_set_status(widgets->query.status_label, _("Wait for package filtering to finish."), "blue");
    return false;
  }

  return true;
}

void
pending_transaction_on_mark_listed_upgrades_button_clicked(GtkButton *, gpointer user_data)
{
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (!pending_transaction_can_mark_listed_packages(widgets)) {
    return;
  }

  std::vector<PackageTableRow> rows = package_table_get_displayed_packages(&widgets->table);
  const bool projects_upgrade_actions =
      displayed_package_query_projects_upgrade_actions(widgets->query_state.displayed_query);
  const bool exact_installonly_actions =
      displayed_package_query_uses_exact_installonly_actions(widgets->query_state.displayed_query);
  std::set<std::string> marked_package_keys;
  for (const auto &row : rows) {
    PendingTransactionActionRows action_rows =
        pending_transaction_action_rows_for_selection_with_pending(row.row,
                                                                   row.upgrade_target(),
                                                                   row.upgrade_generation(),
                                                                   exact_installonly_actions,
                                                                   widgets->transaction_state.actions);
    pending_transaction_mark_unique_upgrade_action(
        widgets->transaction_state.actions, marked_package_keys, row.row, action_rows, projects_upgrade_actions);
  }

  const size_t marked_count = marked_package_keys.size();
  if (marked_count == 0) {
    ui_helpers_set_status(widgets->query.status_label, _("No listed upgrades to mark."), "gray");
    return;
  }

  pending_transaction_marks_changed(widgets);

  std::string msg = dnfui_i18n_format_count(marked_count, "Marked %zu listed upgrade.", "Marked %zu listed upgrades.");
  ui_helpers_set_status(widgets->query.status_label, msg, "blue");
}

void
pending_transaction_mark_listed_unneeded(MainWindowUiState *widgets)
{
  if (!pending_transaction_can_mark_listed_packages(widgets)) {
    return;
  }

  std::vector<PackageTableRow> rows = package_table_get_displayed_packages(&widgets->table);
  size_t marked_count = 0;
  for (const auto &row : rows) {
    PendingTransactionSelectionActions selection =
        pending_transaction_actions_for_selection(row.row,
                                                  row.upgrade_target(),
                                                  row.upgrade_generation(),
                                                  widgets->query_state.displayed_query,
                                                  widgets->transaction_state.actions);
    // Repeating the bulk removal shortcut must keep existing removals marked.
    if (pending_transaction_mark_unique_remove_action(widgets->transaction_state.actions, selection)) {
      ++marked_count;
    }
  }

  if (marked_count == 0) {
    ui_helpers_set_status(widgets->query.status_label, _("No listed unneeded packages to mark for removal."), "gray");
    return;
  }

  pending_transaction_marks_changed(widgets);

  std::string msg =
      dnfui_i18n_format_count(marked_count, "Marked %zu package for removal.", "Marked %zu packages for removal.");
  ui_helpers_set_status(widgets->query.status_label, msg, "blue");
}

void
pending_transaction_on_clear_pending_button_clicked(GtkButton *, gpointer user_data)
{
  MainWindowUiState *widgets = static_cast<MainWindowUiState *>(user_data);
  if (pending_transaction_report_busy(widgets)) {
    return;
  }

  if (widgets->transaction_state.actions.empty()) {
    ui_helpers_set_status(widgets->query.status_label, _("No pending actions to clear."), "blue");
    return;
  }

  size_t count = widgets->transaction_state.actions.size();
  widgets->transaction_state.actions.clear();
  pending_transaction_marks_changed(widgets);

  std::string msg = dnfui_i18n_format_count(count, "Cleared %zu pending action.", "Cleared %zu pending actions.");
  ui_helpers_set_status(widgets->query.status_label, msg, "green");
}
