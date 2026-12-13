// SPDX-License-Identifier: MIT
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

GtkWidget *main_menu_create();
// Connect once during window setup, after constructing the panels and package table scroller.
// The window owns the callback data. It borrows widgets rather than retaining the window state.
void main_menu_connect_actions(const MainMenuWidgets &menu_widgets, MainWindowUiState *widgets);
