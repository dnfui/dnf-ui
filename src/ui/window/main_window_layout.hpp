// -----------------------------------------------------------------------------
// src/ui/window/main_window_layout.hpp
// Main window layout handles
//
// Stores the handles needed only during main window setup.
// Widgets used by controllers are stored directly in MainWindowUiState.
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

struct MainWindowUiState;

// -----------------------------------------------------------------------------
// Internal UI handles used only during application setup.
// Keeps widget construction readable without extending MainWindowUiState.
// -----------------------------------------------------------------------------
struct AppWidgets {
  GtkWidget *window = NULL;

  GtkWidget *vbox_history = NULL;
  GtkWidget *history_toggle_button = NULL;

  GtkMenuButton *columns_button = nullptr;

  GtkWidget *details_panel = NULL;
  GtkWidget *info_toggle_button = NULL;
};

// -----------------------------------------------------------------------------
// Build the window layout and store widget handles in their respective components.
// -----------------------------------------------------------------------------
void main_window_build_layout(AppWidgets *ui, GtkWidget *menu_bar, MainWindowUiState &widgets);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
