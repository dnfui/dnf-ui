// -----------------------------------------------------------------------------
// src/ui/transaction/pending_transaction_controller.hpp
// Public pending transaction controller entry points
//
// Declares the GTK callbacks used by the main window for pending transactions.
// The implementations are split by concern in the matching source files.
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

void pending_transaction_on_install_button_clicked(GtkButton *, gpointer user_data);
void pending_transaction_on_remove_button_clicked(GtkButton *, gpointer user_data);
void pending_transaction_on_reinstall_button_clicked(GtkButton *, gpointer user_data);
// Mark upgrade candidates from the current filtered list, not every available upgrade.
void pending_transaction_on_mark_listed_upgrades_button_clicked(GtkButton *, gpointer user_data);
struct MainWindowUiState;
// Call only from the Unneeded view. Use its filtered list and leave existing removal marks in place.
void pending_transaction_mark_listed_unneeded(MainWindowUiState *widgets);
struct PackageTableRow;
// In Pending, activation only removes the stored mark. Elsewhere it uses the normal package action rules.
void pending_transaction_activate_package(MainWindowUiState *widgets, const PackageTableRow &row);
// Upgrade All is a separate daemon request and requires an empty pending list.
void pending_transaction_on_upgrade_all_button_clicked(GtkButton *, gpointer user_data);
// Preview the marked actions before asking the user to confirm Apply.
void pending_transaction_on_apply_button_clicked(GtkButton *, gpointer user_data);
void pending_transaction_on_clear_pending_button_clicked(GtkButton *, gpointer user_data);
