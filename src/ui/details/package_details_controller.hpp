// -----------------------------------------------------------------------------
// src/ui/details/package_details_controller.hpp
// Package details controller entry points
//
// Handles details loading and presentation for the selected package.
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"

typedef struct _GParamSpec GParamSpec;
typedef struct _GtkStack GtkStack;

struct MainWindowUiState;
struct PackageTableRow;
struct PendingTransactionActionRows;

// -----------------------------------------------------------------------------
// Start loading details for the selected package.
// -----------------------------------------------------------------------------
void package_details_load_selected_package_info(MainWindowUiState *widgets,
                                                const PackageTableRow &selected,
                                                const InstalledPackageResolution &selected_resolution);
// -----------------------------------------------------------------------------
// Update the details Status badge from resolved action rows.
// -----------------------------------------------------------------------------
void package_details_update_selected_status(MainWindowUiState *widgets,
                                            const PackageTableRow &selected,
                                            const PendingTransactionActionRows &action_rows);
// -----------------------------------------------------------------------------
// Load tab content that is fetched only when the tab is opened.
// -----------------------------------------------------------------------------
void package_details_on_details_page_changed(GtkStack *stack, GParamSpec *, gpointer user_data);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
