// -----------------------------------------------------------------------------
// src/transaction/transaction_request.hpp
// Contains only the requested package actions. The daemon resolves dependencies when building the preview.
// -----------------------------------------------------------------------------
#pragma once

#include "i18n.hpp"

#include <cstddef>
#include <set>
#include <string>
#include <string_view>
#include <vector>

constexpr size_t kTransactionRequestMaxSpecLength = 4096;

struct TransactionRequest {
  bool upgrade_all = false;
  std::vector<std::string> install;
  std::vector<std::string> upgrade;
  std::vector<std::string> downgrade;
  std::vector<std::string> remove;
  std::vector<std::string> reinstall;

  bool empty() const
  {
    return !upgrade_all && install.empty() && upgrade.empty() && downgrade.empty() && remove.empty() &&
        reinstall.empty();
  }

  // Validate the request itself, not the transaction that the daemon will resolve from it.
  bool validate(std::string &error_out) const
  {
    error_out.clear();

    if (empty()) {
      error_out = _("Transaction request is empty.");
      return false;
    }

    // IMPORTANT: Upgrade all is a separate request type and must not include selected packages.
    if (upgrade_all &&
        (!install.empty() || !upgrade.empty() || !downgrade.empty() || !remove.empty() || !reinstall.empty())) {
      error_out = _("Upgrade all cannot be combined with other package actions.");
      return false;
    }

    auto validate_specs = [&](const std::vector<std::string> &specs, const char *kind) {
      std::set<std::string_view> seen;
      for (const auto &spec : specs) {
        if (spec.empty()) {
          error_out = dnfui_i18n_format(_("Transaction request contains an empty %s package spec."), kind);
          return false;
        }
        if (spec.size() > kTransactionRequestMaxSpecLength) {
          error_out = _("Transaction request contains a package spec that is too long.");
          return false;
        }
        if (!seen.insert(spec).second) {
          error_out = dnfui_i18n_format(_("Transaction request contains a duplicate %s package spec."), kind);
          return false;
        }
      }
      return true;
    };

    // Report invalid or repeated specs within an action list before checking for conflicts between lists.
    if (!validate_specs(install, _("install")) || !validate_specs(upgrade, _("upgrade")) ||
        !validate_specs(downgrade, _("downgrade")) || !validate_specs(remove, _("remove")) ||
        !validate_specs(reinstall, _("reinstall"))) {
      return false;
    }

    std::set<std::string_view> requested_specs;
    auto has_conflict = [&](const std::vector<std::string> &specs) {
      for (const auto &spec : specs) {
        if (!requested_specs.insert(spec).second) {
          return true;
        }
      }
      return false;
    };

    if (has_conflict(install) || has_conflict(upgrade) || has_conflict(downgrade) || has_conflict(remove) ||
        has_conflict(reinstall)) {
      error_out = _("Transaction request contains conflicting package actions.");
      return false;
    }

    return true;
  }
};
