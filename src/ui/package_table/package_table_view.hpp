// -----------------------------------------------------------------------------
// src/ui/package_table/package_table_view.hpp
// Public package table view entry points
//
// Owns the package table population, current row selection lookup, and visible
// status refresh used after pending transaction changes.
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"
#include "transaction/pending_action.hpp"
#include "ui/package_query/package_query_state.hpp"
#include "ui/package_table/package_table_columns.hpp"
#include "upgrade/daemon_upgrade_target.hpp"

#include <gtk/gtk.h>

#include <functional>
#include <memory>
#include <vector>

enum class PackageTableEmptyState {
  READY,
  NO_RESULTS,
  NO_PENDING,
};

// Only List Upgradable rows need daemon target data. Keep it behind a pointer so normal package rows stay small.
struct DaemonUpgradeRowContext {
  DaemonUpgradeTarget target;
  uint64_t upgrade_generation = 0;
};

using DaemonUpgradeRowContextPtr = std::shared_ptr<const DaemonUpgradeRowContext>;

struct PackageTableRow {
  PackageRow row;
  DaemonUpgradeRowContextPtr daemon_upgrade;

  const DaemonUpgradeTarget *upgrade_target() const
  {
    return daemon_upgrade ? &daemon_upgrade->target : nullptr;
  }

  uint64_t upgrade_generation() const
  {
    return daemon_upgrade ? daemon_upgrade->upgrade_generation : 0;
  }
};

// The window supplies application behavior. A null selection means no row is selected.
// Row arguments are valid only for the duration of the callback.
struct PackageTableCallbacks {
  std::function<void(const PackageTableRow *)> selection_changed;
  std::function<void(const PackageTableRow &)> row_activated;
  std::function<void(GtkWidget *, const PackageTableRow &, double, double)> context_menu_requested;
};

// The query and transaction owners supply the live display context.
struct PackageTableStatusContext {
  const DisplayedPackageQueryState &displayed_query;
  const std::vector<PendingAction> &pending_actions;
};

// Keep this view and its referenced state alive at a stable address until the widgets are destroyed.
struct PackageTableView {
  PackageTableView(const DisplayedPackageQueryState &displayed_query, const std::vector<PendingAction> &pending_actions)
      : status { displayed_query, pending_actions }
  {
  }

  PackageTableView(const PackageTableView &) = delete;
  PackageTableView &operator=(const PackageTableView &) = delete;

  PackageTableStatusContext status;
  GtkScrolledWindow *list_scroller = nullptr;
  GtkSearchBar *quick_filter_bar = nullptr;
  GtkSearchEntry *quick_filter_entry = nullptr;
  GtkLabel *count_label = nullptr;
  PackageTableCallbacks callbacks;
};

// -----------------------------------------------------------------------------
// Return the currently selected package table row, including any daemon upgrade target.
// -----------------------------------------------------------------------------
bool package_table_get_selected_package(PackageTableView *table, PackageTableRow &out_pkg);
// -----------------------------------------------------------------------------
// Return all package table rows currently displayed in the package table.
// -----------------------------------------------------------------------------
std::vector<PackageTableRow> package_table_get_displayed_packages(PackageTableView *table);
// -----------------------------------------------------------------------------
// Replace the package table contents and restore the requested package if present.
// -----------------------------------------------------------------------------
void package_table_fill_package_view(PackageTableView *table,
                                     std::vector<PackageRow> items,
                                     const std::string &restore_nevra,
                                     PackageTableEmptyState empty_state = PackageTableEmptyState::READY);
// -----------------------------------------------------------------------------
// Replace the package table contents with rows that may include daemon upgrade targets.
// -----------------------------------------------------------------------------
void package_table_fill_package_view(PackageTableView *table,
                                     std::vector<PackageTableRow> items,
                                     const std::string &restore_nevra,
                                     PackageTableEmptyState empty_state = PackageTableEmptyState::READY);
// -----------------------------------------------------------------------------
// Update the local package filter when its text or visibility changes.
// -----------------------------------------------------------------------------
void package_table_on_quick_filter_changed(GtkEditable *editable, gpointer user_data);
void package_table_on_quick_filter_mode_changed(GObject *bar, GParamSpec *, gpointer user_data);
// -----------------------------------------------------------------------------
// Return true while quick filtering is still processing results.
// -----------------------------------------------------------------------------
bool package_table_quick_filter_is_pending(PackageTableView *table);
// -----------------------------------------------------------------------------
// Remove rows whose exact identities are no longer in the pending queue.
// -----------------------------------------------------------------------------
void package_table_remove_unmarked_rows(PackageTableView *table);
// -----------------------------------------------------------------------------
// Refresh status values for all package rows.
// -----------------------------------------------------------------------------
void package_table_refresh_statuses(PackageTableView *table);
// -----------------------------------------------------------------------------
// Return true when one package table column is visible in the current GTK view.
// -----------------------------------------------------------------------------
bool package_table_column_is_visible(PackageTableView *table, PackageColumnKind kind);

enum class PackageTableColumnChangeResult {
  SAVED,
  UNKNOWN_COLUMN,
  LAST_VISIBLE_COLUMN,
  SAVE_FAILED,
};

// -----------------------------------------------------------------------------
// Change one package table column setting and update the current table if shown.
// -----------------------------------------------------------------------------
PackageTableColumnChangeResult
package_table_set_column_visible(PackageTableView *table, const char *column_id, bool visible);
// -----------------------------------------------------------------------------
// Reset package table columns to their default visibility and update the table.
// -----------------------------------------------------------------------------
bool package_table_reset_columns_to_default(PackageTableView *table);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
