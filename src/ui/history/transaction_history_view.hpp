// -----------------------------------------------------------------------------
// src/ui/history/transaction_history_view.hpp
// Read-only transaction history window
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

// Present the existing history window if it is already open.
void transaction_history_show_window(GtkWindow *parent);

// Call during main window destruction because the history window is independent.
void transaction_history_close_window();

// Cancel and invalidate history loads when a transaction starts. Restore controls when it ends.
void transaction_history_set_transaction_busy(bool busy);
