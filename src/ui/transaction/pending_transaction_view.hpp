// -----------------------------------------------------------------------------
// pending_transaction_view.hpp
// Pending transaction view helpers
//
// Owns the small UI helpers for the Pending Actions tab and transaction action labels.
// -----------------------------------------------------------------------------
#pragma once

#include "ui/transaction/pending_transaction_state.hpp"

#include <string>

struct MainWindowUiState;
struct PendingTransactionSelectionActions;

// -----------------------------------------------------------------------------
// Rebuild the Pending Actions tab from the current pending actions.
// -----------------------------------------------------------------------------
void pending_transaction_refresh_pending_tab(MainWindowUiState *widgets);
// -----------------------------------------------------------------------------
// Update the Apply label without rebuilding the pending list.
// -----------------------------------------------------------------------------
void pending_transaction_update_apply_label(MainWindowUiState *widgets);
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
