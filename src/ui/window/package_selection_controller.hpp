// -----------------------------------------------------------------------------
// src/ui/window/package_selection_controller.hpp
// Coordinate package selection changes between the details and transaction views.
// -----------------------------------------------------------------------------
#pragma once

struct MainWindowUiState;
struct PackageTableRow;

void package_selection_clear(MainWindowUiState *widgets);
void package_selection_select(MainWindowUiState *widgets, const PackageTableRow &selected);
void package_selection_refresh_actions(MainWindowUiState *widgets);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
