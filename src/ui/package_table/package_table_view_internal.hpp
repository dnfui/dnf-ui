// -----------------------------------------------------------------------------
// package_table_view_internal.hpp
// Private helpers for the package table view.
// These declarations are shared only by the package table source files.
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"
#include "ui/package_table/package_table_columns.hpp"
#include "ui/package_table/package_table_view.hpp"

#include <gtk/gtk.h>

#include <memory>
#include <string>

struct PackageTableSortEvr {
  bool present = false;
  std::string epoch;
  std::string version;
  std::string release;
};

struct PackageTableDisplayValues {
  std::string epoch;
  std::string version;
  std::string update_version;
  std::optional<std::uint64_t> install_size;
  std::string release;
  std::string update_release;
  std::string repo;
  PackageTableSortEvr update_evr;
};

using PackageTableDisplayValuesPtr = std::shared_ptr<const PackageTableDisplayValues>;

// Owned by the GObject stored in the list model.
struct PackageItem {
  PackageRow row;
  DaemonUpgradeRowContextPtr daemon_upgrade;
  // Store separate display values only when the columns cannot be filled directly from row.
  PackageTableDisplayValuesPtr display_values;
  // Borrowed from translated strings, not allocated by the table model.
  const char *status_text = "";
  int status_rank = 0;

  const DaemonUpgradeTarget *upgrade_target() const
  {
    return daemon_upgrade ? &daemon_upgrade->target : nullptr;
  }
};

// Return a new GObject reference owned by the caller.
GObject *make_package_object(const PackageTableStatusContext &context, PackageRow row);
GObject *make_package_object(const PackageTableStatusContext &context, PackageTableRow row);
// Borrow the item while its GObject remains alive.
const PackageItem *package_item_from_object(GObject *obj);
// The caller case-folds the filter text once so it can be reused for every row.
bool package_table_quick_filter_matches(const PackageRow &row, const char *folded_text);
// These pointers also remain valid only while the owning GObject is alive.
PackageItem *mutable_package_item_from_object(GObject *obj);
const PackageRow *package_row_from_object(GObject *obj);
PackageTableRow package_table_row_from_item(const PackageItem &item);
void package_table_fill_item_status(const PackageTableStatusContext &context,
                                    PackageItem &item,
                                    const InstalledPackageResolution &resolution);
void package_table_fill_item_display_values(PackageItem &item,
                                            const InstalledPackageResolution &resolution,
                                            bool compact_view);

std::string package_table_column_text(const PackageItem &item, PackageColumnKind kind);
int package_table_column_sorter_compare(gconstpointer item1, gconstpointer item2, gpointer user_data);
