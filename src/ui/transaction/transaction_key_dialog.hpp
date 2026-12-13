// -----------------------------------------------------------------------------
// transaction_key_dialog.hpp
// Repository signing-key confirmation used during preview and apply
// -----------------------------------------------------------------------------
#pragma once

#include <string>

typedef struct _GCancellable GCancellable;

struct MainWindowUiState;
struct TransactionKeyImportRequest;

// IMPORTANT: Call from a worker thread because the function waits for a response from the GTK main thread.
// Reject an unanswered request on cancellation and close the dialog on the GTK thread.
// Closing without approval also rejects the key. The first recorded answer is final.
bool transaction_dialogs_confirm_key_import(MainWindowUiState *widgets,
                                            const TransactionKeyImportRequest &request,
                                            GCancellable *cancellable);

// Format the same key details used in the dialog without creating GTK widgets.
std::string transaction_key_dialog_details_text(const TransactionKeyImportRequest &request);
