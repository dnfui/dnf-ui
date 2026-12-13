// -----------------------------------------------------------------------------
// package_table_upgrade_rows.cpp
// Package table rows built from daemon upgrade targets
// -----------------------------------------------------------------------------
#include "ui/package_table/package_table_upgrade_rows.hpp"

#include <map>
#include <memory>
#include <string_view>
#include <utility>

static PackageRow
package_row_from_daemon_upgrade_target(const DaemonUpgradeTarget &target)
{
  PackageRow row;
  row.nevra = target.nevra.empty() ? target.full_nevra : target.nevra;
  row.name = target.name;
  row.epoch = target.epoch;
  row.version = target.version;
  row.release = target.release;
  row.arch = target.arch;
  row.repo = target.repo_id;
  row.summary = target.summary;
  return row;
}

std::vector<PackageTableRow>
package_table_rows_from_daemon_targets(const DaemonUpgradeSnapshot &snapshot,
                                       const std::vector<PackageRow> &metadata_rows)
{
  // Borrow keys and rows from metadata_rows only while building the result. Keep the first match for each NEVRA.
  std::map<std::string_view, const PackageRow *> metadata_by_nevra;
  for (const auto &row : metadata_rows) {
    metadata_by_nevra.emplace(row.nevra, &row);
  }

  std::vector<PackageTableRow> rows;
  rows.reserve(snapshot.targets_by_name_arch.size());
  // IMPORTANT: Only daemon targets determine which packages appear in List Upgradable.
  // Missing metadata must not hide an upgrade, and metadata for a different version must not be used.
  for (const auto &[key, target] : snapshot.targets_by_name_arch) {
    const std::string &nevra = target.nevra.empty() ? target.full_nevra : target.nevra;
    auto metadata = metadata_by_nevra.find(nevra);
    PackageRow row =
        metadata != metadata_by_nevra.end() ? *metadata->second : package_row_from_daemon_upgrade_target(target);

    // Retain the daemon target and generation separately from the display metadata for later action validation.
    rows.push_back({
        .row = std::move(row),
        .daemon_upgrade = std::make_shared<DaemonUpgradeRowContext>(DaemonUpgradeRowContext {
            .target = target,
            .upgrade_generation = snapshot.generation,
        }),
    });
  }

  return rows;
}
