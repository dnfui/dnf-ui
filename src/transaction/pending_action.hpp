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
  // May differ from nevra because an upgrade can target a package name rather than an exact version.
  std::string transaction_spec;
  // Groups conflicting actions by package name and architecture, regardless of version.
  std::string package_key = {};
  // Installonly packages such as kernels may have several versions installed at once.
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
