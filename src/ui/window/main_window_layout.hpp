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

// -----------------------------------------------------------------------------
// Internal UI handles used only during application setup.
// Keeps widget construction readable without extending MainWindowUiState.
// -----------------------------------------------------------------------------
struct AppWidgets {
  GtkWidget *window = NULL;

  GtkWidget *vbox_history = NULL;
  GtkWidget *history_toggle_button = NULL;

  GtkWidget *history_list = NULL;

  GtkWidget *entry = NULL;
  GtkWidget *mode_dropdown = NULL;
  GtkWidget *options_button = NULL;
  GtkWidget *search_button = NULL;
  GtkWidget *desc_checkbox = NULL;
  GtkWidget *exact_checkbox = NULL;
  GtkWidget *latest_checkbox = NULL;
  GtkWidget *spinner = NULL;

  GtkWidget *list_button = NULL;
  GtkWidget *list_packages_button = NULL;
  GtkWidget *list_upgradeable_button = NULL;
  GtkWidget *refresh_button = NULL;

  GtkWidget *install_button = NULL;
  GtkWidget *reinstall_button = NULL;
  GtkWidget *remove_button = NULL;
  GtkWidget *upgrade_all_button = NULL;
  GtkWidget *mark_listed_upgrades_button = NULL;
  GtkWidget *apply_button = NULL;
  GtkWidget *clear_pending_button = NULL;

  GtkWidget *prepared_updates_banner = NULL;
  GtkWidget *status_label = NULL;
  GtkWidget *inner_paned = NULL;

  GtkWidget *scrolled_list = NULL;
  GtkWidget *quick_filter_bar = NULL;
  GtkWidget *quick_filter_entry = NULL;
  GtkWidget *details_panel = NULL;
  GtkWidget *info_toggle_button = NULL;
  GtkWidget *details_stack = NULL;
  GtkWidget *details_status_box = NULL;
  GtkWidget *details_status_label = NULL;
  GtkWidget *description_header = NULL;
  GtkWidget *description_name_label = NULL;
  GtkWidget *description_summary_label = NULL;
  GtkWidget *copy_description_button = NULL;

  GtkTextBuffer *description_buffer = NULL;
  GtkTextBuffer *details_buffer = NULL;
  GtkStringList *files_model = NULL;
  GtkFilterListModel *filtered_files_model = NULL;
  GtkSearchEntry *files_search_entry = NULL;
  GtkLabel *files_count_label = NULL;
  GtkTextBuffer *deps_buffer = NULL;
  GtkTextView *deps_view = NULL;
  GtkTextBuffer *changelog_buffer = NULL;
  GtkWidget *pending_list = NULL;

  GtkWidget *count_label = NULL;
  GtkWidget *warmup_label = NULL;
  GtkWidget *query_duration_label = NULL;
};

// -----------------------------------------------------------------------------
// Build all GTK widgets and fill AppWidgets with the handles used later.
// -----------------------------------------------------------------------------
void main_window_build_layout(AppWidgets *ui);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
