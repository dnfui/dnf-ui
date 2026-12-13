// -----------------------------------------------------------------------------
// pending_transaction_request.cpp
// Pending transaction request helpers
// Keeps transaction request construction and validation separate from GTK pending action callbacks.
// -----------------------------------------------------------------------------
#include "ui/transaction/pending_transaction_request.hpp"

#include "dnf_backend/base_manager.hpp"
#include "dnf_backend/dnf_backend.hpp"
#include "i18n.hpp"

#include <exception>
#include <map>
#include <utility>

namespace {

struct PendingRequestBaseDropGuard {
  ~PendingRequestBaseDropGuard()
  {
    BaseManager::instance().drop_cached_base();
  }
};

}

static bool
build_pending_transaction_specs(const std::vector<PendingAction> &actions,
                                TransactionRequest &request,
                                std::string &error_out)
{
  error_out.clear();

  enum class IdentityKind { INSTALL_SIDE, INSTALLONLY_INSTALL, INSTALLED_SIDE };
  std::map<std::string, IdentityKind> identity_kinds;

  for (const auto &action : actions) {
    if (!action.is_install_side() && !action.is_installed_side()) {
      error_out = _("Unknown pending package action.");
      return false;
    }

    if (action.transaction_spec.empty()) {
      error_out = _("Pending package action is missing its transaction spec.");
      return false;
    }

    if (action.package_key.empty()) {
      error_out = _("Pending package action is missing its package identity.");
      return false;
    }

    IdentityKind kind = IdentityKind::INSTALLED_SIDE;
    if (action.type == PendingAction::INSTALL && action.installonly && action.nevra == action.transaction_spec) {
      kind = IdentityKind::INSTALLONLY_INSTALL;
    } else if (action.is_install_side()) {
      kind = IdentityKind::INSTALL_SIDE;
    }

    // Several versions of an installonly package may be selected for exact installation.
    // Removal and reinstall actions may also refer to different installed versions of the same package.
    // Do not mix these groups or allow other repeated package identities.
    const auto [entry, inserted] = identity_kinds.try_emplace(action.package_key, kind);
    if (!inserted) {
      if (entry->second != kind || kind == IdentityKind::INSTALL_SIDE) {
        error_out = _("Pending package actions contain conflicting package identities.");
        return false;
      }
    }

    switch (action.type) {
    case PendingAction::INSTALL:
      request.install.push_back(action.transaction_spec);
      break;
    case PendingAction::UPGRADE:
      request.upgrade.push_back(action.transaction_spec);
      break;
    case PendingAction::DOWNGRADE:
      request.downgrade.push_back(action.transaction_spec);
      break;
    case PendingAction::REMOVE:
      request.remove.push_back(action.transaction_spec);
      break;
    case PendingAction::REINSTALL:
      request.reinstall.push_back(action.transaction_spec);
      break;
    default:
      return false;
    }
  }

  return true;
}

bool
pending_transaction_build_request(const std::vector<PendingAction> &actions,
                                  TransactionRequest &request,
                                  std::string &error_out)
{
  request = {};

  // IMPORTANT: Build separately so an invalid pending action cannot leave a partial request in the output.
  TransactionRequest built_request;
  if (!build_pending_transaction_specs(actions, built_request, error_out)) {
    return false;
  }

  request = std::move(built_request);
  return true;
}

bool
pending_transaction_validate_request(const TransactionRequest &request, std::string &error_out)
{
  const bool needs_direct_validation =
      !request.downgrade.empty() || !request.remove.empty() || !request.reinstall.empty();
  if (!needs_direct_validation) {
    // Install and upgrade requests are validated by dnf5daemon preview resolution.
    return true;
  }

  PendingRequestBaseDropGuard base_drop_guard;

  // IMPORTANT: Check again before preview rather than relying on button state or package data from when the action was
  // marked.
  try {
    for (const auto &spec : request.downgrade) {
      if (dnf_backend_is_self_protected_transaction_spec(spec)) {
        error_out = _("DNF UI cannot downgrade the package that owns the running application while it is running.");
        return false;
      }
    }

    for (const auto &spec : request.remove) {
      if (dnf_backend_is_self_protected_transaction_spec(spec)) {
        error_out = _("DNF UI cannot remove the package that owns the running application. Close DNF UI and remove it "
                      "from another tool.");
        return false;
      }
    }

    for (const auto &spec : request.reinstall) {
      if (dnf_backend_is_self_protected_transaction_spec(spec)) {
        error_out = _("DNF UI cannot reinstall the package that owns the running application while it is running.");
        return false;
      }
    }
  } catch (const std::exception &e) {
    error_out = e.what();
    return false;
  } catch (...) {
    error_out = _("Could not verify whether the transaction modifies DNF UI itself.");
    return false;
  }

  return true;
}
