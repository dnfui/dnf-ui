// -----------------------------------------------------------------------------
// src/ui/package_query/package_query_view.cpp
// Build the search controls and manage the search history.
// -----------------------------------------------------------------------------
#include "ui/package_query/package_query_view.hpp"

#include "i18n.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets_internal.hpp"

// -----------------------------------------------------------------------------
// Create the search history heading for an empty list or its first row.
// -----------------------------------------------------------------------------
static GtkWidget *
create_history_heading()
{
  GtkWidget *label = gtk_label_new(_("Search History"));
  gtk_label_set_xalign(GTK_LABEL(label), 0.0);
  gtk_widget_set_valign(label, GTK_ALIGN_START);
  gtk_widget_add_css_class(label, "history-heading");
  return label;
}

// -----------------------------------------------------------------------------
// Show the clear icon only while the main search entry contains text.
// -----------------------------------------------------------------------------
static void
on_search_entry_changed(GtkEditable *editable, gpointer)
{
  const char *text = gtk_editable_get_text(editable);
  gtk_entry_set_icon_from_icon_name(
      GTK_ENTRY(editable), GTK_ENTRY_ICON_SECONDARY, text[0] ? "edit-clear-symbolic" : nullptr);
}

// -----------------------------------------------------------------------------
// Clear the main search entry when its trailing icon is clicked.
// -----------------------------------------------------------------------------
static void
on_search_entry_icon_pressed(GtkEntry *entry, GtkEntryIconPosition position, gpointer)
{
  if (position == GTK_ENTRY_ICON_SECONDARY) {
    gtk_editable_set_text(GTK_EDITABLE(entry), "");
  }
}

// -----------------------------------------------------------------------------
// Update the search hint when switching modes.
// -----------------------------------------------------------------------------
static void
on_search_mode_changed(GtkDropDown *dropdown, GParamSpec *, GtkEntry *entry)
{
  const guint selected = gtk_drop_down_get_selected(dropdown);
  const char *placeholder = _("Search packages...");
  if (selected == 1) {
    placeholder = _("Capability...");
  } else if (selected == 2) {
    placeholder = _("File path or filename...");
  }
  gtk_entry_set_placeholder_text(entry, placeholder);
}

// -----------------------------------------------------------------------------
// Keep non-default search modes visible even when the entry contains text.
// -----------------------------------------------------------------------------
static void
on_search_mode_label_changed(GtkDropDown *dropdown, GParamSpec *, GtkMenuButton *button)
{
  const char *label = _("Options");
  const guint selected = gtk_drop_down_get_selected(dropdown);
  if (selected == 1) {
    label = _("Provides");
  } else if (selected == 2) {
    label = _("Files");
  }
  gtk_menu_button_set_label(button, label);
}

// -----------------------------------------------------------------------------
// Build the history sidebar, including the heading for an empty list.
// -----------------------------------------------------------------------------
GtkWidget *
package_query_view_create_history(PackageQueryView &view)
{
  GtkWidget *vbox_history = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
  gtk_widget_set_vexpand(vbox_history, TRUE);
  gtk_widget_set_hexpand(vbox_history, TRUE);
  gtk_widget_add_css_class(vbox_history, "history-sidebar");

  GtkWidget *scrolled_history = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled_history), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(scrolled_history), FALSE);
  gtk_widget_set_vexpand(scrolled_history, TRUE);
  gtk_widget_set_hexpand(scrolled_history, TRUE);
  gtk_box_append(GTK_BOX(vbox_history), scrolled_history);

  GtkWidget *history_list = gtk_list_box_new();
  gtk_widget_add_css_class(history_list, "history-list");

  // Keep the heading inside the list so GTK can manage keyboard scrolling.
  gtk_list_box_set_placeholder(GTK_LIST_BOX(history_list), create_history_heading());
  gtk_list_box_set_header_func(
      GTK_LIST_BOX(history_list),
      +[](GtkListBoxRow *row, GtkListBoxRow *before, gpointer) {
        if (before) {
          gtk_list_box_row_set_header(row, nullptr);
        } else if (!gtk_list_box_row_get_header(row)) {
          gtk_list_box_row_set_header(row, create_history_heading());
        }
      },
      nullptr,
      nullptr);

  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled_history), history_list);
  view.history_list = GTK_LIST_BOX(history_list);
  return vbox_history;
}

// -----------------------------------------------------------------------------
// Build the adaptive search row.
// -----------------------------------------------------------------------------
GtkWidget *
package_query_view_create_search_row(PackageQueryView &view)
{
  GtkWidget *hbox_search = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  gtk_widget_add_css_class(hbox_search, "control-row");

  GtkWidget *entry = gtk_entry_new();
  gtk_widget_add_css_class(entry, "package-search-entry");
  gtk_entry_set_placeholder_text(GTK_ENTRY(entry), _("Search packages..."));
  gtk_entry_set_icon_tooltip_text(GTK_ENTRY(entry), GTK_ENTRY_ICON_SECONDARY, _("Clear search text"));
  gtk_editable_set_width_chars(GTK_EDITABLE(entry), 24);
  gtk_widget_set_hexpand(entry, TRUE);
  view.entry = GTK_ENTRY(entry);

  GtkWidget *search_button = ui_helpers_create_icon_button("edit-find-symbolic", _("Search"), _("Stop"));
  gtk_box_append(GTK_BOX(hbox_search), search_button);
  view.search_button = GTK_BUTTON(search_button);

  // Keep the search mode and additional options together in the popover.
  GtkWidget *options_button = gtk_menu_button_new();
  gtk_menu_button_set_label(GTK_MENU_BUTTON(options_button), _("Options"));
  gtk_menu_button_set_always_show_arrow(GTK_MENU_BUTTON(options_button), TRUE);

  GtkWidget *options_popover = gtk_popover_new();
  GtkWidget *options_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_start(options_box, 12);
  gtk_widget_set_margin_end(options_box, 12);
  gtk_widget_set_margin_top(options_box, 12);
  gtk_widget_set_margin_bottom(options_box, 12);

  const char *search_modes[] = { _("Packages"), _("Provides"), _("Files"), nullptr };
  GtkWidget *mode_dropdown = gtk_drop_down_new_from_strings(search_modes);
  gtk_widget_set_tooltip_text(mode_dropdown, _("Search package names, RPM capabilities, or files owned by packages."));
  gtk_box_append(GTK_BOX(options_box), mode_dropdown);
  view.mode_dropdown = GTK_DROP_DOWN(mode_dropdown);

  GtkWidget *package_options = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_box_append(GTK_BOX(options_box), package_options);

  GtkWidget *desc_checkbox = gtk_check_button_new_with_label(_("Search in description"));
  gtk_box_append(GTK_BOX(package_options), desc_checkbox);
  view.desc_checkbox = GTK_CHECK_BUTTON(desc_checkbox);

  GtkWidget *exact_checkbox = gtk_check_button_new_with_label(_("Exact match"));
  gtk_box_append(GTK_BOX(package_options), exact_checkbox);
  view.exact_checkbox = GTK_CHECK_BUTTON(exact_checkbox);

  gtk_popover_set_child(GTK_POPOVER(options_popover), options_box);
  gtk_menu_button_set_popover(GTK_MENU_BUTTON(options_button), options_popover);
  gtk_box_append(GTK_BOX(hbox_search), options_button);
  view.options_button = GTK_MENU_BUTTON(options_button);

  GtkWidget *latest_checkbox = gtk_check_button_new();
  GtkWidget *latest_label = gtk_label_new(_("Latest only"));
  gtk_label_set_wrap(GTK_LABEL(latest_label), TRUE);
  gtk_label_set_xalign(GTK_LABEL(latest_label), 0.0f);
  gtk_check_button_set_child(GTK_CHECK_BUTTON(latest_checkbox), latest_label);
  gtk_accessible_update_relation(
      GTK_ACCESSIBLE(latest_checkbox), GTK_ACCESSIBLE_RELATION_LABELLED_BY, latest_label, nullptr, -1);
  gtk_check_button_set_active(GTK_CHECK_BUTTON(latest_checkbox), TRUE);
  gtk_box_append(GTK_BOX(hbox_search), latest_checkbox);
  view.latest_checkbox = GTK_CHECK_BUTTON(latest_checkbox);

  // Keep the spinner's space reserved so starting a task does not move the search controls.
  GtkWidget *spinner = nullptr;
  gtk_box_append(GTK_BOX(hbox_search), widgets_create_spinner_slot(&spinner));
  view.spinner = GTK_SPINNER(spinner);

  g_signal_connect(entry, "changed", G_CALLBACK(on_search_entry_changed), nullptr);
  g_signal_connect(entry, "icon-press", G_CALLBACK(on_search_entry_icon_pressed), nullptr);
  g_signal_connect_object(
      mode_dropdown, "notify::selected", G_CALLBACK(on_search_mode_changed), entry, G_CONNECT_DEFAULT);
  g_signal_connect_object(
      mode_dropdown, "notify::selected", G_CALLBACK(on_search_mode_label_changed), options_button, G_CONNECT_DEFAULT);
  g_signal_connect_object(mode_dropdown,
                          "notify::selected",
                          G_CALLBACK(+[](GtkDropDown *dropdown, GParamSpec *, GtkWidget *options) {
                            gtk_widget_set_sensitive(options, gtk_drop_down_get_selected(dropdown) == 0);
                          }),
                          package_options,
                          G_CONNECT_DEFAULT);

  return ui_helpers_create_search_row(entry, hbox_search);
}

// -----------------------------------------------------------------------------
// Read package query options once before dispatching background work.
// -----------------------------------------------------------------------------
DnfBackendSearchOptions
package_query_view_search_options(const PackageQueryView &view)
{
  const guint selected = gtk_drop_down_get_selected(view.mode_dropdown);
  DnfBackendSearchMode mode = DnfBackendSearchMode::PACKAGES;
  if (selected == 1) {
    mode = DnfBackendSearchMode::PROVIDES;
  } else if (selected == 2) {
    mode = DnfBackendSearchMode::FILES;
  }
  const bool package_search = mode == DnfBackendSearchMode::PACKAGES;
  return {
    .search_in_description = package_search && gtk_check_button_get_active(GTK_CHECK_BUTTON(view.desc_checkbox)),
    .exact_match = package_search && gtk_check_button_get_active(GTK_CHECK_BUTTON(view.exact_checkbox)),
    .latest_only = static_cast<bool>(gtk_check_button_get_active(GTK_CHECK_BUTTON(view.latest_checkbox))),
    .mode = mode,
  };
}

// -----------------------------------------------------------------------------
// Add a new search term to history if it is not already present.
// -----------------------------------------------------------------------------
void
package_query_view_add_history(PackageQueryView &view, const std::string &term)
{
  if (term.empty()) {
    return;
  }

  // Prevent duplicate history entries.
  for (const auto &s : view.history) {
    if (s == term) {
      return;
    }
  }

  // Append the new term to internal state and the visible history list.
  view.history.push_back(term);
  GtkWidget *row = gtk_label_new(term.c_str());
  gtk_label_set_xalign(GTK_LABEL(row), 0.0);
  gtk_list_box_append(view.history_list, row);
}

// -----------------------------------------------------------------------------
// Clear saved search terms and their visible history rows.
// -----------------------------------------------------------------------------
void
package_query_view_clear_history(PackageQueryView &view)
{
  view.history.clear();
  if (!view.history_list) {
    return;
  }

  // Remove search rows without removing the heading or placeholder.
  while (GtkListBoxRow *row = gtk_list_box_get_row_at_index(view.history_list, 0)) {
    gtk_list_box_remove(view.history_list, GTK_WIDGET(row));
  }
}

// -----------------------------------------------------------------------------
// Read the search term from an activated history row.
// -----------------------------------------------------------------------------
std::string
package_query_view_history_term(GtkListBoxRow *row)
{
  GtkWidget *child = row ? gtk_list_box_row_get_child(row) : nullptr;
  return GTK_IS_LABEL(child) ? gtk_label_get_text(GTK_LABEL(child)) : "";
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
