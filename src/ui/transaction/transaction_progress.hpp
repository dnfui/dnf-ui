// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------
// Transaction progress window helpers
// The progress state can outlive its GTK window while the daemon worker or queued callbacks still use it.
// -----------------------------------------------------------------------------
#pragma once

#include <cstddef>
#include <string>

struct MainWindowUiState;
struct TransactionApplyProgress;
struct TransactionProgressWindow;

// Create on the GTK main thread. The window owns the returned state's initial reference.
// Use a zero pending_count for Upgrade All, where there are no manually marked actions to count.
TransactionProgressWindow *
transaction_progress_create_window(MainWindowUiState *widgets, size_t pending_count, bool offline = false);
// Retain the state while it is still alive, before passing it to a worker or queued callback.
TransactionProgressWindow *transaction_progress_retain(TransactionProgressWindow *progress);
// Release each retained reference when its owner is finished.
void transaction_progress_release(TransactionProgressWindow *progress);
// Safe to call from a worker holding a reference. The queued text updates retain the state independently.
void transaction_progress_append(TransactionProgressWindow *progress, const std::string &message);
// Safe to call from a worker holding a reference. Ignore queued updates after completion or window destruction.
void transaction_progress_update(TransactionProgressWindow *progress, const TransactionApplyProgress &update);
// Call on the GTK main thread to display the final result and enable closing the window.
void transaction_progress_finish(TransactionProgressWindow *progress, bool success, const std::string &summary);
