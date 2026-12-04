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
// Remove one pending action by package ID.
// -----------------------------------------------------------------------------
bool pending_transaction_remove_action(MainWindowUiState *widgets, const std::string &nevra);
// -----------------------------------------------------------------------------
// Return the pending action type for one package ID.
// -----------------------------------------------------------------------------
bool pending_transaction_get_action_type(MainWindowUiState *widgets,
                                         const std::string &nevra,
                                         PendingAction::Type &out_type);
// -----------------------------------------------------------------------------
// Update the selected package action labels from one resolved action state.
// -----------------------------------------------------------------------------
void pending_transaction_update_selection_labels(PendingTransactionWidgets &widgets,
                                                 const PendingTransactionSelectionActions &actions);
// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
