// SPDX-License-Identifier: MIT
// Main window layout
//
// Builds the GTK widget tree for the main window.
// Application signal wiring stays in main_window.cpp.
#include "ui/window/main_window_layout.hpp"

#include "config.hpp"
#include "i18n.hpp"
#include "ui/details/package_details_view.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/package_query/package_query_view.hpp"

#include <algorithm>

namespace {

// Allow the toolbar to wrap at the available width without making its full size the window's minimum size.
struct DnfuiControlsScroller {
  GtkWidget parent_instance;
};

struct DnfuiControlsScrollerClass {
  GtkWidgetClass parent_class;
};

G_DEFINE_TYPE(DnfuiControlsScroller, dnfui_controls_scroller, GTK_TYPE_WIDGET)

static GtkSizeRequestMode
controls_scroller_get_request_mode(GtkWidget *)
{
  return GTK_SIZE_REQUEST_HEIGHT_FOR_WIDTH;
}

// Keep the scroller's minimum size, but request only the height needed at the available width.
// Measuring at the narrowest width would reserve extra toolbar rows even in a wide window.
static void
controls_scroller_measure(GtkWidget *widget,
                          GtkOrientation orientation,
                          int for_size,
                          int *minimum,
                          int *natural,
                          int *minimum_baseline,
                          int *natural_baseline)
{
  GtkWidget *scroller = gtk_widget_get_first_child(widget);
  gtk_widget_measure(scroller, orientation, -1, minimum, natural, nullptr, nullptr);
  *minimum_baseline = -1;
  *natural_baseline = -1;

  if (orientation == GTK_ORIENTATION_VERTICAL) {
    GtkWidget *viewport = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(scroller));
    int content_minimum_width = 0;
    gtk_widget_measure(viewport, GTK_ORIENTATION_HORIZONTAL, -1, &content_minimum_width, nullptr, nullptr, nullptr);

    // Below the content's minimum width, scroll horizontally instead of measuring an impossibly narrow toolbar.
    int content_height = 0;
    gtk_widget_measure(viewport,
                       GTK_ORIENTATION_VERTICAL,
                       std::max(for_size, content_minimum_width),
                       nullptr,
                       &content_height,
                       nullptr,
                       nullptr);

    // Reserve scrollbar height only when scrolling is needed and the scrollbar does not overlay the content.
    if (for_size >= 0 && for_size < content_minimum_width) {
      gboolean desktop_overlay_scrolling = TRUE;
      g_object_get(gtk_widget_get_settings(scroller), "gtk-overlay-scrolling", &desktop_overlay_scrolling, nullptr);
      if (!desktop_overlay_scrolling || !gtk_scrolled_window_get_overlay_scrolling(GTK_SCROLLED_WINDOW(scroller))) {
        int scrollbar_height = 0;
        GtkWidget *scrollbar = gtk_scrolled_window_get_hscrollbar(GTK_SCROLLED_WINDOW(scroller));
        gtk_widget_measure(scrollbar, GTK_ORIENTATION_VERTICAL, -1, &scrollbar_height, nullptr, nullptr, nullptr);
        content_height += scrollbar_height;
      }
    }

    *natural = std::max(*minimum, content_height);
  }
}

static void
controls_scroller_size_allocate(GtkWidget *widget, int width, int height, int)
{
  gtk_widget_allocate(gtk_widget_get_first_child(widget), width, height, -1, nullptr);
}

static void
controls_scroller_dispose(GObject *object)
{
  GtkWidget *child = gtk_widget_get_first_child(GTK_WIDGET(object));
  if (child) {
    gtk_widget_unparent(child);
  }
  G_OBJECT_CLASS(dnfui_controls_scroller_parent_class)->dispose(object);
}

static void
dnfui_controls_scroller_class_init(DnfuiControlsScrollerClass *klass)
{
  G_OBJECT_CLASS(klass)->dispose = controls_scroller_dispose;
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(klass);
  widget_class->get_request_mode = controls_scroller_get_request_mode;
  widget_class->measure = controls_scroller_measure;
  widget_class->size_allocate = controls_scroller_size_allocate;
  gtk_widget_class_set_accessible_role(widget_class, GTK_ACCESSIBLE_ROLE_GROUP);
}

static void
dnfui_controls_scroller_init(DnfuiControlsScroller *scroller)
{
  gtk_widget_set_vexpand(GTK_WIDGET(scroller), FALSE);
}

} // namespace

void
main_window_build_layout(AppWidgets *ui, GtkWidget *menu_bar, MainWindowUiState &widgets)
{
  GtkWidget *window = ui->window;
  PackageQueryView &query = widgets.query;
  PackageDetailsView &details = widgets.results.details;

  GtkWidget *vbox_root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
  gtk_window_set_child(GTK_WINDOW(window), vbox_root);

  gtk_box_append(GTK_BOX(vbox_root), menu_bar);

  GtkWidget *controls_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_add_css_class(controls_box, "top-controls");

  // Allow scrolling when even the wrapped controls do not fit. Keep keyboard-focused controls visible.
  GtkWidget *controls_viewport = gtk_viewport_new(nullptr, nullptr);
  gtk_viewport_set_scroll_to_focus(GTK_VIEWPORT(controls_viewport), TRUE);
  gtk_viewport_set_child(GTK_VIEWPORT(controls_viewport), controls_box);

  GtkWidget *controls_scroller = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(controls_scroller), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(controls_scroller), TRUE);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(controls_scroller), controls_viewport);
  GtkWidget *controls_area = GTK_WIDGET(g_object_new(dnfui_controls_scroller_get_type(), nullptr));
  gtk_widget_set_parent(controls_scroller, controls_area);
  gtk_box_append(GTK_BOX(vbox_root), controls_area);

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

  GtkWidget *vbox_history = package_query_view_create_history(query);
  gtk_paned_set_start_child(GTK_PANED(outer_paned), vbox_history);
  gtk_paned_set_shrink_start_child(GTK_PANED(outer_paned), FALSE);
  ui->vbox_history = vbox_history;

  gtk_box_append(GTK_BOX(controls_box), package_query_view_create_search_row(query));

  // Package query buttons.
  GtkWidget *query_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_box_append(GTK_BOX(controls_box), query_row);

  GtkWidget *query_buttons = ui_helpers_create_button_flow();
  gtk_widget_set_hexpand(query_buttons, TRUE);
  gtk_box_append(GTK_BOX(query_row), query_buttons);

  GtkWidget *list_packages_button = ui_helpers_create_icon_button_with_fallback(
      "package-x-generic-symbolic", "view-list-symbolic", _("List Packages"));
  gtk_widget_add_css_class(list_packages_button, "flat");
  gtk_widget_set_tooltip_text(list_packages_button, _("Browse packages in enabled repositories."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(query_buttons), list_packages_button);
  query.list_packages_button = GTK_BUTTON(list_packages_button);

  GtkWidget *list_button = ui_helpers_create_icon_button_with_fallback(
      "drive-harddisk-system-symbolic", "view-list-symbolic", _("List Installed"));
  gtk_widget_add_css_class(list_button, "flat");
  gtk_widget_set_tooltip_text(list_button, _("Show installed packages."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(query_buttons), list_button);
  query.list_button = GTK_BUTTON(list_button);

  GtkWidget *list_upgradeable_button = ui_helpers_create_icon_button_with_fallback(
      "software-update-available-symbolic", "view-list-symbolic", _("List Upgradable"));
  gtk_widget_add_css_class(list_upgradeable_button, "flat");
  gtk_widget_set_tooltip_text(list_upgradeable_button, _("Show packages with available updates."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(query_buttons), list_upgradeable_button);
  query.list_upgradeable_button = GTK_BUTTON(list_upgradeable_button);

  GtkWidget *list_pending_button = ui_helpers_create_icon_button("view-list-symbolic", _("Pending"), _("Stop"));
  gtk_widget_add_css_class(list_pending_button, "flat");
  ui_helpers_append_flow_button(GTK_FLOW_BOX(query_buttons), list_pending_button);
  query.list_pending_button = GTK_BUTTON(list_pending_button);

  // Keep the selected package's mark shortcut next to the remaining actions.
  GtkWidget *package_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_widget_add_css_class(package_actions, "linked");
  ui_helpers_append_flow_button(GTK_FLOW_BOX(query_buttons), package_actions);

  GtkWidget *primary_mark_button = ui_helpers_create_icon_button("list-add-symbolic", _("Mark for Install"));
  gtk_widget_add_css_class(primary_mark_button, "mark-package-button");
  gtk_widget_set_visible(primary_mark_button, FALSE);
  gtk_box_append(GTK_BOX(package_actions), primary_mark_button);
  widgets.transaction_widgets.primary_mark_button = GTK_BUTTON(primary_mark_button);

  GtkWidget *transaction_menu = gtk_menu_button_new();
  gtk_menu_button_set_label(GTK_MENU_BUTTON(transaction_menu), _("Package Actions"));
  gtk_widget_set_tooltip_text(transaction_menu, _("Package Actions"));
  gtk_accessible_update_property(
      GTK_ACCESSIBLE(transaction_menu), GTK_ACCESSIBLE_PROPERTY_LABEL, _("Package Actions"), -1);
  gtk_box_append(GTK_BOX(package_actions), transaction_menu);
  g_signal_connect_object(primary_mark_button,
                          "notify::visible",
                          G_CALLBACK(+[](GtkWidget *button, GParamSpec *, GtkMenuButton *menu) {
                            if (gtk_widget_get_visible(button)) {
                              gtk_menu_button_set_icon_name(menu, "pan-down-symbolic");
                            } else {
                              gtk_menu_button_set_label(menu, _("Package Actions"));
                            }
                          }),
                          transaction_menu,
                          G_CONNECT_DEFAULT);

  GtkWidget *transaction_popover = gtk_popover_new();
  GtkWidget *transaction_buttons = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_margin_start(transaction_buttons, 6);
  gtk_widget_set_margin_end(transaction_buttons, 6);
  gtk_widget_set_margin_top(transaction_buttons, 6);
  gtk_widget_set_margin_bottom(transaction_buttons, 6);
  gtk_popover_set_child(GTK_POPOVER(transaction_popover), transaction_buttons);
  gtk_menu_button_set_popover(GTK_MENU_BUTTON(transaction_menu), transaction_popover);

  GtkWidget *reinstall_button = ui_helpers_create_icon_button_with_fallback(
      "document-revert-symbolic", "view-refresh-symbolic", _("Mark for Reinstall"));
  gtk_widget_add_css_class(reinstall_button, "flat");
  gtk_widget_set_tooltip_text(reinstall_button, _("Reinstall the selected installed package."));
  gtk_box_append(GTK_BOX(transaction_buttons), reinstall_button);
  widgets.transaction_widgets.reinstall_button = GTK_BUTTON(reinstall_button);

  GtkWidget *remove_button = ui_helpers_create_icon_button("user-trash-symbolic", _("Mark for Removal"));
  gtk_widget_add_css_class(remove_button, "flat");
  gtk_widget_set_tooltip_text(remove_button, _("Mark the selected installed package for removal."));
  gtk_box_append(GTK_BOX(transaction_buttons), remove_button);
  widgets.transaction_widgets.remove_button = GTK_BUTTON(remove_button);

  GtkWidget *mark_listed_upgrades_button = ui_helpers_create_icon_button_with_fallback(
      "software-update-available-symbolic", "object-select-symbolic", _("Mark Listed Upgrades"));
  gtk_widget_add_css_class(mark_listed_upgrades_button, "flat");
  gtk_widget_set_tooltip_text(mark_listed_upgrades_button,
                              _("Add valid upgrade candidates from the current list to pending changes."));
  gtk_box_append(GTK_BOX(transaction_buttons), mark_listed_upgrades_button);
  widgets.transaction_widgets.mark_listed_upgrades_button = GTK_BUTTON(mark_listed_upgrades_button);

  GtkWidget *upgrade_all_button = ui_helpers_create_icon_button_with_fallback(
      "software-update-available-symbolic", "view-refresh-symbolic", _("Upgrade All"));
  gtk_widget_set_tooltip_text(upgrade_all_button, _("Preview all available package upgrades."));
  gtk_widget_add_css_class(upgrade_all_button, "flat");
  gtk_box_append(GTK_BOX(transaction_buttons), upgrade_all_button);
  widgets.transaction_widgets.upgrade_all_button = GTK_BUTTON(upgrade_all_button);

  GtkWidget *action_buttons[] = { reinstall_button, remove_button, mark_listed_upgrades_button, upgrade_all_button };
  for (GtkWidget *button : action_buttons) {
    gtk_widget_set_halign(gtk_button_get_child(GTK_BUTTON(button)), GTK_ALIGN_START);
    g_signal_connect_object(button,
                            "clicked",
                            G_CALLBACK(+[](GtkButton *, GtkPopover *popover) { gtk_popover_popdown(popover); }),
                            transaction_popover,
                            G_CONNECT_DEFAULT);
  }

  GtkWidget *tools_buttons = ui_helpers_create_button_flow();
  gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(tools_buttons), 2);
  gtk_widget_set_halign(tools_buttons, GTK_ALIGN_END);
  gtk_box_append(GTK_BOX(query_row), tools_buttons);

  GtkWidget *refresh_button = ui_helpers_create_icon_button("view-refresh-symbolic", _("Refresh Repositories"));
  gtk_widget_add_css_class(refresh_button, "flat");
  gtk_widget_set_tooltip_text(refresh_button, _("Refresh package data from enabled repositories."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(tools_buttons), refresh_button);
  query.refresh_button = GTK_BUTTON(refresh_button);

  GtkWidget *columns_button = gtk_menu_button_new();
  gtk_menu_button_set_label(GTK_MENU_BUTTON(columns_button), _("Columns"));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(tools_buttons), columns_button);
  gtk_widget_set_halign(columns_button, GTK_ALIGN_END);
  ui->columns_button = GTK_MENU_BUTTON(columns_button);

  // Keep the reboot notice separate from the status bar so searches and package details cannot replace it.
  GtkWidget *prepared_updates_banner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_add_css_class(prepared_updates_banner, "prepared-updates-banner");
  gtk_widget_set_visible(prepared_updates_banner, FALSE);
  gtk_box_append(GTK_BOX(controls_box), prepared_updates_banner);
  widgets.window_state.prepared_updates_banner = prepared_updates_banner;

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

  gtk_box_append(GTK_BOX(controls_box), ui_helpers_create_status_bar(&query.status_label));

  gtk_widget_set_vexpand(outer_paned, TRUE);
  gtk_box_append(GTK_BOX(vbox_root), outer_paned);

  GtkWidget *inner_paned = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
  // Keep the resize handle from capturing clicks on the adjacent info toggle.
  gtk_paned_set_wide_handle(GTK_PANED(inner_paned), TRUE);
  gtk_widget_add_css_class(inner_paned, "info-paned");
  gtk_box_append(GTK_BOX(vbox_main), inner_paned);
  gtk_widget_set_vexpand(inner_paned, TRUE);
  gtk_widget_set_hexpand(inner_paned, TRUE);
  int pos = config_load_paned_position();
  // Use the default split if the saved position would leave too little space for the package table.
  if (pos < 100) {
    pos = 400;
  }
  gtk_paned_set_position(GTK_PANED(inner_paned), pos);
  widgets.results.inner_paned = GTK_PANED(inner_paned);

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
  widgets.table.list_scroller = GTK_SCROLLED_WINDOW(scrolled_list);

  // Overlay the local filter on the table so opening it does not change the layout of the panels.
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
  widgets.table.quick_filter_bar = GTK_SEARCH_BAR(quick_filter_bar);
  widgets.table.quick_filter_entry = GTK_SEARCH_ENTRY(quick_filter_entry);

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

  GtkWidget *details_panel = package_details_view_create(details);
  gtk_paned_set_end_child(GTK_PANED(inner_paned), details_panel);
  ui->details_panel = details_panel;

  // Item count and transaction controls.
  GtkWidget *bottom_bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  gtk_widget_set_hexpand(bottom_bar, TRUE);
  gtk_widget_add_css_class(bottom_bar, "bottom-bar");
  gtk_box_append(GTK_BOX(vbox_root), bottom_bar);

  GtkWidget *results_summary = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_hexpand(results_summary, TRUE);
  gtk_box_append(GTK_BOX(bottom_bar), results_summary);

  GtkWidget *count_label = gtk_label_new(_("Items: 0"));
  gtk_label_set_xalign(GTK_LABEL(count_label), 0.0);
  gtk_label_set_ellipsize(GTK_LABEL(count_label), PANGO_ELLIPSIZE_END);
  gtk_box_append(GTK_BOX(results_summary), count_label);
  widgets.table.count_label = GTK_LABEL(count_label);

  GtkWidget *search_results_label = gtk_label_new(nullptr);
  gtk_label_set_xalign(GTK_LABEL(search_results_label), 0.0f);
  gtk_label_set_ellipsize(GTK_LABEL(search_results_label), PANGO_ELLIPSIZE_END);
  gtk_widget_set_visible(search_results_label, FALSE);
  gtk_box_append(GTK_BOX(results_summary), search_results_label);
  query.search_results_label = GTK_LABEL(search_results_label);

  GtkWidget *warmup_label = gtk_label_new(_("Loading package data..."));
  gtk_label_set_xalign(GTK_LABEL(warmup_label), 1.0);
  gtk_label_set_ellipsize(GTK_LABEL(warmup_label), PANGO_ELLIPSIZE_END);
  gtk_widget_set_visible(warmup_label, FALSE);
  gtk_box_append(GTK_BOX(bottom_bar), warmup_label);
  widgets.window_state.backend_warmup_label = GTK_LABEL(warmup_label);

  GtkWidget *query_duration_label = gtk_label_new("");
  gtk_label_set_xalign(GTK_LABEL(query_duration_label), 1.0);
  gtk_label_set_ellipsize(GTK_LABEL(query_duration_label), PANGO_ELLIPSIZE_END);
  gtk_label_set_max_width_chars(GTK_LABEL(query_duration_label), 60);
  gtk_widget_set_visible(query_duration_label, FALSE);
  gtk_box_append(GTK_BOX(bottom_bar), query_duration_label);
  widgets.window_state.query_duration_label = GTK_LABEL(query_duration_label);

  GtkWidget *pending_count_label = gtk_label_new(_("No pending changes."));
  gtk_label_set_ellipsize(GTK_LABEL(pending_count_label), PANGO_ELLIPSIZE_END);
  gtk_box_append(GTK_BOX(bottom_bar), pending_count_label);
  widgets.transaction_widgets.pending_count_label = GTK_LABEL(pending_count_label);

  GtkWidget *footer_actions = ui_helpers_create_button_flow();
  gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(footer_actions), 2);
  gtk_widget_set_halign(footer_actions, GTK_ALIGN_END);
  gtk_box_append(GTK_BOX(bottom_bar), footer_actions);

  GtkWidget *clear_pending_button = ui_helpers_create_icon_button("edit-clear-symbolic", _("Clear"));
  gtk_widget_add_css_class(clear_pending_button, "flat");
  gtk_widget_set_tooltip_text(clear_pending_button, _("Clear all pending package changes."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(footer_actions), clear_pending_button);
  widgets.transaction_widgets.clear_pending_button = GTK_BUTTON(clear_pending_button);

  GtkWidget *apply_button = ui_helpers_create_icon_button("system-run-symbolic", _("Review Changes..."));
  gtk_widget_add_css_class(apply_button, "suggested-action");
  gtk_widget_set_tooltip_text(apply_button, _("Review and apply pending package changes."));
  ui_helpers_append_flow_button(GTK_FLOW_BOX(footer_actions), apply_button);
  gtk_widget_set_halign(apply_button, GTK_ALIGN_END);
  widgets.transaction_widgets.apply_button = GTK_BUTTON(apply_button);
}
