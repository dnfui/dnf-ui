// -----------------------------------------------------------------------------
// src/ui/details/package_details_view.hpp
// Package details widgets
// -----------------------------------------------------------------------------
#pragma once

#include "dnf_backend/dnf_backend.hpp"

#include <gtk/gtk.h>

#include <cstddef>
#include <functional>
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
  std::vector<PackageRequirementLink> requirement_links;
  int pressed_requirement_start = -1;
  int pressed_requirement_x = 0;
  int pressed_requirement_y = 0;
  // Application callbacks for opening a requirement search.
  std::function<bool()> requirement_search_available;
  std::function<void(const std::string &)> requirement_activated;
  GtkTextBuffer *changelog_buffer = nullptr;
};

// -----------------------------------------------------------------------------
// Build the details panel and connect its local GTK signals.
// The view must remain at the same address for the lifetime of the panel.
// -----------------------------------------------------------------------------
GtkWidget *package_details_view_create(PackageDetailsView &view);

// -----------------------------------------------------------------------------
// Show package information or replace it with a loading, error, or empty message.
// -----------------------------------------------------------------------------
void package_details_view_show_info(PackageDetailsView &view, const PackageInfoPresentation &info);
void package_details_view_show_info_message(PackageDetailsView &view, const char *text);

// -----------------------------------------------------------------------------
// Hide the description header and disable copying without replacing the displayed text.
// -----------------------------------------------------------------------------
void package_details_view_clear_info_header(PackageDetailsView &view);

// -----------------------------------------------------------------------------
// Set the status badge text, or hide the badge when no text is supplied.
// -----------------------------------------------------------------------------
void package_details_view_set_status_text(PackageDetailsView &view, const char *status_text);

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
// Replace dependencies and their links together. Messages have no links.
// -----------------------------------------------------------------------------
void package_details_view_show_dependencies(PackageDetailsView &view,
                                            const char *text,
                                            const std::vector<PackageRequirementLink> &links = {});

// -----------------------------------------------------------------------------
// Disable links when the selected package is cleared without replacing the text.
// -----------------------------------------------------------------------------
void package_details_view_clear_requirement_links(PackageDetailsView &view);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
