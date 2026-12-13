// -----------------------------------------------------------------------------
// src/ui/window/window_action_availability.hpp
// Main window action availability
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

struct MainWindowUiState;
enum class PackageListRequestKind;

// Return the button reused as Stop for this request, or nullptr if there is none.
GtkButton *window_package_list_stop_button(MainWindowUiState *widgets, PackageListRequestKind kind);

void window_apply_action_availability(MainWindowUiState *widgets, bool repository_busy, bool repository_stopping);

// Read the current repository refresh state as well as the window state before applying restrictions.
void window_update_action_availability(MainWindowUiState *widgets);

void window_update_main_window_sensitivity(MainWindowUiState *widgets);

// Releasing the repository Apply lock must not unlock an active package Apply or confirmation dialog.
void window_set_repository_apply_in_progress(MainWindowUiState *widgets, bool applying);
