// -----------------------------------------------------------------------------
// src/ui/window/package_selection_controller.hpp
// Coordinate package selection changes between the details and transaction views.
// -----------------------------------------------------------------------------
#pragma once

struct MainWindowUiState;
struct PackageTableRow;

// Leave existing details readable when the selection is lost, but disable actions on the old selection.
void package_selection_clear(MainWindowUiState *widgets);

void package_selection_select(MainWindowUiState *widgets, const PackageTableRow &selected);
// Use after pending actions change. Do not fetch the selected package's details again.
void package_selection_refresh_actions(MainWindowUiState *widgets);
