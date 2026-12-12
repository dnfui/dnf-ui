// -----------------------------------------------------------------------------
// src/ui/package_query/package_query_view.hpp
// Package query controls and search history.
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"

#include <gtk/gtk.h>

#include <string>
#include <vector>

struct PackageQueryView {
  GtkEntry *entry = nullptr;
  GtkCheckButton *packages_mode = nullptr;
  GtkCheckButton *provides_mode = nullptr;
  GtkCheckButton *files_mode = nullptr;
  GtkMenuButton *options_button = nullptr;
  GtkListBox *history_list = nullptr;
  GtkSpinner *spinner = nullptr;
  // Count active tasks so one task cannot hide another task's spinner.
  unsigned int spinner_users = 0;
  GtkButton *search_button = nullptr;
  GtkButton *list_button = nullptr;
  GtkButton *list_packages_button = nullptr;
  GtkButton *list_upgradeable_button = nullptr;
  GtkButton *list_pending_button = nullptr;
  GtkButton *refresh_button = nullptr;
  GtkLabel *status_label = nullptr;
  GtkLabel *search_results_label = nullptr;
  GtkCheckButton *desc_checkbox = nullptr;
  GtkCheckButton *exact_checkbox = nullptr;
  GtkCheckButton *latest_checkbox = nullptr;
  std::vector<std::string> history;
};

// Store widget pointers in view. Keep view alive for the lifetime of the connected callbacks.
GtkWidget *package_query_view_create_search_row(PackageQueryView &view);
GtkWidget *package_query_view_create_history(PackageQueryView &view);

// Read the GTK controls on the main thread before passing the options to a worker.
DnfBackendSearchOptions package_query_view_search_options(const PackageQueryView &view);

// Ignore empty or repeated search terms without changing the order of existing history rows.
void package_query_view_add_history(PackageQueryView &view, const std::string &term);
void package_query_view_clear_history(PackageQueryView &view);
std::string package_query_view_history_term(GtkListBoxRow *row);
