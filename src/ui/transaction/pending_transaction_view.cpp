// -----------------------------------------------------------------------------
// pending_transaction_view.cpp
// Pending transaction view helpers
// -----------------------------------------------------------------------------
#include "ui/transaction/pending_transaction_view.hpp"

#include "ui/common/widgets.hpp"
#include "ui/details/package_details_state.hpp"
#include "ui/package_table/package_table_view.hpp"

// -----------------------------------------------------------------------------
// Remove unmarked rows without reloading package metadata or resetting the filter.
// -----------------------------------------------------------------------------
void
pending_transaction_refresh_pending_view(MainWindowUiState *widgets)
{
  pending_transaction_update_footer(widgets);
  if (widgets->query_state.displayed_query.kind != DisplayedPackageQueryKind::LIST_PENDING) {
    return;
  }

  if (widgets->transaction_state.actions.empty()) {
    package_table_fill_package_view(
        &widgets->table, std::vector<PackageRow> {}, {}, PackageTableEmptyState::NO_PENDING);
  } else {
    package_table_remove_unmarked_rows(&widgets->table);
  }

  PackageTableRow selected;
  if (!package_table_get_selected_package(&widgets->table, selected)) {
    package_details_cancel_active_load(widgets->details_requests);
    package_details_reset_details_view(widgets->details_requests, widgets->results.details);
  }
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
