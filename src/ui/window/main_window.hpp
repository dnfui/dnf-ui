// src/ui/window/main_window.hpp
// Main application window
//
// Owns construction and wiring of the primary GTK window.
// Application startup stays in the application module.
#pragma once

#include <gtk/gtk.h>

struct MainWindowUiState;

struct MainWindow {
  GtkWidget *window = nullptr;
  // Borrowed from the main window. Startup code must not use it after window destruction.
  MainWindowUiState *widgets = nullptr;
};

MainWindow main_window_create(GtkApplication *app);
