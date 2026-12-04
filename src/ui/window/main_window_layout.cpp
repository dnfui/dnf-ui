// -----------------------------------------------------------------------------
// src/ui/window/main_window_layout.cpp
// Main window layout
//
// Builds the GTK widget tree for the main window.
// This file does not connect application behavior.
// Signal wiring stays in main_window.cpp.
// -----------------------------------------------------------------------------
#include "ui/window/main_window_layout.hpp"

#include "config.hpp"
#include "i18n.hpp"
#include "ui/window/main_menu.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets_internal.hpp"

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

static void
append_button_group_separator(GtkWidget *box)
{
  GtkWidget *separator = gtk_separator_new(GTK_ORIENTATION_VERTICAL);
  gtk_widget_add_css_class(separator, "button-group-separator");
  gtk_widget_set_valign(separator, GTK_ALIGN_CENTER);
  gtk_widget_set_size_request(separator, 1, 24);
  gtk_widget_set_margin_start(separator, 6);
  gtk_widget_set_margin_end(separator, 6);
  gtk_box_append(GTK_BOX(box), separator);
}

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
// Build all GTK widgets and main application layout.
// -----------------------------------------------------------------------------
void
main_window_build_layout(AppWidgets *ui)
{
  GtkWidget *window = ui->window;

  GtkWidget *vbox_root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
  gtk_window_set_child(GTK_WINDOW(window), vbox_root);

  GtkWidget *menu_bar = main_menu_create();
  gtk_box_append(GTK_BOX(vbox_root), menu_bar);

  GtkWidget *controls_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_add_css_class(controls_box, "top-controls");
  gtk_box_append(GTK_BOX(vbox_root), controls_box);

  GtkWidget *outer_paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
  // Keep the resize handle from capturing clicks on the adjacent history toggle.
  gtk_paned_set_wide_handle(GTK_PANED(outer_paned), TRUE);
  gtk_widget_add_css_class(outer_paned, "history-paned");
  gtk_paned_set_position(GTK_PANED(outer_paned), 200);

  GtkWidget *main_area = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_paned_set_end_child(GTK_PANED(outer_paned), main_area);

  // Keep the toggle outside the history panel so it remains visible when the panel is hidden.
  GtkWidget *history_toggle_button = gtk_button_new_from_icon_name("pan-start-symbolic");
  gtk_widget_add_css_class(history_toggle_button, "flat");
  gtk_widget_add_css_class(history_toggle_button, "history-toggle");
  const char *history_panel_label = _("History Panel");
  gtk_widget_set_tooltip_text(history_toggle_button, history_panel_label);
  gtk_accessible_update_property(
      GTK_ACCESSIBLE(history_toggle_button), GTK_ACCESSIBLE_PROPERTY_LABEL, history_panel_label, -1);
  gtk_actionable_set_action_name(GTK_ACTIONABLE(history_toggle_button), "win.show-history");
  gtk_box_append(GTK_BOX(main_area), history_toggle_button);
  ui->history_toggle_button = history_toggle_button;

  GtkWidget *vbox_main = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
  gtk_widget_set_hexpand(vbox_main, TRUE);
  gtk_box_append(GTK_BOX(main_area), vbox_main);

  GtkWidget *vbox_history = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
  gtk_widget_set_vexpand(vbox_history, TRUE);
  gtk_widget_set_hexpand(vbox_history, TRUE);
  gtk_widget_add_css_class(vbox_history, "history-sidebar");
  gtk_paned_set_start_child(GTK_PANED(outer_paned), vbox_history);
  gtk_paned_set_shrink_start_child(GTK_PANED(outer_paned), FALSE);
  ui->vbox_history = vbox_history;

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
  ui->history_list = history_list;

  // Search controls.
  GtkWidget *hbox_search = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  gtk_widget_add_css_class(hbox_search, "control-row");

  GtkWidget *entry = gtk_entry_new();
  gtk_widget_add_css_class(entry, "package-search-entry");
  gtk_entry_set_placeholder_text(GTK_ENTRY(entry), _("Search packages..."));
  gtk_entry_set_icon_tooltip_text(GTK_ENTRY(entry), GTK_ENTRY_ICON_SECONDARY, _("Clear search text"));
  gtk_editable_set_width_chars(GTK_EDITABLE(entry), 24);
  gtk_widget_set_hexpand(entry, TRUE);
  ui->entry = entry;

  GtkWidget *search_button = ui_helpers_create_icon_button("edit-find-symbolic", _("Search"), _("Stop"));
  gtk_box_append(GTK_BOX(hbox_search), search_button);
  ui->search_button = search_button;

  append_button_group_separator(hbox_search);

  const char *search_modes[] = { _("Packages"), _("Provides"), _("Files"), nullptr };
  GtkWidget *mode_dropdown = gtk_drop_down_new_from_strings(search_modes);
  gtk_widget_set_tooltip_text(mode_dropdown, _("Search package names, RPM capabilities, or files owned by packages."));
  gtk_box_append(GTK_BOX(hbox_search), mode_dropdown);
  ui->mode_dropdown = mode_dropdown;

  // Keep package-only search options accessible without crowding the search row.
  GtkWidget *options_button = gtk_menu_button_new();
  GtkWidget *options_button_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_widget_set_halign(options_button_box, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(options_button_box, GTK_ALIGN_CENTER);
  GtkWidget *options_icon = gtk_image_new_from_icon_name("system-search-symbolic");
  gtk_box_append(GTK_BOX(options_button_box), options_icon);
  GtkWidget *options_label = gtk_label_new(_("Options"));
  gtk_box_append(GTK_BOX(options_button_box), options_label);
  gtk_menu_button_set_child(GTK_MENU_BUTTON(options_button), options_button_box);
  gtk_menu_button_set_always_show_arrow(GTK_MENU_BUTTON(options_button), TRUE);

  GtkWidget *options_popover = gtk_popover_new();
  GtkWidget *options_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_start(options_box, 12);
  gtk_widget_set_margin_end(options_box, 12);
  gtk_widget_set_margin_top(options_box, 12);
  gtk_widget_set_margin_bottom(options_box, 12);

  GtkWidget *desc_checkbox = gtk_check_button_new_with_label(_("Search in description"));
  gtk_box_append(GTK_BOX(options_box), desc_checkbox);
  ui->desc_checkbox = desc_checkbox;

  GtkWidget *exact_checkbox = gtk_check_button_new_with_label(_("Exact match"));
  gtk_box_append(GTK_BOX(options_box), exact_checkbox);
  ui->exact_checkbox = exact_checkbox;

  gtk_popover_set_child(GTK_POPOVER(options_popover), options_box);
  gtk_menu_button_set_popover(GTK_MENU_BUTTON(options_button), options_popover);
  gtk_box_append(GTK_BOX(hbox_search), options_button);
  ui->options_button = options_button;

  GtkWidget *latest_checkbox = gtk_check_button_new();
  GtkWidget *latest_label = gtk_label_new(_("Latest only"));
  gtk_label_set_wrap(GTK_LABEL(latest_label), TRUE);
  gtk_label_set_xalign(GTK_LABEL(latest_label), 0.0f);
  gtk_check_button_set_child(GTK_CHECK_BUTTON(latest_checkbox), latest_label);
  gtk_accessible_update_relation(
      GTK_ACCESSIBLE(latest_checkbox), GTK_ACCESSIBLE_RELATION_LABELLED_BY, latest_label, nullptr, -1);
  gtk_check_button_set_active(GTK_CHECK_BUTTON(latest_checkbox), TRUE);
  gtk_box_append(GTK_BOX(hbox_search), latest_checkbox);
  ui->latest_checkbox = latest_checkbox;

  // Keep the spinner's space reserved so starting a task does not move the search controls.
  gtk_box_append(GTK_BOX(hbox_search), widgets_create_spinner_slot(&ui->spinner));

  gtk_box_append(GTK_BOX(controls_box), ui_helpers_create_search_row(entry, hbox_search));

  // Package query buttons.
  GtkWidget *query_buttons = ui_helpers_create_button_flow();
  gtk_box_append(GTK_BOX(controls_box), query_buttons);

  GtkWidget *list_button = ui_helpers_create_icon_button_with_fallback(
      "drive-harddisk-system-symbolic", "view-list-symbolic", _("List Installed"));
  gtk_widget_add_css_class(list_button, "flat");
  gtk_widget_set_tooltip_text(list_button, _("Show installed packages."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(query_buttons), list_button);
  ui->list_button = list_button;

  GtkWidget *list_packages_button = ui_helpers_create_icon_button_with_fallback(
      "package-x-generic-symbolic", "view-list-symbolic", _("List Packages"));
  gtk_widget_add_css_class(list_packages_button, "flat");
  gtk_widget_set_tooltip_text(list_packages_button, _("Browse packages in enabled repositories."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(query_buttons), list_packages_button);
  ui->list_packages_button = list_packages_button;

  GtkWidget *list_upgradeable_button = ui_helpers_create_icon_button_with_fallback(
      "software-update-available-symbolic", "view-list-symbolic", _("List Upgradable"));
  gtk_widget_add_css_class(list_upgradeable_button, "flat");
  gtk_widget_set_tooltip_text(list_upgradeable_button, _("Show packages with available updates."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(query_buttons), list_upgradeable_button);
  ui->list_upgradeable_button = list_upgradeable_button;

  GtkWidget *upgrade_all_button = ui_helpers_create_icon_button_with_fallback(
      "software-update-available-symbolic", "view-refresh-symbolic", _("Upgrade All"));
  gtk_widget_set_tooltip_text(upgrade_all_button, _("Preview all available package upgrades."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(query_buttons), upgrade_all_button);
  ui->upgrade_all_button = upgrade_all_button;

  // Starts repository refresh on a background task.
  GtkWidget *refresh_button = ui_helpers_create_icon_button("view-refresh-symbolic", _("Refresh Repositories"));
  gtk_widget_add_css_class(refresh_button, "flat");
  gtk_widget_set_tooltip_text(refresh_button, _("Refresh package data from enabled repositories."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(query_buttons), refresh_button);
  ui->refresh_button = refresh_button;

  // Transaction buttons for marking and applying package actions.
  GtkWidget *transaction_buttons = ui_helpers_create_button_flow();
  gtk_box_append(GTK_BOX(controls_box), transaction_buttons);

  GtkWidget *install_button = ui_helpers_create_icon_button("list-add-symbolic", _("Mark for Install"));
  gtk_widget_add_css_class(install_button, "flat");
  gtk_widget_set_tooltip_text(install_button, _("Add the selected package to pending changes."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(transaction_buttons), install_button);
  ui->install_button = install_button;

  GtkWidget *reinstall_button = ui_helpers_create_icon_button_with_fallback(
      "document-revert-symbolic", "view-refresh-symbolic", _("Mark for Reinstall"));
  gtk_widget_add_css_class(reinstall_button, "flat");
  gtk_widget_set_tooltip_text(reinstall_button, _("Reinstall the selected installed package."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(transaction_buttons), reinstall_button);
  ui->reinstall_button = reinstall_button;

  GtkWidget *remove_button = ui_helpers_create_icon_button("user-trash-symbolic", _("Mark for Removal"));
  gtk_widget_add_css_class(remove_button, "flat");
  gtk_widget_set_tooltip_text(remove_button, _("Mark the selected installed package for removal."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(transaction_buttons), remove_button);
  ui->remove_button = remove_button;

  GtkWidget *mark_listed_upgrades_button = ui_helpers_create_icon_button_with_fallback(
      "software-update-available-symbolic", "object-select-symbolic", _("Mark Listed Upgrades"));
  gtk_widget_add_css_class(mark_listed_upgrades_button, "flat");
  gtk_widget_set_tooltip_text(mark_listed_upgrades_button,
                              _("Add valid upgrade candidates from the current list to pending changes."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(transaction_buttons), mark_listed_upgrades_button);
  ui->mark_listed_upgrades_button = mark_listed_upgrades_button;

  GtkWidget *apply_button = ui_helpers_create_icon_button("system-run-symbolic", _("Apply Transactions"));
  gtk_widget_add_css_class(apply_button, "suggested-action");
  gtk_widget_set_tooltip_text(apply_button, _("Review and apply pending package changes."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(transaction_buttons), apply_button);
  ui->apply_button = apply_button;

  GtkWidget *clear_pending_button = ui_helpers_create_icon_button("edit-clear-symbolic", _("Clear Transactions"));
  gtk_widget_add_css_class(clear_pending_button, "flat");
  gtk_widget_set_tooltip_text(clear_pending_button, _("Clear all pending package changes."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(transaction_buttons), clear_pending_button);
  ui->clear_pending_button = clear_pending_button;

  // Persistent cue for a ready offline transaction. The ordinary status label
  // below is transient and may be replaced by search or package-detail messages.
  GtkWidget *prepared_updates_banner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_add_css_class(prepared_updates_banner, "prepared-updates-banner");
  gtk_widget_set_visible(prepared_updates_banner, FALSE);
  gtk_box_append(GTK_BOX(controls_box), prepared_updates_banner);
  ui->prepared_updates_banner = prepared_updates_banner;

  GtkWidget *prepared_updates_icon = gtk_image_new_from_icon_name("system-reboot-symbolic");
  gtk_widget_set_valign(prepared_updates_icon, GTK_ALIGN_CENTER);
  gtk_box_append(GTK_BOX(prepared_updates_banner), prepared_updates_icon);

  GtkWidget *prepared_updates_text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_hexpand(prepared_updates_text, TRUE);
  gtk_box_append(GTK_BOX(prepared_updates_banner), prepared_updates_text);

  GtkWidget *prepared_updates_title = gtk_label_new(_("Updates Prepared for Reboot"));
  gtk_label_set_xalign(GTK_LABEL(prepared_updates_title), 0.0f);
  gtk_widget_add_css_class(prepared_updates_title, "prepared-updates-title");
  gtk_box_append(GTK_BOX(prepared_updates_text), prepared_updates_title);

  GtkWidget *prepared_updates_message = gtk_label_new(
      _("A package transaction is already prepared for reboot. Other package changes cannot be applied until it is "
        "installed or discarded."));
  gtk_label_set_xalign(GTK_LABEL(prepared_updates_message), 0.0f);
  gtk_label_set_wrap(GTK_LABEL(prepared_updates_message), TRUE);
  gtk_box_append(GTK_BOX(prepared_updates_text), prepared_updates_message);

  GtkWidget *discard_prepared_button = gtk_button_new_with_label(_("Discard Prepared Updates"));
  gtk_widget_set_valign(discard_prepared_button, GTK_ALIGN_CENTER);
  gtk_actionable_set_action_name(GTK_ACTIONABLE(discard_prepared_button), "win.discard-prepared-updates");
  gtk_box_append(GTK_BOX(prepared_updates_banner), discard_prepared_button);

  GtkWidget *status_label = gtk_label_new(_("Ready."));
  gtk_label_set_xalign(GTK_LABEL(status_label), 0.0);
  gtk_label_set_selectable(GTK_LABEL(status_label), TRUE);
  gtk_label_set_wrap(GTK_LABEL(status_label), TRUE);
  gtk_box_append(GTK_BOX(controls_box), status_label);
  ui->status_label = status_label;

  // History panel and package list fill the remaining space below the toolbar
  gtk_widget_set_vexpand(outer_paned, TRUE);
  gtk_box_append(GTK_BOX(vbox_root), outer_paned);

  // Inner paned area with packages above details.
  GtkWidget *inner_paned = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
  // Keep the resize handle from capturing clicks on the adjacent info toggle.
  gtk_paned_set_wide_handle(GTK_PANED(inner_paned), TRUE);
  gtk_widget_add_css_class(inner_paned, "info-paned");
  gtk_box_append(GTK_BOX(vbox_main), inner_paned);
  gtk_widget_set_vexpand(inner_paned, TRUE);
  gtk_widget_set_hexpand(inner_paned, TRUE);
  int pos = config_load_paned_position();
  if (pos < 100) {
    pos = 400;
  }
  gtk_paned_set_position(GTK_PANED(inner_paned), pos);
  ui->inner_paned = inner_paned;

  GtkWidget *package_area = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_paned_set_start_child(GTK_PANED(inner_paned), package_area);

  // Package table.
  GtkWidget *table_overlay = gtk_overlay_new();
  gtk_widget_add_css_class(table_overlay, "package-table-frame");
  gtk_widget_set_hexpand(table_overlay, TRUE);
  gtk_widget_set_vexpand(table_overlay, TRUE);
  gtk_box_append(GTK_BOX(package_area), table_overlay);

  GtkWidget *scrolled_list = gtk_scrolled_window_new();
  gtk_widget_set_hexpand(scrolled_list, TRUE);
  gtk_widget_set_vexpand(scrolled_list, TRUE);
  gtk_overlay_set_child(GTK_OVERLAY(table_overlay), scrolled_list);
  ui->scrolled_list = scrolled_list;

  GtkWidget *quick_filter_bar = gtk_search_bar_new();
  gtk_widget_set_halign(quick_filter_bar, GTK_ALIGN_END);
  gtk_widget_set_valign(quick_filter_bar, GTK_ALIGN_END);
  gtk_widget_set_margin_end(quick_filter_bar, 8);
  gtk_widget_set_margin_bottom(quick_filter_bar, 8);
  gtk_search_bar_set_show_close_button(GTK_SEARCH_BAR(quick_filter_bar), TRUE);
  GtkWidget *quick_filter_entry = gtk_search_entry_new();
  gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(quick_filter_entry), _("Filter results..."));
  gtk_widget_set_size_request(quick_filter_entry, 220, -1);
  gtk_search_bar_set_child(GTK_SEARCH_BAR(quick_filter_bar), quick_filter_entry);
  gtk_overlay_add_overlay(GTK_OVERLAY(table_overlay), quick_filter_bar);
  ui->quick_filter_bar = quick_filter_bar;
  ui->quick_filter_entry = quick_filter_entry;

  // Keep the toggle outside the info panel so it remains visible when the panel is hidden.
  GtkWidget *info_toggle_button = gtk_button_new_from_icon_name("pan-down-symbolic");
  gtk_widget_add_css_class(info_toggle_button, "flat");
  gtk_widget_add_css_class(info_toggle_button, "info-toggle");
  const char *info_panel_label = _("Package Info Panel");
  gtk_widget_set_tooltip_text(info_toggle_button, info_panel_label);
  gtk_accessible_update_property(
      GTK_ACCESSIBLE(info_toggle_button), GTK_ACCESSIBLE_PROPERTY_LABEL, info_panel_label, -1);
  gtk_actionable_set_action_name(GTK_ACTIONABLE(info_toggle_button), "win.show-info");
  gtk_box_append(GTK_BOX(package_area), info_toggle_button);
  ui->info_toggle_button = info_toggle_button;

  // Details panel.
  GtkWidget *details_panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_set_hexpand(details_panel, TRUE);
  gtk_widget_set_vexpand(details_panel, TRUE);
  gtk_paned_set_end_child(GTK_PANED(inner_paned), details_panel);
  ui->details_panel = details_panel;

  GtkWidget *details_stack = gtk_stack_new();
  gtk_stack_set_transition_type(GTK_STACK(details_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
  gtk_widget_set_hexpand(details_stack, TRUE);
  gtk_widget_set_vexpand(details_stack, TRUE);
  ui->details_stack = details_stack;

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
  ui->description_header = description_header;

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
  ui->description_name_label = description_name_label;

  GtkWidget *copy_description_button = gtk_button_new_with_label(_("Copy Description"));
  gtk_widget_add_css_class(copy_description_button, "flat");
  gtk_widget_set_tooltip_text(copy_description_button, _("Copy the title, summary, and description."));
  gtk_widget_set_sensitive(copy_description_button, FALSE);
  gtk_widget_set_valign(copy_description_button, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(description_heading), copy_description_button);
  ui->copy_description_button = copy_description_button;

  GtkWidget *description_summary_label = gtk_label_new(nullptr);
  gtk_label_set_xalign(GTK_LABEL(description_summary_label), 0.0f);
  gtk_label_set_selectable(GTK_LABEL(description_summary_label), TRUE);
  gtk_label_set_wrap(GTK_LABEL(description_summary_label), TRUE);
  gtk_widget_add_css_class(description_summary_label, "package-info-summary");
  gtk_box_append(GTK_BOX(description_header), description_summary_label);
  ui->description_summary_label = description_summary_label;

  GtkWidget *details_status_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  gtk_widget_set_margin_start(details_status_box, 8);
  gtk_widget_set_margin_end(details_status_box, 8);
  gtk_widget_set_margin_top(details_status_box, 6);
  gtk_widget_set_margin_bottom(details_status_box, 6);
  gtk_widget_set_halign(details_status_box, GTK_ALIGN_START);
  gtk_widget_add_css_class(details_status_box, "package-status");
  gtk_widget_set_visible(details_status_box, FALSE);
  ui->details_status_box = details_status_box;
  gtk_box_append(GTK_BOX(description_box), details_status_box);

  GtkWidget *details_status_icon = gtk_image_new();
  gtk_image_set_pixel_size(GTK_IMAGE(details_status_icon), 14);
  gtk_widget_add_css_class(details_status_icon, "package-status-icon");
  gtk_box_append(GTK_BOX(details_status_box), details_status_icon);

  GtkWidget *details_status_label = gtk_label_new(NULL);
  gtk_label_set_ellipsize(GTK_LABEL(details_status_label), PANGO_ELLIPSIZE_END);
  gtk_label_set_xalign(GTK_LABEL(details_status_label), 0.0f);
  ui->details_status_label = details_status_label;
  gtk_box_append(GTK_BOX(details_status_box), details_status_label);
  g_object_set_data(G_OBJECT(details_status_box), "package-status-label", details_status_label);
  g_object_set_data(G_OBJECT(details_status_box), "package-status-icon", details_status_icon);

  GtkTextBuffer *description_buffer = NULL;
  GtkWidget *scrolled_description =
      create_scrolled_text_view(_("Select a package for details."), GTK_WRAP_WORD, &description_buffer);
  ui->description_buffer = description_buffer;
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
  ui->details_label = GTK_LABEL(details_label);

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
  ui->files_search_entry = GTK_SEARCH_ENTRY(files_search_entry);

  GtkWidget *files_count_label = gtk_label_new(NULL);
  gtk_widget_set_margin_end(files_count_label, 6);
  gtk_widget_set_visible(files_count_label, FALSE);
  ui->files_count_label = GTK_LABEL(files_count_label);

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
  ui->files_model = files_model;

  GtkExpression *path_expression = gtk_property_expression_new(GTK_TYPE_STRING_OBJECT, nullptr, "string");
  GtkStringFilter *files_filter = gtk_string_filter_new(path_expression);
  gtk_string_filter_set_match_mode(files_filter, GTK_STRING_FILTER_MATCH_MODE_SUBSTRING);
  gtk_string_filter_set_ignore_case(files_filter, TRUE);
  g_signal_connect_object(
      files_search_entry, "search-changed", G_CALLBACK(on_file_search_changed), files_filter, G_CONNECT_DEFAULT);

  GtkFilterListModel *filtered_files = gtk_filter_list_model_new(G_LIST_MODEL(files_model), GTK_FILTER(files_filter));
  gtk_filter_list_model_set_incremental(filtered_files, TRUE);
  ui->filtered_files_model = filtered_files;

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
  ui->deps_buffer = deps_buffer;
  ui->deps_view = GTK_TEXT_VIEW(gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(scrolled_deps)));
  gtk_text_buffer_create_tag(deps_buffer, "requirement-link", "underline", PANGO_UNDERLINE_SINGLE, nullptr);

  gtk_stack_add_titled(GTK_STACK(details_stack), scrolled_deps, "dependencies", _("Dependencies"));

  // Changelog tab.
  GtkTextBuffer *changelog_buffer = NULL;
  GtkWidget *scrolled_changelog =
      create_scrolled_text_view(_("Select a package to view its changelog."), GTK_WRAP_WORD, &changelog_buffer);
  ui->changelog_buffer = changelog_buffer;

  gtk_stack_add_titled(GTK_STACK(details_stack), scrolled_changelog, "changelog", _("Changelog"));

  // Pending actions tab.
  GtkWidget *pending_scrolled = gtk_scrolled_window_new();
  gtk_widget_set_hexpand(pending_scrolled, TRUE);
  gtk_widget_set_vexpand(pending_scrolled, TRUE);

  GtkWidget *pending_list = gtk_list_box_new();
  // Pending rows act as direct action buttons and should not keep listbox selection state.
  gtk_list_box_set_selection_mode(GTK_LIST_BOX(pending_list), GTK_SELECTION_NONE);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(pending_scrolled), pending_list);
  ui->pending_list = pending_list;

  gtk_stack_add_titled(GTK_STACK(details_stack), pending_scrolled, "pending", _("Pending"));

  // Item count bar.
  GtkWidget *bottom_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  gtk_widget_set_hexpand(bottom_bar, TRUE);
  gtk_widget_add_css_class(bottom_bar, "bottom-bar");
  gtk_box_append(GTK_BOX(vbox_root), bottom_bar);

  GtkWidget *count_label = gtk_label_new(_("Items: 0"));
  gtk_label_set_xalign(GTK_LABEL(count_label), 0.0);
  gtk_widget_set_hexpand(count_label, TRUE);
  gtk_box_append(GTK_BOX(bottom_bar), count_label);
  ui->count_label = count_label;

  // Passive startup note shown only while the backend is warming up.
  GtkWidget *warmup_label = gtk_label_new(_("Loading package data..."));
  gtk_label_set_xalign(GTK_LABEL(warmup_label), 1.0);
  gtk_widget_set_visible(warmup_label, FALSE);
  gtk_box_append(GTK_BOX(bottom_bar), warmup_label);
  ui->warmup_label = warmup_label;

  GtkWidget *query_duration_label = gtk_label_new("");
  gtk_label_set_xalign(GTK_LABEL(query_duration_label), 1.0);
  gtk_label_set_ellipsize(GTK_LABEL(query_duration_label), PANGO_ELLIPSIZE_END);
  gtk_label_set_max_width_chars(GTK_LABEL(query_duration_label), 60);
  gtk_widget_set_visible(query_duration_label, FALSE);
  gtk_box_append(GTK_BOX(bottom_bar), query_duration_label);
  ui->query_duration_label = query_duration_label;
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
