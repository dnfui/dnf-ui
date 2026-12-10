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
  GtkDropDown *mode_dropdown = nullptr;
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
  GtkCheckButton *desc_checkbox = nullptr;
  GtkCheckButton *exact_checkbox = nullptr;
  GtkCheckButton *latest_checkbox = nullptr;
  std::vector<std::string> history;
};

// -----------------------------------------------------------------------------
// Build the search row and history sidebar, storing their widget handles in the view.
// -----------------------------------------------------------------------------
GtkWidget *package_query_view_create_search_row(PackageQueryView &view);
GtkWidget *package_query_view_create_history(PackageQueryView &view);

// -----------------------------------------------------------------------------
// Read the current search options before dispatching a query.
// -----------------------------------------------------------------------------
DnfBackendSearchOptions package_query_view_search_options(const PackageQueryView &view);

// -----------------------------------------------------------------------------
// Manage search terms and the corresponding history rows.
// -----------------------------------------------------------------------------
void package_query_view_add_history(PackageQueryView &view, const std::string &term);
void package_query_view_clear_history(PackageQueryView &view);
std::string package_query_view_history_term(GtkListBoxRow *row);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
