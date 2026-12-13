// SPDX-License-Identifier: MIT
#pragma once

#include "ui/package_table/package_table_view.hpp"

// Own the display data needed by package table tests.
struct PackageTableTestState {
  DisplayedPackageQueryState displayed_query;
  std::vector<PendingAction> pending_actions;
  PackageTableStatusContext context { displayed_query, pending_actions };
};
