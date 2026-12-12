// -----------------------------------------------------------------------------
// src/ui/details/package_details_controller.hpp
// Package details controller entry points
//
// Coordinates background queries and passes their results to the details view.
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"

typedef struct _GParamSpec GParamSpec;
typedef struct _GtkStack GtkStack;

struct MainWindowUiState;
struct PackageTableRow;
struct PendingTransactionActionRows;

// The selection controller must cancel earlier detail requests before starting this load.
void package_details_load_selected_package_info(MainWindowUiState *widgets,
                                                const PackageTableRow &selected,
                                                const InstalledPackageResolution &selected_resolution);
void package_details_update_selected_status(MainWindowUiState *widgets,
                                            const PackageTableRow &selected,
                                            const PendingTransactionActionRows &action_rows);
void package_details_on_details_page_changed(GtkStack *stack, GParamSpec *, gpointer user_data);
