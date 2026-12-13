// SPDX-License-Identifier: MIT
// Validate transaction requests before D-Bus or libdnf work begins.
#include <catch2/catch_test_macros.hpp>

#include "transaction/transaction_request.hpp"

#include <string>

TEST_CASE("Transaction request empty state reflects queued actions")
{
  TransactionRequest request;

  REQUIRE(request.empty());

  request.install.push_back("example-install-spec");
  request.upgrade.push_back("example-upgrade-spec");
  request.downgrade.push_back("example-downgrade-spec");
  request.remove.push_back("example-remove-spec");
  request.reinstall.push_back("example-reinstall-spec");

  REQUIRE_FALSE(request.empty());

  TransactionRequest upgrade_all_request;
  upgrade_all_request.upgrade_all = true;

  REQUIRE_FALSE(upgrade_all_request.empty());
}

TEST_CASE("Transaction request validation rejects an empty request")
{
  TransactionRequest request;
  std::string error = "stale";

  REQUIRE_FALSE(request.validate(error));
  REQUIRE(error == "Transaction request is empty.");
}

TEST_CASE("Transaction request validation rejects an empty install package spec")
{
  TransactionRequest request;
  std::string error;

  request.install.push_back("");

  REQUIRE_FALSE(request.validate(error));
  REQUIRE(error == "Transaction request contains an empty install package spec.");
}

TEST_CASE("Transaction request validation rejects an empty upgrade package spec")
{
  TransactionRequest request;
  std::string error;

  request.upgrade.push_back("");

  REQUIRE_FALSE(request.validate(error));
  REQUIRE(error == "Transaction request contains an empty upgrade package spec.");
}

TEST_CASE("Transaction request validation rejects an empty downgrade package spec")
{
  TransactionRequest request;
  std::string error;

  request.downgrade.push_back("");

  REQUIRE_FALSE(request.validate(error));
  REQUIRE(error == "Transaction request contains an empty downgrade package spec.");
}

TEST_CASE("Transaction request validation rejects an empty remove package spec")
{
  TransactionRequest request;
  std::string error;

  request.remove.push_back("");

  REQUIRE_FALSE(request.validate(error));
  REQUIRE(error == "Transaction request contains an empty remove package spec.");
}

TEST_CASE("Transaction request validation rejects an empty reinstall package spec")
{
  TransactionRequest request;
  std::string error;

  request.reinstall.push_back("");

  REQUIRE_FALSE(request.validate(error));
  REQUIRE(error == "Transaction request contains an empty reinstall package spec.");
}

// Validation limits individual package spec lengths but does not impose a package count limit.
TEST_CASE("Transaction request validation accepts many package actions")
{
  TransactionRequest request;
  std::string error;

  for (size_t i = 0; i < 300; ++i) {
    request.install.push_back("example-install-spec-" + std::to_string(i));
  }

  REQUIRE(request.validate(error));
  REQUIRE(error.empty());
}

TEST_CASE("Transaction request validation rejects mixed upgrade-all requests")
{
  TransactionRequest request;
  std::string error;

  request.upgrade_all = true;
  request.downgrade.push_back("example-downgrade-spec");

  REQUIRE_FALSE(request.validate(error));
  REQUIRE(error == "Upgrade all cannot be combined with other package actions.");
}

TEST_CASE("Transaction request validation accepts upgrade-all requests")
{
  TransactionRequest request;
  std::string error = "stale";

  request.upgrade_all = true;

  REQUIRE(request.validate(error));
  REQUIRE(error.empty());
}

TEST_CASE("Transaction request validation accepts downgrade requests")
{
  TransactionRequest request;
  std::string error = "stale";

  request.downgrade.push_back("example-downgrade-spec");

  REQUIRE(request.validate(error));
  REQUIRE(error.empty());
}

TEST_CASE("Transaction request validation rejects package specs that are too long")
{
  TransactionRequest request;
  std::string error;

  request.install.push_back(std::string(kTransactionRequestMaxSpecLength + 1, 'x'));

  REQUIRE_FALSE(request.validate(error));
  REQUIRE(error == "Transaction request contains a package spec that is too long.");
}

TEST_CASE("Transaction request validation rejects duplicate package specs")
{
  TransactionRequest request;
  std::string error;

  request.upgrade.push_back("example-upgrade-spec");
  request.upgrade.push_back("example-upgrade-spec");

  REQUIRE_FALSE(request.validate(error));
  REQUIRE(error == "Transaction request contains a duplicate upgrade package spec.");
}

TEST_CASE("Transaction request validation rejects duplicate downgrade package specs")
{
  TransactionRequest request;
  std::string error;

  request.downgrade.push_back("example-downgrade-spec");
  request.downgrade.push_back("example-downgrade-spec");

  REQUIRE_FALSE(request.validate(error));
  REQUIRE(error == "Transaction request contains a duplicate downgrade package spec.");
}

// Conflicts are detected when the same spec appears in different action lists.
TEST_CASE("Transaction request validation rejects conflicting package actions")
{
  {
    TransactionRequest request;
    std::string error;

    request.install.push_back("example-package-spec");
    request.upgrade.push_back("example-package-spec");

    REQUIRE_FALSE(request.validate(error));
    REQUIRE(error == "Transaction request contains conflicting package actions.");
  }

  {
    TransactionRequest request;
    std::string error;

    request.install.push_back("example-package-spec");
    request.remove.push_back("example-package-spec");

    REQUIRE_FALSE(request.validate(error));
    REQUIRE(error == "Transaction request contains conflicting package actions.");
  }

  {
    TransactionRequest request;
    std::string error;

    request.install.push_back("example-package-spec");
    request.reinstall.push_back("example-package-spec");

    REQUIRE_FALSE(request.validate(error));
    REQUIRE(error == "Transaction request contains conflicting package actions.");
  }

  {
    TransactionRequest request;
    std::string error;

    request.upgrade.push_back("example-package-spec");
    request.remove.push_back("example-package-spec");

    REQUIRE_FALSE(request.validate(error));
    REQUIRE(error == "Transaction request contains conflicting package actions.");
  }

  {
    TransactionRequest request;
    std::string error;

    request.upgrade.push_back("example-package-spec");
    request.reinstall.push_back("example-package-spec");

    REQUIRE_FALSE(request.validate(error));
    REQUIRE(error == "Transaction request contains conflicting package actions.");
  }

  {
    TransactionRequest request;
    std::string error;

    request.remove.push_back("example-package-spec");
    request.reinstall.push_back("example-package-spec");

    REQUIRE_FALSE(request.validate(error));
    REQUIRE(error == "Transaction request contains conflicting package actions.");
  }
}

TEST_CASE("Transaction request validation rejects conflicting downgrade actions")
{
  {
    TransactionRequest request;
    std::string error;
    request.install.push_back("example-package-spec");
    request.downgrade.push_back("example-package-spec");

    REQUIRE_FALSE(request.validate(error));
    REQUIRE(error == "Transaction request contains conflicting package actions.");
  }

  {
    TransactionRequest request;
    std::string error;
    request.upgrade.push_back("example-package-spec");
    request.downgrade.push_back("example-package-spec");

    REQUIRE_FALSE(request.validate(error));
    REQUIRE(error == "Transaction request contains conflicting package actions.");
  }

  {
    TransactionRequest request;
    std::string error;
    request.downgrade.push_back("example-package-spec");
    request.remove.push_back("example-package-spec");

    REQUIRE_FALSE(request.validate(error));
    REQUIRE(error == "Transaction request contains conflicting package actions.");
  }

  {
    TransactionRequest request;
    std::string error;
    request.downgrade.push_back("example-package-spec");
    request.reinstall.push_back("example-package-spec");

    REQUIRE_FALSE(request.validate(error));
    REQUIRE(error == "Transaction request contains conflicting package actions.");
  }
}

TEST_CASE("Transaction request validation accepts mixed non empty package specs")
{
  TransactionRequest request;
  std::string error = "stale";

  request.install.push_back("example-install-spec");
  request.upgrade.push_back("example-upgrade-spec");
  request.downgrade.push_back("example-downgrade-spec");
  request.remove.push_back("example-remove-spec");
  request.reinstall.push_back("example-reinstall-spec");

  REQUIRE(request.validate(error));
  REQUIRE(error.empty());
}
