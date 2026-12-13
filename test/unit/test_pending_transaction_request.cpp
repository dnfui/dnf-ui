// SPDX-License-Identifier: MIT
// Convert marked UI actions to daemon transaction requests and validate direct changes to DNF UI itself.
#include <catch2/catch_test_macros.hpp>

#include "dnf_backend/dnf_backend.hpp"
#include "test_utils.hpp"
#include "transaction/transaction_request.hpp"
#include "ui/transaction/pending_transaction_request.hpp"

#include <string>
#include <vector>

// Use the daemon transaction spec rather than the displayed package NEVRA.
TEST_CASE("Pending transaction request builder splits actions by operation type")
{
  std::vector<PendingAction> actions = {
    { PendingAction::INSTALL, "demo-install-1-1.x86_64", "demo-install-1-1.x86_64", "demo-install\nx86_64" },
    { PendingAction::UPGRADE, "demo-upgrade-2-1.x86_64", "demo.x86_64", "demo\nx86_64" },
    { PendingAction::DOWNGRADE, "demo-downgrade-1-1.x86_64", "demo-downgrade-1-1.x86_64", "demo-downgrade\nx86_64" },
    { PendingAction::REMOVE, "demo-remove-1-1.x86_64", "demo-remove-1-1.x86_64", "demo-remove\nx86_64" },
    { PendingAction::REINSTALL, "demo-reinstall-1-1.x86_64", "demo-reinstall-1-1.x86_64", "demo-reinstall\nx86_64" },
    { PendingAction::INSTALL,
      "demo-install-libs-1-1.x86_64",
      "demo-install-libs-1-1.x86_64",
      "demo-install-libs\nx86_64" },
  };

  TransactionRequest request;
  std::string error;

  REQUIRE(pending_transaction_build_request(actions, request, error));
  REQUIRE(error.empty());

  REQUIRE(request.install ==
          std::vector<std::string> {
              "demo-install-1-1.x86_64",
              "demo-install-libs-1-1.x86_64",
          });
  REQUIRE(request.upgrade ==
          std::vector<std::string> {
              "demo.x86_64",
          });
  REQUIRE(request.downgrade ==
          std::vector<std::string> {
              "demo-downgrade-1-1.x86_64",
          });
  REQUIRE(request.remove ==
          std::vector<std::string> {
              "demo-remove-1-1.x86_64",
          });
  REQUIRE(request.reinstall ==
          std::vector<std::string> {
              "demo-reinstall-1-1.x86_64",
          });
}

TEST_CASE("Pending transaction request builder clears stale request data")
{
  TransactionRequest request;
  request.upgrade_all = true;
  request.install.push_back("old-install");
  request.upgrade.push_back("old-upgrade");
  request.downgrade.push_back("old-downgrade");
  request.remove.push_back("old-remove");
  request.reinstall.push_back("old-reinstall");
  std::string error;

  std::vector<PendingAction> actions = {
    { PendingAction::REMOVE, "demo-remove-1-1.x86_64", "demo-remove-1-1.x86_64", "demo-remove\nx86_64" },
  };

  REQUIRE(pending_transaction_build_request(actions, request, error));
  REQUIRE(error.empty());

  REQUIRE_FALSE(request.upgrade_all);
  REQUIRE(request.install.empty());
  REQUIRE(request.upgrade.empty());
  REQUIRE(request.downgrade.empty());
  REQUIRE(request.remove ==
          std::vector<std::string> {
              "demo-remove-1-1.x86_64",
          });
  REQUIRE(request.reinstall.empty());
}

// IMPORTANT: Reject unknown actions without leaving a partially built request.
TEST_CASE("Pending transaction request builder rejects unknown action types")
{
  std::vector<PendingAction> actions = {
    { PendingAction::INSTALL, "demo-install-1-1.x86_64", "demo-install-1-1.x86_64", "demo-install\nx86_64" },
    { static_cast<PendingAction::Type>(999),
      "demo-unknown-1-1.x86_64",
      "demo-unknown-1-1.x86_64",
      "demo-unknown\nx86_64" },
  };

  TransactionRequest request;
  std::string error;

  REQUIRE_FALSE(pending_transaction_build_request(actions, request, error));
  REQUIRE_FALSE(error.empty());
  REQUIRE(request.install.empty());
  REQUIRE(request.upgrade.empty());
  REQUIRE(request.downgrade.empty());
  REQUIRE(request.remove.empty());
  REQUIRE(request.reinstall.empty());
}

TEST_CASE("Pending transaction request builder rejects missing transaction specs")
{
  std::vector<PendingAction> actions = {
    { PendingAction::INSTALL, "demo-install-1-1.x86_64", "", "demo-install\nx86_64" },
  };

  TransactionRequest request;
  std::string error;

  REQUIRE_FALSE(pending_transaction_build_request(actions, request, error));
  REQUIRE_FALSE(error.empty());
  REQUIRE(request.install.empty());
  REQUIRE(request.upgrade.empty());
  REQUIRE(request.downgrade.empty());
  REQUIRE(request.remove.empty());
  REQUIRE(request.reinstall.empty());
}

TEST_CASE("Pending transaction request builder rejects missing downgrade transaction specs")
{
  std::vector<PendingAction> actions = {
    { PendingAction::DOWNGRADE, "demo-downgrade-1-1.x86_64", "", "demo-downgrade\nx86_64" },
  };

  TransactionRequest request;
  std::string error;

  REQUIRE_FALSE(pending_transaction_build_request(actions, request, error));
  REQUIRE_FALSE(error.empty());
  REQUIRE(request.install.empty());
  REQUIRE(request.upgrade.empty());
  REQUIRE(request.downgrade.empty());
  REQUIRE(request.remove.empty());
  REQUIRE(request.reinstall.empty());
}

TEST_CASE("Pending transaction request builder rejects missing package identities")
{
  std::vector<PendingAction> actions = {
    { PendingAction::INSTALL, "demo-install-1-1.x86_64", "demo-install-1-1.x86_64" },
  };

  TransactionRequest request;
  std::string error;

  REQUIRE_FALSE(pending_transaction_build_request(actions, request, error));
  REQUIRE_FALSE(error.empty());
  REQUIRE(request.install.empty());
  REQUIRE(request.upgrade.empty());
  REQUIRE(request.downgrade.empty());
  REQUIRE(request.remove.empty());
  REQUIRE(request.reinstall.empty());
}

// Conflicting actions can target different versions of the same package identity.
TEST_CASE("Pending transaction request builder rejects package identity conflicts")
{
  {
    std::vector<PendingAction> actions = {
      { PendingAction::DOWNGRADE, "demo-1.0-1.x86_64", "demo-1.0-1.x86_64", "demo\nx86_64" },
      { PendingAction::REMOVE, "demo-2.0-1.x86_64", "demo-2.0-1.x86_64", "demo\nx86_64" },
    };

    TransactionRequest request;
    request.upgrade_all = true;
    request.install.push_back("old-install");
    std::string error;

    REQUIRE_FALSE(pending_transaction_build_request(actions, request, error));
    REQUIRE_FALSE(error.empty());
    REQUIRE(request.empty());
  }

  {
    std::vector<PendingAction> actions = {
      { PendingAction::DOWNGRADE, "demo-1.0-1.x86_64", "demo-1.0-1.x86_64", "demo\nx86_64" },
      { PendingAction::DOWNGRADE, "demo-1.5-1.x86_64", "demo-1.5-1.x86_64", "demo\nx86_64" },
    };

    TransactionRequest request;
    std::string error;

    REQUIRE_FALSE(pending_transaction_build_request(actions, request, error));
    REQUIRE_FALSE(error.empty());
    REQUIRE(request.downgrade.empty());
  }
}

// Installonly packages may have several versions selected for exact installation.
TEST_CASE("Pending transaction request builder accepts multiple installonly installs")
{
  std::vector<PendingAction> actions = {
    { PendingAction::INSTALL,
      "installonly-demo-1.0-1.x86_64",
      "installonly-demo-1.0-1.x86_64",
      "installonly-demo\nx86_64",
      true },
    { PendingAction::INSTALL,
      "installonly-demo-2.0-1.x86_64",
      "installonly-demo-2.0-1.x86_64",
      "installonly-demo\nx86_64",
      true },
  };

  TransactionRequest request;
  std::string error;

  REQUIRE(pending_transaction_build_request(actions, request, error));
  REQUIRE(error.empty());
  REQUIRE(request.install ==
          std::vector<std::string> {
              "installonly-demo-1.0-1.x86_64",
              "installonly-demo-2.0-1.x86_64",
          });
}

// The exception for multiple exact installonly installs does not allow mixing installs with removals.
TEST_CASE("Pending transaction request builder rejects mixed installonly identity conflicts")
{
  std::vector<PendingAction> actions = {
    { PendingAction::INSTALL,
      "installonly-demo-2.0-1.x86_64",
      "installonly-demo-2.0-1.x86_64",
      "installonly-demo\nx86_64",
      true },
    { PendingAction::REMOVE,
      "installonly-demo-1.0-1.x86_64",
      "installonly-demo-1.0-1.x86_64",
      "installonly-demo\nx86_64" },
  };

  TransactionRequest request;
  std::string error;

  REQUIRE_FALSE(pending_transaction_build_request(actions, request, error));
  REQUIRE_FALSE(error.empty());
  REQUIRE(request.install.empty());
  REQUIRE(request.remove.empty());
}

// Exact installonly installs must not share an identity with ordinary install-side actions, in either order.
TEST_CASE("Pending transaction request builder rejects ordinary and installonly identity conflicts")
{
  PendingAction exact_install {
    PendingAction::INSTALL, "demo-2.0-1.x86_64", "demo-2.0-1.x86_64", "demo\nx86_64", true
  };
  PendingAction upgrade { PendingAction::UPGRADE, "demo-3.0-1.x86_64", "demo.x86_64", "demo\nx86_64" };
  PendingAction name_install { PendingAction::INSTALL, "demo-3.0-1.x86_64", "demo.x86_64", "demo\nx86_64", true };

  TransactionRequest request;
  std::string error;

  REQUIRE_FALSE(pending_transaction_build_request({ exact_install, upgrade }, request, error));
  REQUIRE_FALSE(error.empty());
  REQUIRE(request.empty());

  REQUIRE_FALSE(pending_transaction_build_request({ upgrade, exact_install }, request, error));
  REQUIRE_FALSE(error.empty());
  REQUIRE(request.empty());

  REQUIRE_FALSE(pending_transaction_build_request({ exact_install, name_install }, request, error));
  REQUIRE_FALSE(error.empty());
  REQUIRE(request.empty());

  REQUIRE_FALSE(pending_transaction_build_request({ name_install, exact_install }, request, error));
  REQUIRE_FALSE(error.empty());
  REQUIRE(request.empty());
}

// Removal and reinstall actions may target different installed versions of the same package.
TEST_CASE("Pending transaction request builder accepts multiple installed-side actions")
{
  std::vector<PendingAction> actions = {
    { PendingAction::REMOVE, "demo-1.0-1.x86_64", "demo-1.0-1.x86_64", "demo\nx86_64" },
    { PendingAction::REINSTALL, "demo-2.0-1.x86_64", "demo-2.0-1.x86_64", "demo\nx86_64" },
    { PendingAction::REMOVE, "demo-3.0-1.x86_64", "demo-3.0-1.x86_64", "demo\nx86_64" },
  };

  TransactionRequest request;
  std::string error;

  REQUIRE(pending_transaction_build_request(actions, request, error));
  REQUIRE(error.empty());
  REQUIRE(request.remove == std::vector<std::string> { "demo-1.0-1.x86_64", "demo-3.0-1.x86_64" });
  REQUIRE(request.reinstall == std::vector<std::string> { "demo-2.0-1.x86_64" });
}

TEST_CASE("Pending transaction request builder accepts different architecture downgrades")
{
  std::vector<PendingAction> actions = {
    { PendingAction::DOWNGRADE, "demo-1.0-1.x86_64", "demo-1.0-1.x86_64", "demo\nx86_64" },
    { PendingAction::DOWNGRADE, "demo-1.0-1.i686", "demo-1.0-1.i686", "demo\ni686" },
  };

  TransactionRequest request;
  std::string error;

  REQUIRE(pending_transaction_build_request(actions, request, error));
  REQUIRE(error.empty());
  REQUIRE(request.downgrade ==
          std::vector<std::string> {
              "demo-1.0-1.x86_64",
              "demo-1.0-1.i686",
          });
}

TEST_CASE("Pending transaction request validation accepts non protected requests")
{
  TransactionRequest request;
  request.install.push_back("demo-install-1-1.x86_64");
  request.upgrade.push_back("demo-upgrade-1-1.x86_64");
  request.downgrade.push_back("demo-downgrade-1-1.x86_64");
  request.remove.push_back("demo-remove-1-1.x86_64");
  request.reinstall.push_back("demo-reinstall-1-1.x86_64");
  std::string error;

  REQUIRE(pending_transaction_validate_request(request, error));
  REQUIRE(error.empty());
}

// Leave install and upgrade validation to the daemon preview rather than rejecting these requests locally.
TEST_CASE("Pending transaction request validation allows protected install and upgrade specs")
{
  reset_backend_globals();
  ScopedEnvVar protected_name("DNFUI_TEST_SELF_PROTECTED_PACKAGE_NAME", "dnf-ui");

  TransactionRequest request;
  request.install.push_back("dnf-ui");
  request.upgrade.push_back("dnf-ui-0.2.3-1.fc44.x86_64");
  std::string error;

  REQUIRE(pending_transaction_validate_request(request, error));
  REQUIRE(error.empty());

  reset_backend_globals();
}

// IMPORTANT: Reject direct downgrade, removal and reinstall of the package owning the running application.
TEST_CASE("Pending transaction request validation rejects protected downgrade, remove and reinstall specs")
{
  reset_backend_globals();
  ScopedEnvVar protected_name("DNFUI_TEST_SELF_PROTECTED_PACKAGE_NAME", "dnf-ui");

  TransactionRequest downgrade_request;
  downgrade_request.downgrade.push_back("dnf-ui");
  std::string downgrade_error;

  REQUIRE_FALSE(pending_transaction_validate_request(downgrade_request, downgrade_error));
  REQUIRE_FALSE(downgrade_error.empty());

  TransactionRequest remove_request;
  remove_request.remove.push_back("dnf-ui");
  std::string remove_error;

  REQUIRE_FALSE(pending_transaction_validate_request(remove_request, remove_error));
  REQUIRE_FALSE(remove_error.empty());

  TransactionRequest reinstall_request;
  reinstall_request.reinstall.push_back("dnf-ui");
  std::string reinstall_error;

  REQUIRE_FALSE(pending_transaction_validate_request(reinstall_request, reinstall_error));
  REQUIRE_FALSE(reinstall_error.empty());

  reset_backend_globals();
}

// IMPORTANT: An empty rediscovery must not discard the previously established self-protection set.
TEST_CASE("Pending transaction request validation keeps self protection after empty rediscovery")
{
  reset_backend_globals();

  PackageRow row;
  row.nevra = "dnf-ui-1.0-1.x86_64";
  row.name = "dnf-ui";
  row.version = "1.0";
  row.release = "1";
  row.arch = "x86_64";

  REQUIRE(dnf_backend_testonly_publish_installed_snapshot_rows({ row }, { "dnf-ui" }));
  REQUIRE_FALSE(dnf_backend_testonly_publish_installed_snapshot_rows({ row }, {}));

  InstalledPackageResolution resolution = dnf_backend_resolve_installed_package(row);
  REQUIRE(resolution.exact_installed);
  REQUIRE(resolution.self_protected);

  TransactionRequest remove_request;
  remove_request.remove.push_back("dnf-ui");
  std::string remove_error;

  REQUIRE_FALSE(pending_transaction_validate_request(remove_request, remove_error));
  REQUIRE_FALSE(remove_error.empty());

  TransactionRequest downgrade_request;
  downgrade_request.downgrade.push_back(row.nevra);
  std::string downgrade_error;

  REQUIRE_FALSE(pending_transaction_validate_request(downgrade_request, downgrade_error));
  REQUIRE_FALSE(downgrade_error.empty());

  TransactionRequest reinstall_request;
  reinstall_request.reinstall.push_back(row.nevra);
  std::string reinstall_error;

  REQUIRE_FALSE(pending_transaction_validate_request(reinstall_request, reinstall_error));
  REQUIRE_FALSE(reinstall_error.empty());

  reset_backend_globals();
}
