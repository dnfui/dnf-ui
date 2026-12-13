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
  NO_UPDATES,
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
// IMPORTANT: Row arguments are valid only for the duration of the callback.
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

// IMPORTANT: Keep this view and its referenced state alive at a stable address until the widgets are destroyed.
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

// Leave out_pkg unchanged when there is no selection.
bool package_table_get_selected_package(PackageTableView *table, PackageTableRow &out_pkg);

// Return the filtered rows in table order, not just the rows with visible GTK cells.
// Wait for incremental filtering to finish if a complete set of matching rows is required.
std::vector<PackageTableRow> package_table_get_displayed_packages(PackageTableView *table);

// Replace the table and restore selection by exact NEVRA if that package is still present.
void package_table_fill_package_view(PackageTableView *table,
                                     std::vector<PackageRow> items,
                                     const std::string &restore_nevra,
                                     PackageTableEmptyState empty_state = PackageTableEmptyState::READY);
void package_table_fill_package_view(PackageTableView *table,
                                     std::vector<PackageTableRow> items,
                                     const std::string &restore_nevra,
                                     PackageTableEmptyState empty_state = PackageTableEmptyState::READY);

void package_table_on_quick_filter_changed(GtkEditable *editable, gpointer user_data);
void package_table_on_quick_filter_mode_changed(GObject *bar, GParamSpec *, gpointer user_data);

bool package_table_quick_filter_is_pending(PackageTableView *table);

// Remove unmarked rows from Pending without replacing the table or resetting its filter.
void package_table_remove_unmarked_rows(PackageTableView *table);

// Refresh both stored status values and visible cells without replacing the table.
void package_table_refresh_statuses(PackageTableView *table);

bool package_table_column_is_visible(PackageTableView *table, PackageColumnKind kind);

enum class PackageTableColumnChangeResult {
  SAVED,
  UNKNOWN_COLUMN,
  LAST_VISIBLE_COLUMN,
  SAVE_FAILED,
};

// Update the table only after the visibility change has been saved successfully.
PackageTableColumnChangeResult
package_table_set_column_visible(PackageTableView *table, const char *column_id, bool visible);

bool package_table_reset_columns_to_default(PackageTableView *table);
