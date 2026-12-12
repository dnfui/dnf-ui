// -----------------------------------------------------------------------------
// pending_transaction_request.hpp
// Pending transaction request helpers
//
// Converts the marked package actions into the request sent to the transaction
// service and performs request-level safety checks before preview.
// -----------------------------------------------------------------------------
#pragma once

#include "transaction/pending_action.hpp"
#include "transaction/transaction_request.hpp"

#include <string>
#include <vector>

// Leave request empty if the pending actions cannot be converted.
bool pending_transaction_build_request(const std::vector<PendingAction> &actions,
                                       TransactionRequest &request,
                                       std::string &error_out);

// Reject direct downgrades, removals and reinstalls of the package owning the running application.
// Upgrades are checked after the daemon resolves the transaction.
bool pending_transaction_validate_request(const TransactionRequest &request, std::string &error_out);
