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

  GtkWidget *details_label = gtk_label_new(_("Select a package for details."));
  gtk_label_set_selectable(GTK_LABEL(details_label), TRUE);
  gtk_label_set_wrap(GTK_LABEL(details_label), TRUE);
  gtk_label_set_wrap_mode(GTK_LABEL(details_label), PANGO_WRAP_WORD_CHAR);
  gtk_label_set_xalign(GTK_LABEL(details_label), 0.0f);
  gtk_label_set_yalign(GTK_LABEL(details_label), 0.0f);
  gtk_widget_set_margin_start(details_label, 10);
  gtk_widget_set_margin_end(details_label, 10);
  gtk_widget_set_margin_top(details_label, 10);
  gtk_widget_set_margin_bottom(details_label, 10);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled_details), details_label);
  view.details_label = GTK_LABEL(details_label);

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
  gtk_text_buffer_create_tag(deps_buffer, "requirement-link", "underline", PANGO_UNDERLINE_SINGLE, nullptr);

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

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
