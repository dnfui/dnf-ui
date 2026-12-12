// -----------------------------------------------------------------------------
// package_table_upgrade_rows.hpp
// Package table rows built from daemon upgrade targets
// -----------------------------------------------------------------------------
#pragma once

#include "ui/package_table/package_table_view.hpp"
#include "upgrade/daemon_upgrade_state.hpp"

#include <vector>

// The caller publishes the daemon snapshot and checks that its status is READY before building rows.
// Returned rows own their package data and daemon context independently of both inputs.
std::vector<PackageTableRow> package_table_rows_from_daemon_targets(const DaemonUpgradeSnapshot &snapshot,
                                                                    const std::vector<PackageRow> &metadata_rows);
