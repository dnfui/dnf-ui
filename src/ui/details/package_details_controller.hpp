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
// Clear the selected package details state.
// -----------------------------------------------------------------------------
void package_details_clear_selected_package_state(MainWindowUiState *widgets);
// -----------------------------------------------------------------------------
// Stop the active package details load, if one is still running.
// -----------------------------------------------------------------------------
void package_details_cancel_active_load(MainWindowUiState *widgets);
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
// Hide the details Status badge.
// -----------------------------------------------------------------------------
void package_details_clear_status(MainWindowUiState *widgets);
// -----------------------------------------------------------------------------
// Load tab content that is fetched only when the tab is opened.
// -----------------------------------------------------------------------------
void package_details_on_details_page_changed(GtkStack *stack, GParamSpec *, gpointer user_data);
// -----------------------------------------------------------------------------
// Reset the package details panel to its empty state.
// -----------------------------------------------------------------------------
void package_details_reset_details_view(MainWindowUiState *widgets);
// -----------------------------------------------------------------------------
// Connect provider links in the Dependencies tab.
// -----------------------------------------------------------------------------
void package_details_connect_requirement_links(MainWindowUiState *widgets);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
