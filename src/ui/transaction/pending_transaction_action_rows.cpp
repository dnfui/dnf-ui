// -----------------------------------------------------------------------------
// src/ui/transaction/pending_transaction_action_rows.cpp
// Pending transaction action row resolver
//
// Keeps the package ID rules for upgrade, install, remove, and reinstall in one
// place. This file must not run libdnf queries because it is used while GTK is
// updating buttons and opening context menus.
// -----------------------------------------------------------------------------
#include "ui/transaction/pending_transaction_action_rows.hpp"

#include "ui/package_query/package_query_state.hpp"
#include "upgrade/daemon_upgrade_state.hpp"

#include <string_view>
#include <utility>

namespace {

// -----------------------------------------------------------------------------
// Return the package spec used when asking dnf5daemon to upgrade one installed package.
// -----------------------------------------------------------------------------
std::string
upgrade_transaction_spec(const PackageRow &row)
{
  if (row.arch.empty()) {
    return row.name;
  }

  return row.name + "." + row.arch;
}

// -----------------------------------------------------------------------------
// Escape the last dot so DNF5 reads the spec as a package name.
// -----------------------------------------------------------------------------
std::string
upgrade_name_spec(std::string name)
{
  const auto dot = name.rfind('.');
  if (dot != std::string::npos) {
    name.replace(dot, 1, "[.]");
  }
  return name;
}

// -----------------------------------------------------------------------------
// Remove one pending action by package ID.
// -----------------------------------------------------------------------------
void
remove_pending_action_by_nevra(std::vector<PendingAction> &actions, const std::string &nevra)
{
  for (size_t i = 0; i < actions.size();) {
    if (actions[i].nevra == nevra) {
      actions.erase(actions.begin() + i);
      continue;
    }
    ++i;
  }
}

// -----------------------------------------------------------------------------
// Match pending package identities, including upgrades that can change architecture.
// -----------------------------------------------------------------------------
bool
pending_actions_match_package(const PendingAction &action, const PendingAction &other)
{
  if (action.package_key == other.package_key) {
    return true;
  }

  const auto name = std::string_view(action.package_key).substr(0, action.package_key.find('\n'));
  const auto other_name = std::string_view(other.package_key).substr(0, other.package_key.find('\n'));
  return (!action.upgrade_name.empty() && action.upgrade_name == other_name) ||
      (!other.upgrade_name.empty() && other.upgrade_name == name);
}

// -----------------------------------------------------------------------------
// Remove conflicting pending install, upgrade, or downgrade actions.
// -----------------------------------------------------------------------------
void
remove_pending_install_side_actions(std::vector<PendingAction> &actions,
                                    const PendingAction &action,
                                    bool keep_other_installonly_installs)
{
  if (action.package_key.empty()) {
    return;
  }

  for (size_t i = 0; i < actions.size();) {
    if (actions[i].is_install_side() && pending_actions_match_package(actions[i], action)) {
      if (keep_other_installonly_installs && actions[i].type == PendingAction::INSTALL && actions[i].installonly) {
        ++i;
        continue;
      }
      actions.erase(actions.begin() + i);
      continue;
    }
    ++i;
  }
}

// -----------------------------------------------------------------------------
// Remove conflicting pending remove or reinstall actions.
// -----------------------------------------------------------------------------
void
remove_pending_installed_side_actions(std::vector<PendingAction> &actions, const PendingAction &action)
{
  if (action.package_key.empty()) {
    return;
  }

  for (size_t i = 0; i < actions.size();) {
    if (actions[i].is_installed_side() && pending_actions_match_package(actions[i], action)) {
      actions.erase(actions.begin() + i);
      continue;
    }
    ++i;
  }
}

// -----------------------------------------------------------------------------
// Remove older pending upgrades that were queued before package identity was available.
// -----------------------------------------------------------------------------
void
remove_pending_upgrade_by_transaction_spec(std::vector<PendingAction> &actions, const std::string &transaction_spec)
{
  if (transaction_spec.empty()) {
    return;
  }

  for (size_t i = 0; i < actions.size();) {
    if (actions[i].type == PendingAction::UPGRADE && actions[i].package_key.empty() &&
        actions[i].transaction_spec == transaction_spec) {
      actions.erase(actions.begin() + i);
      continue;
    }
    ++i;
  }
}

// -----------------------------------------------------------------------------
// Return true when the exact installed package represented by this row can be reinstalled.
// -----------------------------------------------------------------------------
bool
resolved_row_exact_reinstall_available(const PackageRow &selected,
                                       const InstalledPackageResolution &installed_resolution)
{
  if (!installed_resolution.has_installed_row) {
    return false;
  }

  if (installed_resolution.exact_installed) {
    return selected.repo_candidate_exact_available ||
        (selected.nevra == installed_resolution.installed_row.nevra &&
         installed_resolution.installed_row.repo_candidate_exact_available);
  }

  return installed_resolution.installed_row.repo_candidate_exact_available;
}

// -----------------------------------------------------------------------------
// Return true when one queued install side action belongs to the resolved row.
// -----------------------------------------------------------------------------
bool
pending_install_side_action_matches_rows(const PendingAction &action,
                                         const PackageRow &selected,
                                         const PendingTransactionActionRows &rows)
{
  if (!action.is_install_side()) {
    return false;
  }

  if (action.nevra == selected.nevra) {
    return true;
  }

  if (rows.has_install_row && action.nevra == rows.install_row.nevra) {
    return true;
  }

  return false;
}

// -----------------------------------------------------------------------------
// Return the queued install side action that should control this row's action meaning.
// -----------------------------------------------------------------------------
const PendingAction *
find_pending_install_side_action(const std::vector<PendingAction> &actions,
                                 const PackageRow &selected,
                                 const PendingTransactionActionRows &rows)
{
  for (const auto &action : actions) {
    if (pending_install_side_action_matches_rows(action, selected, rows)) {
      return &action;
    }
  }

  return nullptr;
}

// -----------------------------------------------------------------------------
// Return true when one queued action matches the requested package ID and type.
// -----------------------------------------------------------------------------
bool
has_pending_action(const std::vector<PendingAction> &actions, const std::string &nevra, PendingAction::Type type)
{
  if (nevra.empty()) {
    return false;
  }

  for (const auto &action : actions) {
    if (action.nevra == nevra && action.type == type) {
      return true;
    }
  }

  return false;
}

// -----------------------------------------------------------------------------
// Return true when the resolved row already represents the queued action type.
// -----------------------------------------------------------------------------
bool
resolved_install_side_action_matches_pending(const PendingTransactionActionRows &rows, const PendingAction &action)
{
  if (!rows.has_install_row) {
    return false;
  }

  if (action.type == PendingAction::INSTALL) {
    return !rows.install_is_upgrade && !rows.install_is_downgrade;
  }

  if (action.type == PendingAction::UPGRADE) {
    return rows.install_is_upgrade;
  }

  if (action.type == PendingAction::DOWNGRADE) {
    return rows.install_is_downgrade;
  }

  return false;
}

// -----------------------------------------------------------------------------
// Preserve the meaning of a queued install side action when the user changes views.
// -----------------------------------------------------------------------------
void
apply_pending_install_side_action(PendingTransactionActionRows &rows,
                                  const PackageRow &selected,
                                  const PendingAction &action)
{
  rows.package_key = action.package_key.empty() ? rows.package_key : action.package_key;
  rows.has_install_row = true;
  rows.install_action_from_pending = true;
  rows.install_is_upgrade = action.type == PendingAction::UPGRADE;
  rows.install_is_downgrade = action.type == PendingAction::DOWNGRADE;
  rows.upgrade_spec = rows.install_is_upgrade ? action.transaction_spec : "";
  rows.upgrade_name = action.upgrade_name;

  if (selected.nevra == action.nevra) {
    rows.install_row = selected;
  } else {
    rows.install_row.nevra = action.nevra;
    rows.install_row.name = selected.name;
    rows.install_row.arch = selected.arch;
    rows.install_row.installonly = action.installonly;
  }
}

} // namespace

// -----------------------------------------------------------------------------
// Resolve package IDs for action buttons without running libdnf queries.
// -----------------------------------------------------------------------------
PendingTransactionActionRows
pending_transaction_action_rows_for_resolved_selection(const PackageRow &selected,
                                                       const DaemonUpgradeTarget *upgrade_target,
                                                       uint64_t upgrade_generation,
                                                       const InstalledPackageResolution &installed_resolution,
                                                       bool exact_installonly_actions)
{
  PendingTransactionActionRows rows;
  rows.state = upgrade_target ? PackageInstallState::UPGRADEABLE : installed_resolution.state;
  rows.install_is_upgrade = rows.state == PackageInstallState::UPGRADEABLE;
  rows.install_is_downgrade = rows.state == PackageInstallState::DOWNGRADEABLE;
  rows.package_key = selected.name_arch_key();
  rows.install_row = selected;
  rows.installed_row = selected;
  rows.has_installed_row = installed_resolution.exact_installed;
  rows.self_protected = installed_resolution.exact_installed && installed_resolution.self_protected;
  if (!installed_resolution.exact_installed && installed_resolution.has_installed_row) {
    rows.has_installed_row = true;
    rows.installed_row = installed_resolution.installed_row;
    rows.self_protected = installed_resolution.self_protected;
  }

  if (exact_installonly_actions && selected.installonly && !installed_resolution.exact_installed && !upgrade_target) {
    rows.install_is_upgrade = false;
    rows.install_is_downgrade = false;
    rows.has_install_row = true;
    rows.install_row = selected;
    rows.exact_reinstall_available = false;
    return rows;
  }

  if (exact_installonly_actions && selected.installonly && installed_resolution.exact_installed && !upgrade_target) {
    rows.install_is_upgrade = false;
    rows.install_is_downgrade = false;
    rows.has_install_row = false;
    rows.exact_reinstall_available = resolved_row_exact_reinstall_available(selected, installed_resolution);
    return rows;
  }

  // Upgrade actions need the available package ID, not always the visible row ID.
  if (rows.install_is_upgrade) {
    if (upgrade_target) {
      rows.has_install_row = DaemonUpgradeState::instance().is_current_target(*upgrade_target, upgrade_generation);
      rows.install_row.nevra = upgrade_target->nevra.empty() ? selected.nevra : upgrade_target->nevra;
      rows.upgrade_spec = upgrade_target->upgrade_spec();
      // DNF5 needs an unqualified name to upgrade across architectures.
      // Keep the architecture for ordinary upgrades to avoid selecting other multilib packages.
      if (!installed_resolution.has_installed_row && installed_resolution.has_installed_name) {
        rows.upgrade_name = upgrade_target->name;
        rows.upgrade_spec = upgrade_name_spec(rows.upgrade_name);
      }
      rows.has_installed_row = installed_resolution.has_installed_row;
      rows.self_protected = rows.has_installed_row && installed_resolution.self_protected;
      rows.exact_reinstall_available = resolved_row_exact_reinstall_available(selected, installed_resolution);
      return rows;
    }

    if (installed_resolution.exact_installed) {
      // Installed-list rows store the matching available upgrade package ID when the backend annotates them.
      const auto *candidate = selected.repo_candidate.get();
      rows.has_install_row = candidate && !candidate->nevra.empty() && candidate->is_newest_available;
      rows.install_row.nevra = candidate ? candidate->nevra : std::string();
    } else {
      // Available update rows are already repository package rows.
      // Only the newest available row can use the upgrade action.
      rows.has_install_row = selected.is_newest_available;
      rows.has_installed_row = installed_resolution.has_installed_row;
      rows.self_protected = rows.has_installed_row && installed_resolution.self_protected;
    }
    rows.upgrade_spec = upgrade_transaction_spec(rows.has_installed_row ? rows.installed_row : selected);
    rows.exact_reinstall_available = resolved_row_exact_reinstall_available(selected, installed_resolution);
    return rows;
  }

  // Older available rows can be marked as a downgrade to that exact package ID.
  if (rows.install_is_downgrade) {
    rows.has_install_row = true;
    rows.exact_reinstall_available = resolved_row_exact_reinstall_available(selected, installed_resolution);
    return rows;
  }

  // Plain available packages can only be installed.
  if (rows.state == PackageInstallState::AVAILABLE) {
    rows.has_install_row = true;
  }

  // Reinstall needs the exact installed package to still be available from repositories.
  rows.exact_reinstall_available = resolved_row_exact_reinstall_available(selected, installed_resolution);

  return rows;
}

PendingTransactionActionRows
pending_transaction_action_rows_for_selection(const PackageRow &selected,
                                              const DaemonUpgradeTarget *upgrade_target,
                                              uint64_t upgrade_generation,
                                              bool exact_installonly_actions)
{
  InstalledPackageResolution installed_resolution = dnf_backend_resolve_installed_package(selected);
  return pending_transaction_action_rows_for_resolved_selection(
      selected, upgrade_target, upgrade_generation, installed_resolution, exact_installonly_actions);
}

PendingTransactionActionRows
pending_transaction_action_rows_for_resolved_selection_with_pending(
    const PackageRow &selected,
    const DaemonUpgradeTarget *upgrade_target,
    uint64_t upgrade_generation,
    const InstalledPackageResolution &installed_resolution,
    bool exact_installonly_actions,
    const std::vector<PendingAction> &actions)
{
  PendingTransactionActionRows rows = pending_transaction_action_rows_for_resolved_selection(
      selected, upgrade_target, upgrade_generation, installed_resolution, exact_installonly_actions);

  const PendingAction *pending_action = find_pending_install_side_action(actions, selected, rows);
  if (pending_action && !resolved_install_side_action_matches_pending(rows, *pending_action)) {
    apply_pending_install_side_action(rows, selected, *pending_action);
  }

  return rows;
}

PendingTransactionActionRows
pending_transaction_action_rows_for_selection_with_pending(const PackageRow &selected,
                                                           const DaemonUpgradeTarget *upgrade_target,
                                                           uint64_t upgrade_generation,
                                                           bool exact_installonly_actions,
                                                           const std::vector<PendingAction> &actions)
{
  InstalledPackageResolution installed_resolution = dnf_backend_resolve_installed_package(selected);
  return pending_transaction_action_rows_for_resolved_selection_with_pending(
      selected, upgrade_target, upgrade_generation, installed_resolution, exact_installonly_actions, actions);
}

// -----------------------------------------------------------------------------
// Resolve which package actions the visible row can use in the current table view.
// -----------------------------------------------------------------------------
PendingTransactionSelectionActions
pending_transaction_actions_for_resolved_selection(const PackageRow &selected,
                                                   const DaemonUpgradeTarget *upgrade_target,
                                                   uint64_t upgrade_generation,
                                                   const InstalledPackageResolution &installed_resolution,
                                                   const DisplayedPackageQueryState &displayed,
                                                   const std::vector<PendingAction> &actions)
{
  PendingTransactionSelectionActions result;

  // Pending is a review view. Removing a mark does not require the package to be available.
  if (displayed.kind == DisplayedPackageQueryKind::LIST_PENDING) {
    result.rows.state = installed_resolution.state;
    const PendingAction *action = pending_transaction_find_action(actions, selected.nevra);
    if (!action) {
      return result;
    }

    result.rows.install_is_upgrade = action->type == PendingAction::UPGRADE;
    result.rows.install_is_downgrade = action->type == PendingAction::DOWNGRADE;
    result.install_is_pending = action->is_install_side();
    result.remove_is_pending = action->type == PendingAction::REMOVE;
    result.reinstall_is_pending = action->type == PendingAction::REINSTALL;
    result.can_install = result.install_is_pending;
    result.has_install_action = result.install_is_pending;
    result.can_remove = result.remove_is_pending;
    result.can_reinstall = result.reinstall_is_pending;
    result.has_installed_action = action->is_installed_side();
    result.install_action_nevra = result.has_install_action ? action->nevra : "";
    result.installed_action_nevra = result.has_installed_action ? action->nevra : "";
    return result;
  }

  const bool exact_installonly_actions = displayed_package_query_uses_exact_installonly_actions(displayed);
  result.rows = pending_transaction_action_rows_for_resolved_selection_with_pending(
      selected, upgrade_target, upgrade_generation, installed_resolution, exact_installonly_actions, actions);

  const bool compact_view = displayed_package_query_uses_compact_rows(displayed);
  const bool allows_installed_upgrade_action = displayed_package_query_allows_installed_upgrade_action(displayed);

  result.has_install_action = pending_transaction_selection_allows_install_button_action(
      selected, result.rows, allows_installed_upgrade_action);
  result.has_installed_action =
      pending_transaction_selection_allows_installed_action(selected, result.rows, compact_view);
  result.install_blocked_by_self_protection =
      pending_transaction_install_action_blocked_by_self_protection(result.rows, result.rows.self_protected);
  result.installed_action_blocked_by_self_protection = result.rows.self_protected;
  result.can_install = result.has_install_action && !result.install_blocked_by_self_protection;
  result.can_remove = result.has_installed_action && !result.installed_action_blocked_by_self_protection;
  result.can_reinstall = result.can_remove && result.rows.exact_reinstall_available;
  result.install_action_nevra = result.has_install_action ? result.rows.install_row.nevra : "";
  result.installed_action_nevra = result.has_installed_action ? result.rows.installed_row.nevra : "";

  result.install_is_pending = has_pending_action(actions, result.install_action_nevra, PendingAction::INSTALL) ||
      has_pending_action(actions, result.install_action_nevra, PendingAction::UPGRADE) ||
      has_pending_action(actions, result.install_action_nevra, PendingAction::DOWNGRADE);
  result.remove_is_pending = has_pending_action(actions, result.installed_action_nevra, PendingAction::REMOVE);
  result.reinstall_is_pending = has_pending_action(actions, result.installed_action_nevra, PendingAction::REINSTALL);

  return result;
}

PendingTransactionSelectionActions
pending_transaction_actions_for_selection(const PackageRow &selected,
                                          const DaemonUpgradeTarget *upgrade_target,
                                          uint64_t upgrade_generation,
                                          const DisplayedPackageQueryState &displayed,
                                          const std::vector<PendingAction> &actions)
{
  InstalledPackageResolution installed_resolution = dnf_backend_resolve_installed_package(selected);
  return pending_transaction_actions_for_resolved_selection(
      selected, upgrade_target, upgrade_generation, installed_resolution, displayed, actions);
}

// -----------------------------------------------------------------------------
// Return true when the selected row may use its install, upgrade, or downgrade action.
// -----------------------------------------------------------------------------
bool
pending_transaction_selection_allows_install_action(const PackageRow &selected,
                                                    const PendingTransactionActionRows &rows,
                                                    bool projects_upgrade_actions)
{
  if (!rows.has_install_row) {
    return false;
  }

  if (rows.install_action_from_pending) {
    return true;
  }

  if (selected.nevra == rows.install_row.nevra) {
    return true;
  }

  return projects_upgrade_actions && rows.install_is_upgrade;
}

// -----------------------------------------------------------------------------
// Return true when the selected row may use its install, upgrade, or downgrade button action.
// -----------------------------------------------------------------------------
bool
pending_transaction_selection_allows_install_button_action(const PackageRow &selected,
                                                           const PendingTransactionActionRows &rows,
                                                           bool allows_installed_upgrade_action)
{
  if (!rows.has_install_row) {
    return false;
  }

  if (rows.install_action_from_pending) {
    return true;
  }

  if (selected.nevra == rows.install_row.nevra) {
    return true;
  }

  return allows_installed_upgrade_action && rows.install_is_upgrade && rows.has_installed_row &&
      selected.nevra == rows.installed_row.nevra;
}

// -----------------------------------------------------------------------------
// Return true when the selected row may modify its installed package.
// -----------------------------------------------------------------------------
bool
pending_transaction_selection_allows_installed_action(const PackageRow &selected,
                                                      const PendingTransactionActionRows &rows,
                                                      bool compact_view)
{
  if (!rows.has_installed_row) {
    return false;
  }

  if (selected.nevra == rows.installed_row.nevra) {
    return true;
  }

  return compact_view && rows.install_is_upgrade;
}

// -----------------------------------------------------------------------------
// Find the marked action with this exact package identity.
// -----------------------------------------------------------------------------
const PendingAction *
pending_transaction_find_action(const std::vector<PendingAction> &actions, const std::string &nevra)
{
  for (const auto &action : actions) {
    if (action.nevra == nevra) {
      return &action;
    }
  }
  return nullptr;
}

// -----------------------------------------------------------------------------
// Remove a pending action if the package ID and action type match.
// -----------------------------------------------------------------------------
bool
pending_transaction_unmark_action(std::vector<PendingAction> &actions,
                                  const std::string &nevra,
                                  PendingAction::Type type)
{
  for (auto it = actions.begin(); it != actions.end(); ++it) {
    if (it->nevra == nevra) {
      if (it->type != type) {
        return false;
      }
      actions.erase(it);
      return true;
    }
  }
  return false;
}

// -----------------------------------------------------------------------------
// Add or replace one pending install, upgrade, or downgrade action from resolved rows.
// -----------------------------------------------------------------------------
bool
pending_transaction_mark_install_side_action(std::vector<PendingAction> &actions,
                                             const PendingTransactionActionRows &action_rows)
{
  if (!action_rows.has_install_row) {
    return false;
  }

  const PendingAction::Type action_type = action_rows.install_action_type();
  const std::string &transaction_spec =
      action_type == PendingAction::UPGRADE ? action_rows.upgrade_spec : action_rows.install_row.nevra;

  if (transaction_spec.empty()) {
    return false;
  }

  const bool keep_other_installonly_installs =
      action_type == PendingAction::INSTALL && action_rows.install_row.installonly;

  PendingAction action { action_type,
                         action_rows.install_row.nevra,
                         transaction_spec,
                         action_rows.package_key,
                         keep_other_installonly_installs,
                         action_rows.upgrade_name };

  remove_pending_install_side_actions(actions, action, keep_other_installonly_installs);
  remove_pending_installed_side_actions(actions, action);
  if (action_type == PendingAction::UPGRADE) {
    remove_pending_upgrade_by_transaction_spec(actions, transaction_spec);
  }
  remove_pending_action_by_nevra(actions, action_rows.install_row.nevra);
  if (action_rows.has_installed_row) {
    remove_pending_action_by_nevra(actions, action_rows.installed_row.nevra);
  }

  actions.push_back(std::move(action));
  return true;
}

// -----------------------------------------------------------------------------
// Add or replace one pending remove or reinstall action from resolved rows.
// -----------------------------------------------------------------------------
static bool
pending_transaction_mark_installed_side_action(std::vector<PendingAction> &actions,
                                               const PendingTransactionActionRows &action_rows,
                                               PendingAction::Type action_type)
{
  if (!action_rows.has_installed_row) {
    return false;
  }

  PendingAction action {
    action_type, action_rows.installed_row.nevra, action_rows.installed_row.nevra, action_rows.package_key
  };
  remove_pending_install_side_actions(actions, action, false);
  remove_pending_action_by_nevra(actions, action_rows.installed_row.nevra);
  actions.push_back(std::move(action));
  return true;
}

// -----------------------------------------------------------------------------
// Add or replace one pending remove action from resolved rows.
// -----------------------------------------------------------------------------
bool
pending_transaction_mark_remove_action(std::vector<PendingAction> &actions,
                                       const PendingTransactionActionRows &action_rows)
{
  return pending_transaction_mark_installed_side_action(actions, action_rows, PendingAction::REMOVE);
}

// -----------------------------------------------------------------------------
// Mark a removable package once without toggling an existing removal.
// -----------------------------------------------------------------------------
bool
pending_transaction_mark_unique_remove_action(std::vector<PendingAction> &actions,
                                              const PendingTransactionSelectionActions &selection)
{
  if (!selection.can_remove || selection.remove_is_pending) {
    return false;
  }
  return pending_transaction_mark_remove_action(actions, selection.rows);
}

// -----------------------------------------------------------------------------
// Add or replace one pending reinstall action from resolved rows.
// -----------------------------------------------------------------------------
bool
pending_transaction_mark_reinstall_action(std::vector<PendingAction> &actions,
                                          const PendingTransactionActionRows &action_rows)
{
  return pending_transaction_mark_installed_side_action(actions, action_rows, PendingAction::REINSTALL);
}

// -----------------------------------------------------------------------------
// Add or replace one pending upgrade unless this package identity was already handled.
// -----------------------------------------------------------------------------
bool
pending_transaction_mark_unique_upgrade_action(std::vector<PendingAction> &actions,
                                               std::set<std::string> &marked_package_keys,
                                               const PackageRow &selected,
                                               const PendingTransactionActionRows &action_rows,
                                               bool projects_upgrade_actions)
{
  const bool exact_installonly_update = action_rows.state == PackageInstallState::UPGRADEABLE &&
      action_rows.has_install_row && action_rows.install_row.installonly && selected.is_newest_available &&
      selected.nevra == action_rows.install_row.nevra;

  if ((!action_rows.install_is_upgrade && !exact_installonly_update) || action_rows.package_key.empty()) {
    return false;
  }

  if (!pending_transaction_selection_allows_install_action(selected, action_rows, projects_upgrade_actions)) {
    return false;
  }

  // A name-only upgrade already covers every architecture of the package.
  if (marked_package_keys.count(action_rows.package_key) > 0 || marked_package_keys.count(selected.name) > 0) {
    return false;
  }

  if (!pending_transaction_mark_install_side_action(actions, action_rows)) {
    return false;
  }

  if (action_rows.upgrade_name.empty()) {
    marked_package_keys.insert(action_rows.package_key);
  } else {
    const std::string prefix = action_rows.upgrade_name + '\n';
    auto it = marked_package_keys.lower_bound(prefix);
    while (it != marked_package_keys.end() && it->starts_with(prefix)) {
      it = marked_package_keys.erase(it);
    }
    marked_package_keys.insert(action_rows.upgrade_name);
  }
  return true;
}

// -----------------------------------------------------------------------------
// Return true when self-protection should block the install button path.
// A normal upgrade is allowed because dnf5daemon still resolves the final preview.
// -----------------------------------------------------------------------------
bool
pending_transaction_install_action_blocked_by_self_protection(const PendingTransactionActionRows &rows,
                                                              bool self_protected)
{
  return self_protected && !rows.install_is_upgrade;
}

// -----------------------------------------------------------------------------
// Return true when activating this visible row should use the remove action.
// -----------------------------------------------------------------------------
bool
pending_transaction_activation_should_remove(const PackageRow &selected, const PendingTransactionActionRows &rows)
{
  return rows.has_installed_row && selected.nevra == rows.installed_row.nevra && !rows.install_is_upgrade;
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
