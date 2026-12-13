// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------
// Package transaction context menu helpers
//
// Owns the right-click transaction menu shown for one package table row.
// -----------------------------------------------------------------------------
#pragma once

#include "ui/package_table/package_table_view.hpp"

#include <gtk/gtk.h>

struct MainWindowUiState;

// Select row before calling this function because the action handlers operate on the current table selection.
// The coordinates are relative to anchor.
void pending_transaction_show_context_menu(GtkWidget *anchor,
                                           MainWindowUiState *widgets,
                                           const PackageTableRow &row,
                                           double x,
                                           double y);
