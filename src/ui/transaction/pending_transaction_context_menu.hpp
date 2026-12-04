// -----------------------------------------------------------------------------
// Package transaction context menu helpers
//
// Owns the right-click transaction menu shown for one package table row.
// -----------------------------------------------------------------------------
#pragma once

#include "ui/package_table/package_table_view.hpp"

#include <gtk/gtk.h>

struct MainWindowUiState;

// -----------------------------------------------------------------------------
// Show the package table context menu for one row.
// -----------------------------------------------------------------------------
void pending_transaction_show_context_menu(GtkWidget *anchor,
                                           MainWindowUiState *widgets,
                                           const PackageTableRow &row,
                                           double x,
                                           double y);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
