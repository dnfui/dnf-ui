// -----------------------------------------------------------------------------
// src/ui/window/main_window_layout.hpp
// Main window layout handles
//
// Defines the temporary widget handle set used while building the main window.
// The main window module turns these handles into MainWindowUiState and connects
// behavior after layout construction is finished.
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

struct PackageDetailsView;
struct PackageQueryView;

// -----------------------------------------------------------------------------
// Internal UI handles used only during application setup.
// Keeps widget construction readable without extending MainWindowUiState.
// -----------------------------------------------------------------------------
struct AppWidgets {
  GtkWidget *window = NULL;

  GtkWidget *vbox_history = NULL;
  GtkWidget *history_toggle_button = NULL;

  GtkWidget *install_button = NULL;
  GtkWidget *reinstall_button = NULL;
  GtkWidget *remove_button = NULL;
  GtkWidget *upgrade_all_button = NULL;
  GtkWidget *mark_listed_upgrades_button = NULL;
  GtkWidget *apply_button = NULL;
  GtkWidget *clear_pending_button = NULL;

  GtkWidget *prepared_updates_banner = NULL;
  GtkWidget *inner_paned = NULL;

  GtkWidget *scrolled_list = NULL;
  GtkWidget *quick_filter_bar = NULL;
  GtkWidget *quick_filter_entry = NULL;
  GtkWidget *details_panel = NULL;
  GtkWidget *info_toggle_button = NULL;
  GtkWidget *pending_list = NULL;

  GtkWidget *count_label = NULL;
  GtkWidget *warmup_label = NULL;
  GtkWidget *query_duration_label = NULL;
};

// -----------------------------------------------------------------------------
// Build the window layout and fill the remaining setup handles.
// -----------------------------------------------------------------------------
void
main_window_build_layout(AppWidgets *ui, GtkWidget *menu_bar, PackageDetailsView &details, PackageQueryView &query);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
