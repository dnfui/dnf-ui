// SPDX-License-Identifier: MIT
// Pending transaction view helpers
//
// Owns the small UI helpers for the Pending view and transaction action labels.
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
// Use the same action labels and icons in the toolbar and context menu.
const char *pending_transaction_install_action_label(const PendingTransactionSelectionActions &actions);
const char *pending_transaction_install_action_icon(const PendingTransactionSelectionActions &actions);
// Render the selected package's actions and return the action shown in the toolbar.
PrimaryMarkAction pending_transaction_update_selection_buttons(PendingTransactionWidgets &widgets,
                                                               const PendingTransactionSelectionActions &actions);
