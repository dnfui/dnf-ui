// -----------------------------------------------------------------------------
// pending_transaction_view.hpp
// Pending transaction view helpers
//
// Owns the small UI helpers for the Pending view and transaction action labels.
// -----------------------------------------------------------------------------
#pragma once

#include "ui/transaction/pending_transaction_state.hpp"

#include <string>

struct MainWindowUiState;
struct PendingTransactionSelectionActions;

// -----------------------------------------------------------------------------
// Keep the Pending table and footer synchronized with the current pending actions.
// -----------------------------------------------------------------------------
void pending_transaction_refresh_pending_view(MainWindowUiState *widgets);
// -----------------------------------------------------------------------------
// Update the Pending button without replacing an active Stop label.
// -----------------------------------------------------------------------------
void pending_transaction_update_pending_indicator(MainWindowUiState *widgets);
// -----------------------------------------------------------------------------
// Update the pending count and footer without changing the table.
// -----------------------------------------------------------------------------
void pending_transaction_update_footer(MainWindowUiState *widgets);
// -----------------------------------------------------------------------------
// Return the label for marking or unmarking an install-side action.
// -----------------------------------------------------------------------------
const char *pending_transaction_install_action_label(const PendingTransactionSelectionActions &actions);
// -----------------------------------------------------------------------------
// Update the selected package action labels from one resolved action state.
// -----------------------------------------------------------------------------
void pending_transaction_update_selection_labels(PendingTransactionWidgets &widgets,
                                                 const PendingTransactionSelectionActions &actions);
// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
