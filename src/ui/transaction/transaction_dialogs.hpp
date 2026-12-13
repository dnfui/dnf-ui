// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------
// Transaction dialog helpers
//
// Shows the resolved transaction summary before apply and shows copyable error
// details when preview or apply fails.
// -----------------------------------------------------------------------------
#pragma once

#include <string>

#include "ui/transaction/transaction_key_dialog.hpp"

struct MainWindowUiState;
struct TransactionPreview;

using TransactionApplyCallback = void (*)(MainWindowUiState *widgets);

// The details remain selectable for copying into a bug report. A null icon_name omits the icon.
void transaction_dialogs_show_error_dialog(MainWindowUiState *widgets,
                                           const char *title,
                                           const char *intro,
                                           const std::string &details,
                                           const char *icon_name = nullptr);
// Call on the GTK main thread with the complete resolved preview, which is not retained by the dialog.
// on_apply runs on explicit approval before the dialog is destroyed. Otherwise on_cancel runs on destruction,
// unless the main window has already been destroyed. The callbacks may be null.
void transaction_dialogs_show_summary_dialog(MainWindowUiState *widgets,
                                             const TransactionPreview &preview,
                                             TransactionApplyCallback on_apply,
                                             TransactionApplyCallback on_cancel);
// Confirm removal even if another application prepared the offline transaction. Call on_discard only on approval.
void transaction_dialogs_confirm_discard(MainWindowUiState *widgets, TransactionApplyCallback on_discard);
