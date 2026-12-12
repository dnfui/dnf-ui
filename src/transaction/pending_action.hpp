// -----------------------------------------------------------------------------
// src/transaction/pending_action.hpp
// Shared pending package action
// -----------------------------------------------------------------------------
#pragma once

#include <string>

struct PendingAction {
  enum Type { INSTALL, UPGRADE, DOWNGRADE, REMOVE, REINSTALL } type;
  // Identifies the exact package shown in the pending list.
  std::string nevra;
  // Sent to the daemon. An upgrade can use a package name instead of the exact NEVRA.
  std::string transaction_spec;
  // Groups conflicting actions by package name and architecture, regardless of version.
  std::string package_key = {};
  // For install actions, keep other marked versions of an installonly package such as a kernel.
  bool installonly = false;
  // Set for upgrades that may change architecture so conflicting actions match by name alone.
  std::string upgrade_name = {};

  bool is_install_side() const
  {
    return type == INSTALL || type == UPGRADE || type == DOWNGRADE;
  }

  bool is_installed_side() const
  {
    return type == REMOVE || type == REINSTALL;
  }
};
