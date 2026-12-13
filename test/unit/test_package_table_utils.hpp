// SPDX-License-Identifier: MIT
#pragma once

#include "ui/package_table/package_table_view.hpp"

// Keep the query state and pending actions alive for the references held by the status context.
struct PackageTableTestState {
  DisplayedPackageQueryState displayed_query;
  std::vector<PendingAction> pending_actions;
  PackageTableStatusContext context { displayed_query, pending_actions };
};
