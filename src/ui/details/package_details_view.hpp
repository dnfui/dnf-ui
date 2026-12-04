// -----------------------------------------------------------------------------
// src/ui/details/package_details_view.hpp
// Package details widgets
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

struct PackageDetailsView {
  GtkStack *details_stack = nullptr;
  GtkWidget *details_status_box = nullptr;
  GtkLabel *details_status_label = nullptr;
  GtkWidget *description_header = nullptr;
  GtkLabel *description_name_label = nullptr;
  GtkLabel *description_summary_label = nullptr;
  GtkButton *copy_description_button = nullptr;
  // Text buffers owned by the details panel text views.
  GtkTextBuffer *description_buffer = nullptr;
  GtkLabel *details_label = nullptr;
  GtkStringList *files_model = nullptr;
  GtkFilterListModel *filtered_files_model = nullptr;
  GtkSearchEntry *files_search_entry = nullptr;
  GtkLabel *files_count_label = nullptr;
  std::optional<size_t> files_total_count;
  GtkTextBuffer *deps_buffer = nullptr;
  GtkTextView *deps_view = nullptr;
  GtkTextBuffer *changelog_buffer = nullptr;
};

// -----------------------------------------------------------------------------
// Build the details panel and connect its local GTK signals.
// The view must remain at the same address for the lifetime of the panel.
// -----------------------------------------------------------------------------
GtkWidget *package_details_view_create(PackageDetailsView &view);

// -----------------------------------------------------------------------------
// Show a file list status message without a count or active filter.
// -----------------------------------------------------------------------------
void package_details_view_show_files_message(PackageDetailsView &view, const char *text);

// -----------------------------------------------------------------------------
// Show loaded paths, or the supplied message when the package has no files.
// -----------------------------------------------------------------------------
void package_details_view_show_files(PackageDetailsView &view,
                                     const std::vector<std::string> &paths,
                                     const char *empty_text);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
