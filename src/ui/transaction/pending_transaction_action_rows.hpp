// -----------------------------------------------------------------------------
// src/ui/transaction/pending_transaction_action_rows.hpp
// Pending transaction action row resolver
//
// A row can represent both an installed package and its available update.
// Keep both identities so an upgrade marks the available version but remove and reinstall target the installed one.
// The upgrade request uses a package spec instead of the available version's NEVRA.
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"
#include "transaction/pending_action.hpp"
#include "upgrade/daemon_upgrade_target.hpp"

#include <set>
#include <string>
#include <vector>

struct PendingTransactionActionRows {
  PackageInstallState state = PackageInstallState::AVAILABLE;
  bool install_is_upgrade = false;
  bool install_is_downgrade = false;
  bool has_install_row = false;
  bool has_installed_row = false;
  // True when the installed package that would be modified owns the running app.
  bool self_protected = false;
  // True when the exact installed package can be reinstalled from an enabled repository.
  bool exact_reinstall_available = false;
  // Keep the marked action available for unmarking even if the current view would offer a different action.
  bool install_action_from_pending = false;
  std::string package_key;
  std::string upgrade_spec;
  PackageRow install_row;
  PackageRow installed_row;
  std::string upgrade_name;

  PendingAction::Type install_action_type() const
  {
    if (install_is_upgrade) {
      return PendingAction::UPGRADE;
    }
    if (install_is_downgrade) {
      return PendingAction::DOWNGRADE;
    }
    return PendingAction::INSTALL;
  }
};

struct PendingTransactionSelectionActions {
  PendingTransactionActionRows rows;
  bool has_install_action = false;
  bool has_installed_action = false;
  bool install_blocked_by_self_protection = false;
  bool installed_action_blocked_by_self_protection = false;
  bool can_install = false;
  bool can_remove = false;
  bool can_reinstall = false;
  bool install_is_pending = false;
  bool remove_is_pending = false;
  bool reinstall_is_pending = false;
  std::string install_action_nevra;
  std::string installed_action_nevra;
};

struct DisplayedPackageQueryState;

// Resolve actions from the installed snapshot and, when present, the daemon upgrade target.
PendingTransactionActionRows pending_transaction_action_rows_for_selection(const PackageRow &selected,
                                                                           const DaemonUpgradeTarget *upgrade_target,
                                                                           uint64_t upgrade_generation,
                                                                           bool exact_installonly_actions);
PendingTransactionActionRows
pending_transaction_action_rows_for_resolved_selection(const PackageRow &selected,
                                                       const DaemonUpgradeTarget *upgrade_target,
                                                       uint64_t upgrade_generation,
                                                       const InstalledPackageResolution &installed_resolution,
                                                       bool exact_installonly_actions);
PendingTransactionActionRows
pending_transaction_action_rows_for_selection_with_pending(const PackageRow &selected,
                                                           const DaemonUpgradeTarget *upgrade_target,
                                                           uint64_t upgrade_generation,
                                                           bool exact_installonly_actions,
                                                           const std::vector<PendingAction> &actions);
PendingTransactionActionRows pending_transaction_action_rows_for_resolved_selection_with_pending(
    const PackageRow &selected,
    const DaemonUpgradeTarget *upgrade_target,
    uint64_t upgrade_generation,
    const InstalledPackageResolution &installed_resolution,
    bool exact_installonly_actions,
    const std::vector<PendingAction> &actions);

PendingTransactionSelectionActions
pending_transaction_actions_for_selection(const PackageRow &selected,
                                          const DaemonUpgradeTarget *upgrade_target,
                                          uint64_t upgrade_generation,
                                          const DisplayedPackageQueryState &displayed,
                                          const std::vector<PendingAction> &actions);
PendingTransactionSelectionActions
pending_transaction_actions_for_resolved_selection(const PackageRow &selected,
                                                   const DaemonUpgradeTarget *upgrade_target,
                                                   uint64_t upgrade_generation,
                                                   const InstalledPackageResolution &installed_resolution,
                                                   const DisplayedPackageQueryState &displayed,
                                                   const std::vector<PendingAction> &actions);

// Compact and installed views can show an upgrade on the installed row.
// When showing individual available versions, match the exact action target unless it is already marked.
bool pending_transaction_selection_allows_install_action(const PackageRow &selected,
                                                         const PendingTransactionActionRows &rows,
                                                         bool projects_upgrade_actions);

// An installed row can offer the upgrade button even when the mark is shown only on the available update row.
bool pending_transaction_selection_allows_install_button_action(const PackageRow &selected,
                                                                const PendingTransactionActionRows &rows,
                                                                bool allows_installed_upgrade_action);

// A compact update row can also act on the installed version for removal or reinstall.
bool pending_transaction_selection_allows_installed_action(const PackageRow &selected,
                                                           const PendingTransactionActionRows &rows,
                                                           bool compact_view);

// Used when marking listed upgrades. Skip rows that cannot be upgraded or have already been handled.
bool pending_transaction_mark_unique_upgrade_action(std::vector<PendingAction> &actions,
                                                    std::set<std::string> &marked_package_keys,
                                                    const PackageRow &selected,
                                                    const PendingTransactionActionRows &rows,
                                                    bool projects_upgrade_actions);

// The returned pointer refers to an element of actions, or is null if no action matches.
// IMPORTANT: Do not retain it when modifying the vector.
const PendingAction *pending_transaction_find_action(const std::vector<PendingAction> &actions,
                                                     const std::string &nevra);

bool pending_transaction_unmark_action(std::vector<PendingAction> &actions,
                                       const std::string &nevra,
                                       PendingAction::Type type);

// Return false without marking anything if there is no usable install, upgrade or downgrade target.
bool pending_transaction_mark_install_side_action(std::vector<PendingAction> &actions,
                                                  const PendingTransactionActionRows &rows);

// Return false if there is no installed package to remove.
bool pending_transaction_mark_remove_action(std::vector<PendingAction> &actions,
                                            const PendingTransactionActionRows &rows);

// Used when marking listed packages for removal. Keep an existing removal marked.
bool pending_transaction_mark_unique_remove_action(std::vector<PendingAction> &actions,
                                                   const PendingTransactionSelectionActions &selection);

// Return false if there is no installed package to reinstall.
bool pending_transaction_mark_reinstall_action(std::vector<PendingAction> &actions,
                                               const PendingTransactionActionRows &rows);

// Allow normal upgrades here. DNF UI checks the complete transaction preview for unsafe package changes.
bool pending_transaction_install_action_blocked_by_self_protection(const PendingTransactionActionRows &rows,
                                                                   bool self_protected);

bool pending_transaction_activation_should_remove(const PackageRow &selected, const PendingTransactionActionRows &rows);
