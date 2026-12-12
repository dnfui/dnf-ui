// -----------------------------------------------------------------------------
// src/ui/package_query/package_query_controller.hpp
// Public package query controller entry points
//
// Owns the GTK callbacks and refresh hooks for search, package listing,
// query history, and package-query cache invalidation.
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

#include <string>

struct MainWindowUiState;

void package_query_on_list_button_clicked(GtkButton *, gpointer user_data);

// List installed dependencies no longer needed by user-installed packages.
void package_query_list_unneeded(MainWindowUiState *widgets);

void package_query_on_list_packages_button_clicked(GtkButton *, gpointer user_data);
void package_query_on_list_upgradeable_button_clicked(GtkButton *, gpointer user_data);
void package_query_on_search_button_clicked(GtkButton *, gpointer user_data);
// Run the saved search term with the current search options.
void package_query_on_history_row_activated(GtkListBox *, GtkListBoxRow *row, gpointer user_data);

void package_query_clear_search_history(MainWindowUiState *widgets);
void package_query_on_clear_button_clicked(GtkButton *, gpointer user_data);

// Prevent searches started before the cache clear from putting their results back into the cache.
void package_query_clear_search_cache();

// Clear rows, selection and details without forgetting which query was displayed.
void package_query_clear_results(MainWindowUiState *widgets);

// Replay the query that produced the table rather than reading the current search controls.
void package_query_reload_current_view(MainWindowUiState *widgets);

void package_query_on_list_pending_button_clicked(GtkButton *, gpointer user_data);
