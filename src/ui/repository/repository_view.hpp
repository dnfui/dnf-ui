// SPDX-License-Identifier: MIT
// Repository list window
#pragma once

#include <gtk/gtk.h>

#include <memory>

struct MainWindowUiState;

// Present the existing repository window if one is already open.
void repository_view_show_window(GtkWindow *parent, const std::shared_ptr<MainWindowUiState> &main_widgets);

// Call during main window destruction because the repository window is independent.
void repository_view_destroy_window();

// Check alongside package marks before quitting.
bool repository_view_has_pending_changes();

// Check before closing the main window because repository Apply cannot be cancelled.
bool repository_view_is_applying_changes();
