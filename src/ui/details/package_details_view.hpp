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

// Widget and model pointers are borrowed from the panel created by package_details_view_create.
struct PackageDetailsView {
  GtkStack *details_stack = nullptr;
  GtkWidget *details_status_box = nullptr;
  GtkLabel *details_status_label = nullptr;
  GtkWidget *description_header = nullptr;
  GtkLabel *description_name_label = nullptr;
  GtkLabel *description_summary_label = nullptr;
  GtkButton *copy_description_button = nullptr;
  GtkTextBuffer *description_buffer = nullptr;
  GtkGrid *details_grid = nullptr;
  GtkLabel *details_message_label = nullptr;
  GtkStringList *files_model = nullptr;
  GtkFilterListModel *filtered_files_model = nullptr;
  GtkSearchEntry *files_search_entry = nullptr;
  GtkLabel *files_count_label = nullptr;
  // No value means a status message is displayed. Zero means the loaded package has no files.
  std::optional<size_t> files_total_count;
  GtkTextBuffer *deps_buffer = nullptr;
  GtkTextView *deps_view = nullptr;
  std::vector<PackageRequirementLink> requirement_links;
  // Remember the link and press position to distinguish a click from selecting text.
  int pressed_requirement_start = -1;
  int pressed_requirement_x = 0;
  int pressed_requirement_y = 0;
  // Leave search availability and execution to the window so the view does not manage package queries.
  std::function<bool()> requirement_search_available;
  std::function<void(const std::string &)> requirement_activated;
  GtkTextBuffer *changelog_buffer = nullptr;
};

// IMPORTANT: Keep view at a stable address until the panel and its connected callbacks are destroyed.
GtkWidget *package_details_view_create(PackageDetailsView &view);

void package_details_view_show_info(PackageDetailsView &view, const PackageInfoPresentation &info);
void package_details_view_show_info_message(PackageDetailsView &view, const char *text);

// Keep the description readable after losing selection, but disable copying the full package description.
void package_details_view_clear_info_header(PackageDetailsView &view);

// A null or empty status hides the badge.
void package_details_view_set_status_text(PackageDetailsView &view, const char *status_text);

// Reset the previous file filter and hide the count while displaying a status message.
void package_details_view_show_files_message(PackageDetailsView &view, const char *text);

// Preserve individual paths, including filenames containing newlines.
// Show empty_text with a zero file count when paths is empty.
void package_details_view_show_files(PackageDetailsView &view,
                                     const std::vector<std::string> &paths,
                                     const char *empty_text);

// Link ranges and heading offsets refer to characters in text, not UTF-8 bytes.
void package_details_view_show_dependencies(PackageDetailsView &view,
                                            const char *text,
                                            const std::vector<PackageRequirementLink> &links = {},
                                            const std::vector<int> &heading_offsets = {});

// Leave the dependency text and headings readable after the selection is lost, but disable provider searches.
void package_details_view_clear_requirement_links(PackageDetailsView &view);
