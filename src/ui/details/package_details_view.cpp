// -----------------------------------------------------------------------------
// src/ui/details/package_details_view.cpp
// Package details panel construction and local GTK behavior
// -----------------------------------------------------------------------------
#include "ui/details/package_details_view.hpp"

#include "i18n.hpp"
#include "ui/common/ui_helpers.hpp"

#include <string>

// -----------------------------------------------------------------------------
// Create selectable read-only text view inside a scrolled window.
// -----------------------------------------------------------------------------
static GtkWidget *
create_scrolled_text_view(const char *text, GtkWrapMode wrap_mode, GtkTextBuffer **out_buffer)
{
  GtkWidget *scrolled = gtk_scrolled_window_new();
  gtk_widget_set_hexpand(scrolled, TRUE);
  gtk_widget_set_vexpand(scrolled, TRUE);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);

  GtkWidget *view = gtk_text_view_new();
  gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
  gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(view), FALSE);
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), wrap_mode);
  gtk_widget_set_focusable(view, TRUE);
  gtk_widget_set_margin_start(view, 10);
  gtk_widget_set_margin_end(view, 10);
  gtk_widget_set_margin_top(view, 10);
  gtk_widget_set_margin_bottom(view, 10);

  GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
  gtk_text_buffer_set_text(buffer, text, -1);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), view);

  if (out_buffer) {
    *out_buffer = buffer;
  }

  return scrolled;
}

// -----------------------------------------------------------------------------
// Create one path label for a visible file list row.
// -----------------------------------------------------------------------------
static void
setup_file_list_item(GtkSignalListItemFactory *, GtkListItem *item, gpointer)
{
  GtkWidget *label = gtk_label_new(nullptr);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_widget_set_margin_start(label, 10);
  gtk_widget_set_margin_end(label, 10);
  gtk_list_item_set_child(item, label);
}

// -----------------------------------------------------------------------------
// Set a recycled file list row to its current path.
// -----------------------------------------------------------------------------
static void
bind_file_list_item(GtkSignalListItemFactory *, GtkListItem *item, gpointer)
{
  GtkStringObject *path = GTK_STRING_OBJECT(gtk_list_item_get_item(item));
  GtkWidget *label = gtk_list_item_get_child(item);
  gtk_label_set_text(GTK_LABEL(label), gtk_string_object_get_string(path));
}

// -----------------------------------------------------------------------------
// Copy the selected path without copying the entire file list.
// -----------------------------------------------------------------------------
static void
copy_selected_file_path(GtkListView *view, guint position)
{
  GtkSingleSelection *selection = GTK_SINGLE_SELECTION(gtk_list_view_get_model(view));
  GListModel *model = gtk_single_selection_get_model(selection);
  GtkStringObject *item = GTK_STRING_OBJECT(g_list_model_get_item(model, position));
  if (!item) {
    return;
  }

  GdkClipboard *clipboard = gdk_display_get_clipboard(gtk_widget_get_display(GTK_WIDGET(view)));
  gdk_clipboard_set_text(clipboard, gtk_string_object_get_string(item));
  g_object_unref(item);
}

// -----------------------------------------------------------------------------
// Update the visible file paths when the filter text changes.
// -----------------------------------------------------------------------------
static void
on_file_search_changed(GtkSearchEntry *entry, gpointer user_data)
{
  GtkStringFilter *filter = GTK_STRING_FILTER(user_data);
  gtk_string_filter_set_search(filter, gtk_editable_get_text(GTK_EDITABLE(entry)));
}

// -----------------------------------------------------------------------------
// Copy the selected file from the keyboard.
// -----------------------------------------------------------------------------
static gboolean
on_file_list_key_pressed(GtkEventControllerKey *, guint keyval, guint, GdkModifierType state, gpointer user_data)
{
  GdkModifierType modifiers = static_cast<GdkModifierType>(state & gtk_accelerator_get_default_mod_mask());
  if (modifiers != GDK_CONTROL_MASK || gdk_keyval_to_lower(keyval) != GDK_KEY_c) {
    return FALSE;
  }

  GtkListView *view = GTK_LIST_VIEW(user_data);
  GtkSingleSelection *selection = GTK_SINGLE_SELECTION(gtk_list_view_get_model(view));
  guint position = gtk_single_selection_get_selected(selection);
  if (position == GTK_INVALID_LIST_POSITION) {
    return FALSE;
  }

  copy_selected_file_path(view, position);
  return TRUE;
}

// -----------------------------------------------------------------------------
// Show matching and total file counts while the Files tab is filtered.
// -----------------------------------------------------------------------------
static void
update_files_count(PackageDetailsView *view)
{
  if (!view->files_total_count) {
    return;
  }

  size_t total = *view->files_total_count;
  size_t matching = total == 0 ? 0 : g_list_model_get_n_items(G_LIST_MODEL(view->filtered_files_model));
  bool filtering = total > 0 && gtk_filter_list_model_get_pending(view->filtered_files_model) > 0;
  std::string text;
  if (filtering) {
    text = dnfui_i18n_format_two_counts(matching, total, "%zu of %zu file (filtering)", "%zu of %zu files (filtering)");
  } else {
    text = dnfui_i18n_format_two_counts(matching, total, "%zu of %zu file", "%zu of %zu files");
  }
  gtk_label_set_text(view->files_count_label, text.c_str());
}

// -----------------------------------------------------------------------------
// Refresh the file count after either file model changes.
// -----------------------------------------------------------------------------
static void
on_files_model_changed(GListModel *, guint, guint, guint, gpointer user_data)
{
  update_files_count(static_cast<PackageDetailsView *>(user_data));
}

// -----------------------------------------------------------------------------
// Refresh the file count when incremental filtering finishes.
// -----------------------------------------------------------------------------
static void
on_files_filter_pending_changed(GObject *, GParamSpec *, gpointer user_data)
{
  update_files_count(static_cast<PackageDetailsView *>(user_data));
}

// -----------------------------------------------------------------------------
// Replace the file list in one model update.
// -----------------------------------------------------------------------------
static void
set_files_text(GtkStringList *model, const char *text)
{
  if (!model) {
    return;
  }

  char **lines = g_strsplit(text ? text : "", "\n", -1);
  std::vector<const char *> entries;
  for (char **line = lines; *line; ++line) {
    if ((*line)[0] == '\0' && line[1] == nullptr) {
      break;
    }
    entries.push_back(*line);
  }
  entries.push_back(nullptr);

  guint current_count = g_list_model_get_n_items(G_LIST_MODEL(model));
  gtk_string_list_splice(model, 0, current_count, entries.data());
  g_strfreev(lines);
}

// -----------------------------------------------------------------------------
// Replace the file list with individual paths from the backend.
// -----------------------------------------------------------------------------
static void
set_files_paths(GtkStringList *model, const std::vector<std::string> &paths)
{
  std::vector<const char *> entries;
  entries.reserve(paths.size() + 1);
  for (const std::string &path : paths) {
    entries.push_back(path.c_str());
  }
  entries.push_back(nullptr);

  guint current_count = g_list_model_get_n_items(G_LIST_MODEL(model));
  gtk_string_list_splice(model, 0, current_count, entries.data());
}

// -----------------------------------------------------------------------------
// Show a message and reset the file filter and count.
// -----------------------------------------------------------------------------
void
package_details_view_show_files_message(PackageDetailsView &view, const char *text)
{
  view.files_total_count.reset();
  gtk_widget_set_visible(GTK_WIDGET(view.files_count_label), FALSE);
  gtk_widget_set_sensitive(GTK_WIDGET(view.files_search_entry), FALSE);
  set_files_text(view.files_model, text);
  gtk_editable_set_text(GTK_EDITABLE(view.files_search_entry), "");
  GtkFilter *filter = gtk_filter_list_model_get_filter(view.filtered_files_model);
  gtk_string_filter_set_search(GTK_STRING_FILTER(filter), nullptr);
}

// -----------------------------------------------------------------------------
// Show the paths and update the count even when the model did not change.
// -----------------------------------------------------------------------------
void
package_details_view_show_files(PackageDetailsView &view, const std::vector<std::string> &paths, const char *empty_text)
{
  view.files_total_count = paths.size();
  if (paths.empty()) {
    set_files_text(view.files_model, empty_text);
  } else {
    set_files_paths(view.files_model, paths);
  }
  update_files_count(&view);
  gtk_widget_set_visible(GTK_WIDGET(view.files_count_label), TRUE);
  gtk_widget_set_sensitive(GTK_WIDGET(view.files_search_entry), !paths.empty());
}

// -----------------------------------------------------------------------------
// Make the project website a link when the package supplies a web address.
// -----------------------------------------------------------------------------
static void
set_website_label(GtkLabel *label, const std::string &website)
{
  GUri *uri = g_uri_parse(website.c_str(), G_URI_FLAGS_ENCODED, nullptr);
  bool is_web_address = false;
  if (uri) {
    const char *scheme = g_uri_get_scheme(uri);
    const char *host = g_uri_get_host(uri);
    is_web_address = host && *host && (g_str_equal(scheme, "http") || g_str_equal(scheme, "https"));
    g_uri_unref(uri);
  }
  if (!is_web_address) {
    gtk_label_set_text(label, website.c_str());
    return;
  }

  char *markup = g_markup_printf_escaped("<a href=\"%s\">%s</a>", website.c_str(), website.c_str());
  gtk_label_set_markup(label, markup);
  g_free(markup);
}

// -----------------------------------------------------------------------------
// Remove the previous package's metadata rows.
// -----------------------------------------------------------------------------
static void
clear_details_grid(GtkGrid *grid)
{
  while (GtkWidget *child = gtk_widget_get_first_child(GTK_WIDGET(grid))) {
    gtk_grid_remove(grid, child);
  }
}

// -----------------------------------------------------------------------------
// Show metadata as aligned field names and selectable values.
// -----------------------------------------------------------------------------
static void
show_details_fields(PackageDetailsView &view, const PackageInfoPresentation &info)
{
  clear_details_grid(view.details_grid);
  gtk_widget_set_visible(GTK_WIDGET(view.details_message_label), FALSE);
  int row = 0;
  for (const auto &field : info.fields) {
    GtkWidget *name = gtk_label_new(nullptr);
    char *markup = g_markup_printf_escaped("<b>%s</b>", field.label.c_str());
    gtk_label_set_markup(GTK_LABEL(name), markup);
    g_free(markup);
    gtk_label_set_xalign(GTK_LABEL(name), 0.0f);
    gtk_label_set_yalign(GTK_LABEL(name), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(name), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(name), PANGO_WRAP_WORD_CHAR);

    GtkWidget *value = gtk_label_new(field.value.c_str());
    gtk_label_set_xalign(GTK_LABEL(value), 0.0f);
    gtk_label_set_yalign(GTK_LABEL(value), 0.0f);
    gtk_label_set_selectable(GTK_LABEL(value), TRUE);
    gtk_label_set_wrap(GTK_LABEL(value), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(value), PANGO_WRAP_WORD_CHAR);
    gtk_widget_set_hexpand(value, TRUE);
    if (field.is_website) {
      set_website_label(GTK_LABEL(value), field.value);
    }

    gtk_grid_attach(view.details_grid, name, 0, row, 1, 1);
    gtk_grid_attach(view.details_grid, value, 1, row, 1, 1);
    ++row;
  }
  gtk_widget_set_visible(GTK_WIDGET(view.details_grid), TRUE);
}

// -----------------------------------------------------------------------------
// Update the description header and Copy Description button together.
// -----------------------------------------------------------------------------
static void
set_description_header(PackageDetailsView &view, const std::string &name, const std::string &summary)
{
  gtk_label_set_text(view.description_name_label, name.c_str());
  gtk_label_set_text(view.description_summary_label, summary.c_str());
  gtk_widget_set_visible(view.description_header, !name.empty());
  gtk_widget_set_sensitive(GTK_WIDGET(view.copy_description_button), !name.empty());
}

// -----------------------------------------------------------------------------
// Show the loaded description and package metadata.
// -----------------------------------------------------------------------------
void
package_details_view_show_info(PackageDetailsView &view, const PackageInfoPresentation &info)
{
  if (info.name.empty()) {
    package_details_view_show_info_message(view, info.full_text.c_str());
    return;
  }

  set_description_header(view, info.name, info.summary);
  gtk_text_buffer_set_text(view.description_buffer, info.description.c_str(), -1);
  show_details_fields(view, info);
}

// -----------------------------------------------------------------------------
// Hide the description header while keeping the displayed text.
// -----------------------------------------------------------------------------
void
package_details_view_clear_info_header(PackageDetailsView &view)
{
  set_description_header(view, "", "");
}

// -----------------------------------------------------------------------------
// Show a loading, error, or empty message in both information tabs.
// -----------------------------------------------------------------------------
void
package_details_view_show_info_message(PackageDetailsView &view, const char *text)
{
  package_details_view_clear_info_header(view);
  gtk_text_buffer_set_text(view.description_buffer, text, -1);
  clear_details_grid(view.details_grid);
  gtk_widget_set_visible(GTK_WIDGET(view.details_grid), FALSE);
  gtk_label_set_text(view.details_message_label, text);
  gtk_widget_set_visible(GTK_WIDGET(view.details_message_label), TRUE);
}

// -----------------------------------------------------------------------------
// Show or hide the selected package Status label in the Description tab.
// -----------------------------------------------------------------------------
void
package_details_view_set_status_text(PackageDetailsView &view, const char *status_text)
{
  if (!view.details_status_box || !view.details_status_label) {
    return;
  }

  if (!status_text || !*status_text) {
    gtk_label_set_text(view.details_status_label, "");
    gtk_widget_set_visible(view.details_status_box, FALSE);
    return;
  }

  gtk_label_set_text(view.details_status_label, status_text);
  gtk_widget_set_visible(view.details_status_box, TRUE);
}

static void
on_copy_description_clicked(GtkButton *button, gpointer user_data)
{
  PackageDetailsView *view = static_cast<PackageDetailsView *>(user_data);
  if (!view || !view->description_name_label || !view->description_summary_label || !view->description_buffer) {
    return;
  }

  GtkTextIter start;
  GtkTextIter end;
  gtk_text_buffer_get_bounds(view->description_buffer, &start, &end);
  char *description = gtk_text_buffer_get_text(view->description_buffer, &start, &end, FALSE);

  std::string text = gtk_label_get_text(view->description_name_label);
  const char *summary = gtk_label_get_text(view->description_summary_label);
  if (*summary) {
    text += "\n";
    text += summary;
  }
  if (*description) {
    text += "\n\n";
    text += description;
  }

  GdkClipboard *clipboard = gdk_display_get_clipboard(gtk_widget_get_display(GTK_WIDGET(button)));
  gdk_clipboard_set_text(clipboard, text.c_str());
  g_free(description);
}

// -----------------------------------------------------------------------------
// Mark requirements that can open a provider search.
// -----------------------------------------------------------------------------
static void
apply_requirement_link_tags(GtkTextBuffer *buffer, const std::vector<PackageRequirementLink> &links)
{
  GtkTextTagTable *table = gtk_text_buffer_get_tag_table(buffer);
  GtkTextTag *tag = gtk_text_tag_table_lookup(table, "requirement-link");
  if (!tag) {
    return;
  }

  for (const auto &link : links) {
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_iter_at_offset(buffer, &start, link.start);
    gtk_text_buffer_get_iter_at_offset(buffer, &end, link.end);
    gtk_text_buffer_apply_tag(buffer, tag, &start, &end);
  }
}

// -----------------------------------------------------------------------------
// Emphasize the section headings without changing the displayed text.
// -----------------------------------------------------------------------------
static void
apply_dependency_heading_tags(GtkTextBuffer *buffer, const std::vector<int> &heading_offsets)
{
  for (int offset : heading_offsets) {
    GtkTextIter start;
    gtk_text_buffer_get_iter_at_offset(buffer, &start, offset);
    GtkTextIter end = start;
    gtk_text_iter_forward_to_line_end(&end);
    gtk_text_buffer_apply_tag_by_name(buffer, "dependency-heading", &start, &end);
  }
}

// -----------------------------------------------------------------------------
// Find the linked requirement under a position in the Dependencies tab.
// -----------------------------------------------------------------------------
static const PackageRequirementLink *
requirement_link_at_position(PackageDetailsView *details, gdouble x, gdouble y)
{
  GtkTextView *view = details->deps_view;
  int buffer_x = 0;
  int buffer_y = 0;
  gtk_text_view_window_to_buffer_coords(
      view, GTK_TEXT_WINDOW_WIDGET, static_cast<int>(x), static_cast<int>(y), &buffer_x, &buffer_y);

  GtkTextIter iter;
  if (!gtk_text_view_get_iter_at_position(view, &iter, nullptr, buffer_x, buffer_y)) {
    return nullptr;
  }

  int offset = gtk_text_iter_get_offset(&iter);
  for (const auto &link : details->requirement_links) {
    if (offset >= link.start && offset < link.end) {
      return &link;
    }
  }
  return nullptr;
}

// -----------------------------------------------------------------------------
// The application decides whether another search can be started.
// -----------------------------------------------------------------------------
static bool
requirement_search_available(const PackageDetailsView *details)
{
  return details->requirement_activated && details->requirement_search_available &&
      details->requirement_search_available();
}

// -----------------------------------------------------------------------------
// Show the pointer cursor only over linked requirements.
// -----------------------------------------------------------------------------
static void
on_requirement_motion(GtkEventControllerMotion *, gdouble x, gdouble y, gpointer user_data)
{
  PackageDetailsView *details = static_cast<PackageDetailsView *>(user_data);
  GtkWidget *view = GTK_WIDGET(details->deps_view);
  bool linked = requirement_search_available(details) && requirement_link_at_position(details, x, y);
  const char *cursor_name = linked ? "pointer" : "text";
  GdkCursor *current = gtk_widget_get_cursor(view);
  if (g_strcmp0(current ? gdk_cursor_get_name(current) : nullptr, cursor_name) != 0) {
    gtk_widget_set_cursor_from_name(view, cursor_name);
  }
}

// -----------------------------------------------------------------------------
// Restore the usual cursor when the pointer leaves the Dependencies tab.
// -----------------------------------------------------------------------------
static void
on_requirement_motion_left(GtkEventControllerMotion *, gpointer user_data)
{
  PackageDetailsView *details = static_cast<PackageDetailsView *>(user_data);
  gtk_widget_set_cursor_from_name(GTK_WIDGET(details->deps_view), nullptr);
}

// -----------------------------------------------------------------------------
// Clear a pending click when the displayed dependencies change.
// -----------------------------------------------------------------------------
static void
on_dependencies_changed(GtkTextBuffer *, gpointer user_data)
{
  PackageDetailsView *details = static_cast<PackageDetailsView *>(user_data);
  details->pressed_requirement_start = -1;
  gtk_widget_set_cursor_from_name(GTK_WIDGET(details->deps_view), "text");
}

// -----------------------------------------------------------------------------
// Record where a link click began.
// -----------------------------------------------------------------------------
static void
on_requirement_pressed(GtkGestureClick *, gint n_press, gdouble x, gdouble y, gpointer user_data)
{
  PackageDetailsView *details = static_cast<PackageDetailsView *>(user_data);
  details->pressed_requirement_start = -1;
  if (n_press != 1 || !requirement_search_available(details)) {
    return;
  }

  const PackageRequirementLink *link = requirement_link_at_position(details, x, y);
  if (link) {
    details->pressed_requirement_start = link->start;
    details->pressed_requirement_x = static_cast<int>(x);
    details->pressed_requirement_y = static_cast<int>(y);
  }
}

// -----------------------------------------------------------------------------
// Find packages that provide a clicked requirement.
// -----------------------------------------------------------------------------
static void
on_requirement_released(GtkGestureClick *, gint n_press, gdouble x, gdouble y, gpointer user_data)
{
  PackageDetailsView *details = static_cast<PackageDetailsView *>(user_data);
  int pressed_start = details->pressed_requirement_start;
  details->pressed_requirement_start = -1;
  if (n_press != 1 || pressed_start < 0 || !requirement_search_available(details) ||
      gtk_drag_check_threshold(GTK_WIDGET(details->deps_view),
                               details->pressed_requirement_x,
                               details->pressed_requirement_y,
                               static_cast<int>(x),
                               static_cast<int>(y))) {
    return;
  }

  const PackageRequirementLink *link = requirement_link_at_position(details, x, y);
  if (!link || link->start != pressed_start) {
    return;
  }

  std::string requirement = link->requirement;
  details->requirement_activated(requirement);
}

// -----------------------------------------------------------------------------
// Connect provider links in the Dependencies tab.
// -----------------------------------------------------------------------------
static void
connect_requirement_links(PackageDetailsView &view)
{
  GtkGesture *click = gtk_gesture_click_new();
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click), GTK_PHASE_CAPTURE);
  g_signal_connect(click, "pressed", G_CALLBACK(on_requirement_pressed), &view);
  g_signal_connect(click, "released", G_CALLBACK(on_requirement_released), &view);
  gtk_widget_add_controller(GTK_WIDGET(view.deps_view), GTK_EVENT_CONTROLLER(click));

  GtkEventController *motion = gtk_event_controller_motion_new();
  g_signal_connect(motion, "motion", G_CALLBACK(on_requirement_motion), &view);
  g_signal_connect(motion, "leave", G_CALLBACK(on_requirement_motion_left), &view);
  gtk_widget_add_controller(GTK_WIDGET(view.deps_view), motion);
  g_signal_connect(view.deps_buffer, "changed", G_CALLBACK(on_dependencies_changed), &view);
}

// -----------------------------------------------------------------------------
// Disable links while retaining the displayed text.
// -----------------------------------------------------------------------------
void
package_details_view_clear_requirement_links(PackageDetailsView &view)
{
  view.requirement_links.clear();
  view.pressed_requirement_start = -1;
  GtkTextIter start;
  GtkTextIter end;
  gtk_text_buffer_get_bounds(view.deps_buffer, &start, &end);
  gtk_text_buffer_remove_tag_by_name(view.deps_buffer, "requirement-link", &start, &end);
  gtk_widget_set_cursor_from_name(GTK_WIDGET(view.deps_view), "text");
}

// -----------------------------------------------------------------------------
// Replace the text and apply links belonging to the new package.
// -----------------------------------------------------------------------------
void
package_details_view_show_dependencies(PackageDetailsView &view,
                                       const char *text,
                                       const std::vector<PackageRequirementLink> &links,
                                       const std::vector<int> &heading_offsets)
{
  package_details_view_clear_requirement_links(view);
  gtk_text_buffer_set_text(view.deps_buffer, text ? text : "", -1);
  view.requirement_links = links;
  apply_requirement_link_tags(view.deps_buffer, view.requirement_links);
  apply_dependency_heading_tags(view.deps_buffer, heading_offsets);
}

// -----------------------------------------------------------------------------
// Build the package details panel.
// -----------------------------------------------------------------------------
GtkWidget *
package_details_view_create(PackageDetailsView &view)
{
  // Details panel.
  GtkWidget *details_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_hexpand(details_panel, TRUE);
  gtk_widget_set_vexpand(details_panel, TRUE);

  GtkWidget *details_stack = gtk_stack_new();
  gtk_stack_set_transition_type(GTK_STACK(details_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
  gtk_widget_set_hexpand(details_stack, TRUE);
  gtk_widget_set_vexpand(details_stack, TRUE);
  view.details_stack = GTK_STACK(details_stack);

  GtkWidget *details_switcher = gtk_stack_switcher_new();
  gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(details_switcher), GTK_STACK(details_stack));
  gtk_widget_add_css_class(details_switcher, "details-switcher");

  gtk_box_append(GTK_BOX(details_panel), ui_helpers_create_horizontal_scroller(details_switcher));
  gtk_box_append(GTK_BOX(details_panel), details_stack);

  // Package description tab.
  GtkWidget *description_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_hexpand(description_box, TRUE);
  gtk_widget_set_vexpand(description_box, TRUE);

  GtkWidget *description_header = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  gtk_widget_set_margin_start(description_header, 10);
  gtk_widget_set_margin_end(description_header, 10);
  gtk_widget_set_margin_top(description_header, 4);
  gtk_widget_set_margin_bottom(description_header, 4);
  gtk_widget_set_visible(description_header, FALSE);
  gtk_box_append(GTK_BOX(description_box), description_header);
  view.description_header = description_header;

  GtkWidget *description_heading = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_append(GTK_BOX(description_header), description_heading);

  GtkWidget *description_name_label = gtk_label_new(nullptr);
  gtk_label_set_xalign(GTK_LABEL(description_name_label), 0.0f);
  gtk_label_set_selectable(GTK_LABEL(description_name_label), TRUE);
  gtk_label_set_wrap(GTK_LABEL(description_name_label), TRUE);
  gtk_label_set_wrap_mode(GTK_LABEL(description_name_label), PANGO_WRAP_WORD_CHAR);
  gtk_widget_set_hexpand(description_name_label, TRUE);
  gtk_widget_add_css_class(description_name_label, "package-info-name");
  gtk_box_append(GTK_BOX(description_heading), description_name_label);
  view.description_name_label = GTK_LABEL(description_name_label);

  GtkWidget *copy_description_button = gtk_button_new_with_label(_("Copy Description"));
  gtk_widget_add_css_class(copy_description_button, "flat");
  gtk_widget_set_tooltip_text(copy_description_button, _("Copy the title, summary, and description."));
  gtk_widget_set_sensitive(copy_description_button, FALSE);
  gtk_widget_set_valign(copy_description_button, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(description_heading), copy_description_button);
  view.copy_description_button = GTK_BUTTON(copy_description_button);

  GtkWidget *description_summary_label = gtk_label_new(nullptr);
  gtk_label_set_xalign(GTK_LABEL(description_summary_label), 0.0f);
  gtk_label_set_selectable(GTK_LABEL(description_summary_label), TRUE);
  gtk_label_set_wrap(GTK_LABEL(description_summary_label), TRUE);
  gtk_widget_add_css_class(description_summary_label, "package-info-summary");
  gtk_box_append(GTK_BOX(description_header), description_summary_label);
  view.description_summary_label = GTK_LABEL(description_summary_label);

  GtkWidget *details_status_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  gtk_widget_set_margin_start(details_status_box, 8);
  gtk_widget_set_margin_end(details_status_box, 8);
  gtk_widget_set_margin_top(details_status_box, 6);
  gtk_widget_set_margin_bottom(details_status_box, 6);
  gtk_widget_set_halign(details_status_box, GTK_ALIGN_START);
  gtk_widget_add_css_class(details_status_box, "package-status");
  gtk_widget_set_visible(details_status_box, FALSE);
  view.details_status_box = details_status_box;
  gtk_box_append(GTK_BOX(description_box), details_status_box);

  GtkWidget *details_status_icon = gtk_image_new();
  gtk_image_set_pixel_size(GTK_IMAGE(details_status_icon), 14);
  gtk_widget_add_css_class(details_status_icon, "package-status-icon");
  gtk_box_append(GTK_BOX(details_status_box), details_status_icon);

  GtkWidget *details_status_label = gtk_label_new(NULL);
  gtk_label_set_ellipsize(GTK_LABEL(details_status_label), PANGO_ELLIPSIZE_END);
  gtk_label_set_xalign(GTK_LABEL(details_status_label), 0.0f);
  view.details_status_label = GTK_LABEL(details_status_label);
  gtk_box_append(GTK_BOX(details_status_box), details_status_label);
  g_object_set_data(G_OBJECT(details_status_box), "package-status-label", details_status_label);
  g_object_set_data(G_OBJECT(details_status_box), "package-status-icon", details_status_icon);

  GtkTextBuffer *description_buffer = NULL;
  GtkWidget *scrolled_description =
      create_scrolled_text_view(_("Select a package for details."), GTK_WRAP_WORD, &description_buffer);
  view.description_buffer = description_buffer;
  gtk_box_append(GTK_BOX(description_box), scrolled_description);

  gtk_stack_add_titled(GTK_STACK(details_stack), description_box, "description", _("Description"));

  // Package details tab.
  GtkWidget *scrolled_details = gtk_scrolled_window_new();
  gtk_widget_set_hexpand(scrolled_details, TRUE);
  gtk_widget_set_vexpand(scrolled_details, TRUE);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled_details), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);

  GtkWidget *details_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_margin_start(details_box, 10);
  gtk_widget_set_margin_end(details_box, 10);
  gtk_widget_set_margin_top(details_box, 10);
  gtk_widget_set_margin_bottom(details_box, 10);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled_details), details_box);

  GtkWidget *details_message_label = gtk_label_new(_("Select a package for details."));
  gtk_label_set_selectable(GTK_LABEL(details_message_label), TRUE);
  gtk_label_set_wrap(GTK_LABEL(details_message_label), TRUE);
  gtk_label_set_wrap_mode(GTK_LABEL(details_message_label), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_xalign(GTK_LABEL(details_message_label), 0.0f);
  gtk_label_set_yalign(GTK_LABEL(details_message_label), 0.0f);
  gtk_box_append(GTK_BOX(details_box), details_message_label);
  view.details_message_label = GTK_LABEL(details_message_label);

  GtkWidget *details_grid = gtk_grid_new();
  gtk_grid_set_column_spacing(GTK_GRID(details_grid), 20);
  gtk_grid_set_row_spacing(GTK_GRID(details_grid), 6);
  gtk_widget_set_visible(details_grid, FALSE);
  gtk_box_append(GTK_BOX(details_box), details_grid);
  view.details_grid = GTK_GRID(details_grid);

  gtk_stack_add_titled(GTK_STACK(details_stack), scrolled_details, "common", _("Details"));

  // File list tab.
  GtkWidget *files_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_hexpand(files_box, TRUE);
  gtk_widget_set_vexpand(files_box, TRUE);

  GtkWidget *files_search_entry = gtk_search_entry_new();
  gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(files_search_entry), _("Filter files..."));
  gtk_widget_set_sensitive(files_search_entry, FALSE);
  gtk_widget_set_hexpand(files_search_entry, TRUE);
  gtk_widget_set_margin_start(files_search_entry, 6);
  gtk_widget_set_margin_end(files_search_entry, 6);
  gtk_widget_set_margin_top(files_search_entry, 4);
  gtk_widget_set_margin_bottom(files_search_entry, 4);
  view.files_search_entry = GTK_SEARCH_ENTRY(files_search_entry);

  GtkWidget *files_count_label = gtk_label_new(NULL);
  gtk_widget_set_margin_end(files_count_label, 6);
  gtk_widget_set_visible(files_count_label, FALSE);
  view.files_count_label = GTK_LABEL(files_count_label);

  GtkWidget *files_search_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_box_append(GTK_BOX(files_search_row), files_search_entry);
  gtk_box_append(GTK_BOX(files_search_row), files_count_label);
  gtk_box_append(GTK_BOX(files_box), files_search_row);

  GtkWidget *scrolled_files = gtk_scrolled_window_new();
  gtk_widget_set_hexpand(scrolled_files, TRUE);
  gtk_widget_set_vexpand(scrolled_files, TRUE);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled_files), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_box_append(GTK_BOX(files_box), scrolled_files);

  GtkStringList *files_model = gtk_string_list_new(nullptr);
  gtk_string_list_append(files_model, _("Select an installed package to view its file list."));
  view.files_model = files_model;

  GtkExpression *path_expression = gtk_property_expression_new(GTK_TYPE_STRING_OBJECT, nullptr, "string");
  GtkStringFilter *files_filter = gtk_string_filter_new(path_expression);
  gtk_string_filter_set_match_mode(files_filter, GTK_STRING_FILTER_MATCH_MODE_SUBSTRING);
  gtk_string_filter_set_ignore_case(files_filter, TRUE);
  g_signal_connect_object(
      files_search_entry, "search-changed", G_CALLBACK(on_file_search_changed), files_filter, G_CONNECT_DEFAULT);

  GtkFilterListModel *filtered_files = gtk_filter_list_model_new(G_LIST_MODEL(files_model), GTK_FILTER(files_filter));
  gtk_filter_list_model_set_incremental(filtered_files, TRUE);
  view.filtered_files_model = filtered_files;

  GtkSingleSelection *files_selection = gtk_single_selection_new(G_LIST_MODEL(filtered_files));
  gtk_single_selection_set_autoselect(files_selection, FALSE);
  gtk_single_selection_set_can_unselect(files_selection, TRUE);

  GtkListItemFactory *files_factory = gtk_signal_list_item_factory_new();
  g_signal_connect(files_factory, "setup", G_CALLBACK(setup_file_list_item), nullptr);
  g_signal_connect(files_factory, "bind", G_CALLBACK(bind_file_list_item), nullptr);

  GtkWidget *files_view = gtk_list_view_new(GTK_SELECTION_MODEL(files_selection), files_factory);
  gtk_widget_set_hexpand(files_view, TRUE);
  gtk_widget_set_vexpand(files_view, TRUE);
  gtk_widget_set_focusable(files_view, TRUE);
  gtk_widget_set_margin_top(files_view, 4);
  gtk_widget_set_margin_bottom(files_view, 10);

  GtkEventController *copy_key = GTK_EVENT_CONTROLLER(gtk_event_controller_key_new());
  gtk_event_controller_set_propagation_phase(copy_key, GTK_PHASE_CAPTURE);
  g_signal_connect(copy_key, "key-pressed", G_CALLBACK(on_file_list_key_pressed), files_view);
  gtk_widget_add_controller(files_view, copy_key);

  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled_files), files_view);

  gtk_stack_add_titled(GTK_STACK(details_stack), files_box, "files", _("Files"));

  // Dependencies tab.
  GtkTextBuffer *deps_buffer = NULL;
  GtkWidget *scrolled_deps =
      create_scrolled_text_view(_("Select a package to view dependencies."), GTK_WRAP_WORD, &deps_buffer);
  view.deps_buffer = deps_buffer;
  view.deps_view = GTK_TEXT_VIEW(gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(scrolled_deps)));
  gtk_text_buffer_create_tag(
      deps_buffer, "dependency-heading", "weight", PANGO_WEIGHT_BOLD, "pixels-below-lines", 3, nullptr);
  gtk_text_buffer_create_tag(deps_buffer, "requirement-link", "underline", PANGO_UNDERLINE_SINGLE, nullptr);
  connect_requirement_links(view);

  gtk_stack_add_titled(GTK_STACK(details_stack), scrolled_deps, "dependencies", _("Dependencies"));

  // Changelog tab.
  GtkTextBuffer *changelog_buffer = NULL;
  GtkWidget *scrolled_changelog =
      create_scrolled_text_view(_("Select a package to view its changelog."), GTK_WRAP_WORD, &changelog_buffer);
  view.changelog_buffer = changelog_buffer;

  gtk_stack_add_titled(GTK_STACK(details_stack), scrolled_changelog, "changelog", _("Changelog"));

  g_signal_connect(view.copy_description_button, "clicked", G_CALLBACK(on_copy_description_clicked), &view);
  g_signal_connect(view.files_model, "items-changed", G_CALLBACK(on_files_model_changed), &view);
  g_signal_connect(view.filtered_files_model, "items-changed", G_CALLBACK(on_files_model_changed), &view);
  g_signal_connect(view.filtered_files_model, "notify::pending", G_CALLBACK(on_files_filter_pending_changed), &view);

  return details_panel;
}
