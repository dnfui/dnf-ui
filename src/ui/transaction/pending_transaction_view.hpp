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

// Update the footer in every view. In Pending, remove unmarked rows without fetching metadata again.
void pending_transaction_refresh_pending_view(MainWindowUiState *widgets);
// Leave the Stop label untouched during a Pending list request.
void pending_transaction_update_pending_indicator(MainWindowUiState *widgets);
// Update labels only, without changing the package table or control sensitivity.
void pending_transaction_update_footer(MainWindowUiState *widgets);
// Use the same install, upgrade and downgrade labels in the toolbar and context menu.
const char *pending_transaction_install_action_label(const PendingTransactionSelectionActions &actions);
// Update labels and icons only. Control sensitivity is handled by window action availability.
void pending_transaction_update_selection_labels(PendingTransactionWidgets &widgets,
                                                 const PendingTransactionSelectionActions &actions);
