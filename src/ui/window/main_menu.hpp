// src/ui/window/main_menu.hpp
// Main window menu bar
//
// Owns the top menu bar and window-scoped actions for secondary UI commands.
#pragma once

#include <gtk/gtk.h>

struct MainWindowUiState;

struct MainMenuWidgets {
  GtkWidget *window = nullptr;
  GtkWidget *history_panel = nullptr;
  GtkWidget *info_panel = nullptr;
  GtkMenuButton *columns_button = nullptr;
};

// -----------------------------------------------------------------------------
// Create the main window menu bar widget.
// -----------------------------------------------------------------------------
GtkWidget *main_menu_create();
// -----------------------------------------------------------------------------
// Connect menu actions to the main window widget state.
// -----------------------------------------------------------------------------
void main_menu_connect_actions(const MainMenuWidgets &menu_widgets, MainWindowUiState *widgets);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
