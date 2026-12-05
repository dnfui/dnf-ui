// -----------------------------------------------------------------------------
// src/ui/window/package_selection_controller.cpp
// Coordinate the details panel and transaction buttons for the selected package.
// -----------------------------------------------------------------------------
#include "ui/window/package_selection_controller.hpp"
#include "ui/window/window_action_availability.hpp"

#include "dnf_backend/dnf_backend.hpp"
#include "ui/common/widgets.hpp"
#include "ui/details/package_details_controller.hpp"
#include "ui/details/package_details_state.hpp"
#include "ui/package_table/package_table_view.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"
#include "ui/transaction/pending_transaction_view.hpp"

// -----------------------------------------------------------------------------
// Remember selection availability separately from temporary operation restrictions.
// -----------------------------------------------------------------------------
static void
update_selection_buttons(MainWindowUiState *widgets, const PendingTransactionSelectionActions &actions)
{
  widgets->transaction_state.selection_can_install = actions.can_install;
  widgets->transaction_state.selection_can_remove = actions.can_remove;
  widgets->transaction_state.selection_can_reinstall = actions.can_reinstall;
  pending_transaction_update_selection_labels(widgets->transaction_widgets, actions);
  window_update_action_availability(widgets);
}

// -----------------------------------------------------------------------------
// Use the same resolved action rows for the buttons and the details badge.
// -----------------------------------------------------------------------------
static void
update_selected_package_actions(MainWindowUiState *widgets,
                                const PackageTableRow &selected,
                                const InstalledPackageResolution &resolution)
{
  PendingTransactionSelectionActions actions =
      pending_transaction_actions_for_resolved_selection(selected.row,
                                                         selected.upgrade_target(),
                                                         selected.upgrade_generation(),
                                                         resolution,
                                                         widgets->query_state.displayed_query,
                                                         widgets->transaction_state.actions);
  update_selection_buttons(widgets, actions);
  package_details_update_selected_status(widgets, selected, actions.rows);
}

// -----------------------------------------------------------------------------
// Clear the details state and disable the package action buttons.
// -----------------------------------------------------------------------------
void
package_selection_clear(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  widgets->results.selected_nevra.clear();
  package_details_clear_selected_package_state(widgets->details_requests, widgets->results.details);
  update_selection_buttons(widgets, {});
}

// -----------------------------------------------------------------------------
// Resolve the selected package once for details loading and transaction actions.
// -----------------------------------------------------------------------------
void
package_selection_select(MainWindowUiState *widgets, const PackageTableRow &selected)
{
  if (!widgets) {
    return;
  }

  package_details_cancel_active_load(widgets->details_requests);
  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(selected.row);
  update_selected_package_actions(widgets, selected, resolution);
  package_details_load_selected_package_info(widgets, selected, resolution);
}

// -----------------------------------------------------------------------------
// Refresh the action controls without starting another details load.
// -----------------------------------------------------------------------------
void
package_selection_refresh_actions(MainWindowUiState *widgets)
{
  if (!widgets) {
    return;
  }

  PackageTableRow selected;
  if (widgets->results.selected_nevra.empty() || !package_table_get_selected_package(&widgets->table, selected) ||
      selected.row.nevra != widgets->results.selected_nevra) {
    package_details_view_set_status_text(widgets->results.details, nullptr);
    update_selection_buttons(widgets, {});
    return;
  }

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(selected.row);
  update_selected_package_actions(widgets, selected, resolution);
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
