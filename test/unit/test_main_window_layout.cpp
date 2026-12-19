// SPDX-License-Identifier: MIT
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "test_gtk_utils.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/window/main_window_layout.hpp"
#include "ui/transaction/pending_transaction_view.hpp"
#include "i18n.hpp"

#include <memory>

// Only the overflowing controls should scroll. The package table and Apply controls remain outside that scroller.
TEST_CASE("Main window controls scroll on small displays", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for main window layout tests.");
  }

  const gboolean overlay_scrolling = GENERATE(TRUE, FALSE);
  CAPTURE(overlay_scrolling);
  // Exercise both scrollbar modes and restore the original GTK setting after each run.
  GtkSettings *settings = gtk_settings_get_default();
  struct RestoreOverlayScrolling {
    GtkSettings *settings;
    gboolean value = TRUE;

    ~RestoreOverlayScrolling()
    {
      g_object_set(settings, "gtk-overlay-scrolling", value, nullptr);
    }
  } restore { settings };
  g_object_get(settings, "gtk-overlay-scrolling", &restore.value, nullptr);
  g_object_set(settings, "gtk-overlay-scrolling", overlay_scrolling, nullptr);

  MainWindowUiState widgets;
  AppWidgets ui;
  std::unique_ptr<GtkWindow, decltype(&gtk_window_destroy)> window(GTK_WINDOW(gtk_window_new()), gtk_window_destroy);
  ui.window = GTK_WIDGET(window.get());

  GMenu *menu_model = g_menu_new();
  GtkWidget *menu_bar = gtk_popover_menu_bar_new_from_model(G_MENU_MODEL(menu_model));
  g_object_unref(menu_model);
  main_window_build_layout(&ui, menu_bar, widgets);

  REQUIRE(GTK_IS_BUTTON(widgets.query.list_pending_button));
  CHECK(gtk_stack_get_child_by_name(widgets.results.details.details_stack, "pending") == nullptr);
  REQUIRE(GTK_IS_BUTTON(widgets.transaction_widgets.primary_mark_button));
  REQUIRE(GTK_IS_BUTTON(widgets.transaction_widgets.apply_button));
  REQUIRE(GTK_IS_BUTTON(widgets.transaction_widgets.clear_pending_button));
  REQUIRE(GTK_IS_SCROLLED_WINDOW(widgets.table.list_scroller));
  REQUIRE(GTK_IS_LABEL(widgets.table.count_label));

  // Exercise overflow even when the ordinary toolbar fits on a small display.
  gtk_label_set_text(GTK_LABEL(gtk_check_button_get_child(widgets.query.latest_checkbox)),
                     "Version la plus récente uniquement");
  ui_helpers_set_icon_button(widgets.query.search_button,
                             "edit-find-symbolic",
                             "Rechercher les packages correspondant aux critères sélectionnés");
  GtkWidget *primary_mark_button = GTK_WIDGET(widgets.transaction_widgets.primary_mark_button);
  CHECK_FALSE(gtk_widget_get_visible(primary_mark_button));
  ui_helpers_set_icon_button(GTK_BUTTON(primary_mark_button), "list-add-symbolic", "Marquer pour installation");
  gtk_widget_set_visible(primary_mark_button, TRUE);
  ui_helpers_set_icon_button(
      widgets.transaction_widgets.apply_button, "system-run-symbolic", "Appliquer les transactions");
  ui_helpers_set_icon_button(
      widgets.transaction_widgets.clear_pending_button, "edit-clear-symbolic", "Effacer les transactions");

  constexpr int compact_width = 400;
  constexpr int compact_height = 260;
  GtkWidget *root = gtk_window_get_child(window.get());

  int minimum_width = 0;
  int minimum_height = 0;
  gtk_widget_measure(root, GTK_ORIENTATION_HORIZONTAL, -1, &minimum_width, nullptr, nullptr, nullptr);
  gtk_widget_measure(root, GTK_ORIENTATION_VERTICAL, compact_width, &minimum_height, nullptr, nullptr, nullptr);
  CHECK(minimum_width <= compact_width);
  CHECK(minimum_height <= compact_height);

  GtkWidget *scroller = gtk_widget_get_ancestor(GTK_WIDGET(widgets.query.entry), GTK_TYPE_SCROLLED_WINDOW);
  REQUIRE(scroller != nullptr);
  GtkWidget *viewport = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(scroller));
  REQUIRE(GTK_IS_VIEWPORT(viewport));
  CHECK(gtk_viewport_get_scroll_to_focus(GTK_VIEWPORT(viewport)));
  CHECK_FALSE(gtk_widget_is_ancestor(GTK_WIDGET(widgets.table.list_scroller), scroller));
  CHECK_FALSE(gtk_widget_is_ancestor(GTK_WIDGET(widgets.table.count_label), scroller));
  CHECK_FALSE(gtk_widget_is_ancestor(GTK_WIDGET(widgets.transaction_widgets.apply_button), scroller));
  CHECK_FALSE(gtk_widget_is_ancestor(GTK_WIDGET(widgets.transaction_widgets.clear_pending_button), scroller));
  CHECK(gtk_widget_is_ancestor(primary_mark_button, scroller));
  CHECK(gtk_widget_get_ancestor(primary_mark_button, GTK_TYPE_POPOVER) == nullptr);
  GtkWidget *actions_menu = gtk_widget_get_next_sibling(primary_mark_button);
  REQUIRE(GTK_IS_MENU_BUTTON(actions_menu));
  GtkWidget *action_popover = GTK_WIDGET(gtk_menu_button_get_popover(GTK_MENU_BUTTON(actions_menu)));
  REQUIRE(GTK_IS_POPOVER(action_popover));
  CHECK(gtk_widget_is_ancestor(GTK_WIDGET(widgets.transaction_widgets.remove_button), action_popover));
  CHECK(gtk_widget_is_ancestor(GTK_WIDGET(widgets.transaction_widgets.reinstall_button), action_popover));
  CHECK(gtk_widget_is_ancestor(GTK_WIDGET(widgets.transaction_widgets.mark_listed_upgrades_button), action_popover));
  CHECK(gtk_widget_is_ancestor(GTK_WIDGET(widgets.transaction_widgets.upgrade_all_button), action_popover));

  gtk_widget_set_visible(widgets.window_state.prepared_updates_banner, TRUE);
  GtkAdjustment *horizontal = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(scroller));
  GtkAdjustment *vertical = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroller));
  gtk_widget_allocate(root, compact_width, compact_height, -1, nullptr);
  CHECK(gtk_adjustment_get_upper(horizontal) > gtk_adjustment_get_page_size(horizontal));
  CHECK(gtk_adjustment_get_upper(vertical) > gtk_adjustment_get_page_size(vertical));

  GtkWidget *controls = gtk_viewport_get_child(GTK_VIEWPORT(viewport));

  // With enough height, a horizontal scrollbar must not cause vertical scrolling.
  gtk_widget_allocate(root, compact_width, 820, -1, nullptr);
  CHECK(gtk_adjustment_get_upper(horizontal) > gtk_adjustment_get_page_size(horizontal));
  CHECK(gtk_adjustment_get_upper(vertical) == Catch::Approx(gtk_adjustment_get_page_size(vertical)));

  REQUIRE(GTK_IS_LABEL(widgets.query.search_results_label));
  GtkWidget *search_results_label = GTK_WIDGET(widgets.query.search_results_label);
  GtkWidget *package_table = GTK_WIDGET(widgets.table.list_scroller);
  GtkWidget *results_pane = GTK_WIDGET(widgets.results.inner_paned);
  const int table_height = gtk_widget_get_height(package_table);
  const int pane_height = gtk_widget_get_height(results_pane);
  REQUIRE(table_height > 0);

  gtk_label_set_text(widgets.query.search_results_label, "Search results for 'example-package-with-a-long-name'");
  gtk_widget_set_visible(search_results_label, TRUE);
  gtk_widget_allocate(root, compact_width, 820, -1, nullptr);
  CHECK(gtk_widget_get_height(search_results_label) > 0);
  CHECK(gtk_widget_get_height(package_table) == table_height);
  CHECK(gtk_widget_get_height(results_pane) == pane_height);
  gtk_widget_set_visible(search_results_label, FALSE);

  int wide_width = 0;
  gtk_widget_measure(controls, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &wide_width, nullptr, nullptr);
  gtk_widget_allocate(root, wide_width, 820, -1, nullptr);
  CHECK(gtk_adjustment_get_upper(horizontal) == Catch::Approx(gtk_adjustment_get_page_size(horizontal)));
  CHECK(gtk_adjustment_get_upper(vertical) == Catch::Approx(gtk_adjustment_get_page_size(vertical)));

  // At a wide size the toolbar must not reserve space for wrapped rows.
  int toolbar_height = 0;
  gtk_widget_measure(
      controls, GTK_ORIENTATION_VERTICAL, gtk_widget_get_width(viewport), nullptr, &toolbar_height, nullptr, nullptr);
  CHECK(gtk_widget_get_height(viewport) == toolbar_height);

  // Shrinking again must still allow both axes to scroll.
  gtk_widget_allocate(root, compact_width, compact_height, -1, nullptr);
  CHECK(gtk_adjustment_get_upper(horizontal) > gtk_adjustment_get_page_size(horizontal));
  CHECK(gtk_adjustment_get_upper(vertical) > gtk_adjustment_get_page_size(vertical));

  // A two-button group must not reserve space for empty columns.
  auto check_group_width = [](GtkWidget *button) {
    GtkWidget *group = gtk_widget_get_ancestor(button, GTK_TYPE_FLOW_BOX);
    REQUIRE(group != nullptr);

    GtkWidget *first = gtk_widget_get_first_child(group);
    GtkWidget *last = gtk_widget_get_last_child(group);
    REQUIRE(first != nullptr);
    REQUIRE(last != first);
    REQUIRE(gtk_widget_get_next_sibling(first) == last);

    int first_width = 0;
    int last_width = 0;
    int group_width = 0;
    gtk_widget_measure(first, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &first_width, nullptr, nullptr);
    gtk_widget_measure(last, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &last_width, nullptr, nullptr);
    gtk_widget_measure(group, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &group_width, nullptr, nullptr);
    CHECK(group_width ==
          first_width + last_width + static_cast<int>(gtk_flow_box_get_column_spacing(GTK_FLOW_BOX(group))));
  };

  check_group_width(GTK_WIDGET(widgets.transaction_widgets.apply_button));
  check_group_width(GTK_WIDGET(ui.columns_button));
}

// The pending count must remain visible during preview preparation.
TEST_CASE("Pending footer shows marked changes and preview progress", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for pending footer tests.");
  }

  MainWindowUiState widgets;
  AppWidgets ui;
  std::unique_ptr<GtkWindow, decltype(&gtk_window_destroy)> window(GTK_WINDOW(gtk_window_new()), gtk_window_destroy);
  ui.window = GTK_WIDGET(window.get());

  GMenu *menu_model = g_menu_new();
  GtkWidget *menu_bar = gtk_popover_menu_bar_new_from_model(G_MENU_MODEL(menu_model));
  g_object_unref(menu_model);
  main_window_build_layout(&ui, menu_bar, widgets);

  auto &buttons = widgets.transaction_widgets;
  auto label = [](GtkButton *button) {
    GtkWidget *box = gtk_button_get_child(button);
    GtkWidget *label_widget = gtk_widget_get_last_child(box);
    if (GTK_IS_STACK(label_widget)) {
      label_widget = gtk_stack_get_visible_child(GTK_STACK(label_widget));
    }
    REQUIRE(GTK_IS_LABEL(label_widget));
    return std::string(gtk_label_get_text(GTK_LABEL(label_widget)));
  };
  auto icon = [](GtkButton *button) {
    GtkWidget *box = gtk_button_get_child(button);
    GtkWidget *image = gtk_widget_get_first_child(box);
    REQUIRE(GTK_IS_IMAGE(image));
    REQUIRE(gtk_widget_get_visible(image));
    return std::string(gtk_image_get_icon_name(GTK_IMAGE(image)));
  };

  REQUIRE(GTK_IS_LABEL(buttons.pending_count_label));
  CHECK(icon(buttons.apply_button) == "system-run-symbolic");
  CHECK(icon(buttons.clear_pending_button) == "edit-clear-symbolic");
  CHECK(label(buttons.clear_pending_button) == _("Clear"));
  CHECK(std::string(gtk_label_get_text(buttons.pending_count_label)) == _("No pending changes."));
  CHECK(label(buttons.apply_button) == _("Review Changes..."));
  CHECK(label(widgets.query.list_pending_button) == _("Pending"));

  widgets.transaction_state.actions.push_back({ PendingAction::INSTALL, "example-1-1.noarch", "example-1-1.noarch" });
  pending_transaction_update_footer(&widgets);
  CHECK(std::string(gtk_label_get_text(buttons.pending_count_label)) ==
        dnfui_i18n_format_count(1, "%zu pending change", "%zu pending changes"));
  CHECK(label(buttons.apply_button) == _("Review Changes..."));
  CHECK(label(widgets.query.list_pending_button) == dnfui_i18n_format_count(1, "Pending (%zu)", "Pending (%zu)"));

  widgets.transaction_state.actions.push_back({ PendingAction::REMOVE, "other-1-1.noarch", "other-1-1.noarch" });
  pending_transaction_update_footer(&widgets);
  CHECK(label(widgets.query.list_pending_button) == dnfui_i18n_format_count(2, "Pending (%zu)", "Pending (%zu)"));
  widgets.transaction_state.actions.pop_back();
  pending_transaction_update_footer(&widgets);
  CHECK(label(widgets.query.list_pending_button) == dnfui_i18n_format_count(1, "Pending (%zu)", "Pending (%zu)"));

  // Updating the pending count must not overwrite Stop while the pending list is loading.
  widgets.query_state.active_request.cancellable = g_cancellable_new();
  widgets.query_state.active_request.kind = PackageListRequestKind::LIST_PENDING;
  ui_helpers_set_icon_button(widgets.query.list_pending_button, "process-stop-symbolic", _("Stop"));
  pending_transaction_update_footer(&widgets);
  CHECK(label(widgets.query.list_pending_button) == _("Stop"));
  g_object_unref(widgets.query_state.active_request.cancellable);
  widgets.query_state.active_request = {};
  pending_transaction_update_pending_indicator(&widgets);
  CHECK(label(widgets.query.list_pending_button) == dnfui_i18n_format_count(1, "Pending (%zu)", "Pending (%zu)"));

  widgets.transaction_state.preview_request_in_progress = true;
  pending_transaction_update_footer(&widgets);
  CHECK(std::string(gtk_label_get_text(buttons.pending_count_label)) ==
        dnfui_i18n_format_count(1, "%zu pending change", "%zu pending changes"));
  CHECK(label(buttons.apply_button) == _("Preparing Preview..."));
  CHECK(icon(buttons.apply_button) == "system-run-symbolic");
  CHECK(label(widgets.query.list_pending_button) == dnfui_i18n_format_count(1, "Pending (%zu)", "Pending (%zu)"));

  widgets.transaction_state.preview_request_in_progress = false;
  widgets.transaction_state.actions.clear();
  pending_transaction_update_footer(&widgets);
  CHECK(std::string(gtk_label_get_text(buttons.pending_count_label)) == _("No pending changes."));
  CHECK(label(buttons.apply_button) == _("Review Changes..."));
  CHECK(icon(buttons.apply_button) == "system-run-symbolic");
  CHECK(label(widgets.query.list_pending_button) == _("Pending"));
}
