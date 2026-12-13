// -----------------------------------------------------------------------------
// src/ui/repository/repository_view.hpp
// Repository list window
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

#include <memory>

struct MainWindowUiState;

// Present the existing repository window if one is already open.
void repository_view_show_window(GtkWindow *parent, const std::shared_ptr<MainWindowUiState> &main_widgets);

// Call during main window destruction because the repository window is independent.
void repository_view_close_window();

// Check before closing the main window because repository Apply cannot be cancelled.
bool repository_view_is_applying_changes();
