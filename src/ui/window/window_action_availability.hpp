// -----------------------------------------------------------------------------
// src/ui/window/window_action_availability.hpp
// Main window action availability
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

struct MainWindowUiState;
enum class PackageListRequestKind;

GtkButton *window_package_list_stop_button(MainWindowUiState *widgets, PackageListRequestKind kind);

void window_apply_action_availability(MainWindowUiState *widgets, bool repository_busy, bool repository_stopping);

void window_update_action_availability(MainWindowUiState *widgets);

void window_update_main_window_sensitivity(MainWindowUiState *widgets);

void window_set_repository_apply_in_progress(MainWindowUiState *widgets, bool applying);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
