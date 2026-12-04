// -----------------------------------------------------------------------------
// test_ui_helpers.cpp
// Shared UI helper tests
// -----------------------------------------------------------------------------
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "test_gtk_utils.hpp"
#include "i18n.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets_internal.hpp"
#include "ui/details/package_details_view.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"
#include "ui/transaction/pending_transaction_view.hpp"

#include <string>

// -----------------------------------------------------------------------------
// A narrow toolbar needs more rows without changing the buttons' natural sizes.
// -----------------------------------------------------------------------------
TEST_CASE("Toolbar wraps whole buttons at narrow widths", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for toolbar button tests.");
  }

  GtkWidget *flow = ui_helpers_create_button_flow();
  g_object_ref_sink(flow);

  GtkWidget *mark = ui_helpers_create_icon_button("list-add-symbolic", "Marquer pour installation");
  GtkWidget *apply = ui_helpers_create_icon_button("system-run-symbolic", "Appliquer les transactions");
  GtkWidget *clear = ui_helpers_create_icon_button("edit-clear-symbolic", "Effacer les transactions");
  ui_helpers_append_flow_button(GTK_FLOW_BOX(flow), mark);
  ui_helpers_append_flow_button(GTK_FLOW_BOX(flow), apply);
  ui_helpers_append_flow_button(GTK_FLOW_BOX(flow), clear);

  int minimum = 0;
  int natural = 0;
  gtk_widget_measure(flow, GTK_ORIENTATION_HORIZONTAL, -1, &minimum, &natural, nullptr, nullptr);
  CHECK(minimum < natural);

  int narrow_height = 0;
  int wide_height = 0;
  gtk_widget_measure(flow, GTK_ORIENTATION_VERTICAL, minimum, &narrow_height, nullptr, nullptr, nullptr);
  gtk_widget_measure(flow, GTK_ORIENTATION_VERTICAL, natural, &wide_height, nullptr, nullptr, nullptr);
  CHECK(narrow_height > wide_height);

  gtk_widget_allocate(flow, natural, wide_height, -1, nullptr);
  int button_width = gtk_widget_get_width(mark);
  int button_height = gtk_widget_get_height(mark);
  CHECK(button_width > 0);
  CHECK(button_height > 0);

  gtk_widget_allocate(flow, minimum, narrow_height, -1, nullptr);
  CHECK(gtk_widget_get_width(mark) == button_width);
  CHECK(gtk_widget_get_height(mark) == button_height);
  CHECK(gtk_widget_get_focusable(mark));
  CHECK_FALSE(gtk_widget_get_focusable(gtk_widget_get_parent(mark)));

  g_object_unref(flow);
}

// -----------------------------------------------------------------------------
// Disabled toolbar buttons must not interrupt keyboard navigation.
// -----------------------------------------------------------------------------
TEST_CASE("Toolbar keyboard focus skips disabled buttons", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for toolbar button tests.");
  }

  GtkWindow *window = GTK_WINDOW(gtk_window_new());
  GtkWidget *flow = ui_helpers_create_button_flow();
  gtk_window_set_child(window, flow);

  GtkWidget *mark = ui_helpers_create_icon_button("list-add-symbolic", "Mark");
  GtkWidget *apply = ui_helpers_create_icon_button("system-run-symbolic", "Apply");
  GtkWidget *clear = ui_helpers_create_icon_button("edit-clear-symbolic", "Clear");
  gtk_widget_set_sensitive(apply, FALSE);

  ui_helpers_append_flow_button(GTK_FLOW_BOX(flow), mark);
  ui_helpers_append_flow_button(GTK_FLOW_BOX(flow), apply);
  ui_helpers_append_flow_button(GTK_FLOW_BOX(flow), clear);

  GtkWidget *apply_child = gtk_widget_get_parent(apply);
  CHECK_FALSE(gtk_widget_get_sensitive(apply_child));

  gtk_window_set_focus(window, mark);
  CHECK(gtk_widget_child_focus(flow, GTK_DIR_TAB_FORWARD));
  CHECK(gtk_window_get_focus(window) == clear);
  CHECK(gtk_widget_child_focus(flow, GTK_DIR_TAB_BACKWARD));
  CHECK(gtk_window_get_focus(window) == mark);

  gtk_widget_set_sensitive(apply, TRUE);
  CHECK(gtk_widget_get_sensitive(apply_child));
  CHECK(gtk_widget_child_focus(flow, GTK_DIR_TAB_FORWARD));
  CHECK(gtk_window_get_focus(window) == apply);

  gtk_widget_set_sensitive(apply, FALSE);
  CHECK_FALSE(gtk_widget_get_sensitive(apply_child));

  gtk_window_destroy(window);
}

// -----------------------------------------------------------------------------
// A horizontal scrollbar must leave enough height for the detail tabs.
// -----------------------------------------------------------------------------
TEST_CASE("Horizontal scrolling keeps detail tabs fully visible", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for horizontal scrolling tests.");
  }

  GtkWidget *stack = gtk_stack_new();
  g_object_ref_sink(stack);
  gtk_stack_add_titled(GTK_STACK(stack), gtk_label_new("First page"), "first", "Package Description");
  gtk_stack_add_titled(GTK_STACK(stack), gtk_label_new("Second page"), "second", "Package Dependencies");

  GtkWidget *switcher = gtk_stack_switcher_new();
  gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(switcher), GTK_STACK(stack));
  GtkWidget *box = ui_helpers_create_horizontal_scroller(switcher);
  g_object_ref_sink(box);
  GtkWidget *scroller = gtk_widget_get_first_child(box);
  GtkWidget *scrollbar = gtk_widget_get_last_child(box);
  GtkWidget *viewport = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(scroller));

  int wide_width = 0;
  int wide_height = 0;
  gtk_widget_measure(switcher, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &wide_width, nullptr, nullptr);
  gtk_widget_measure(box, GTK_ORIENTATION_VERTICAL, wide_width, &wide_height, nullptr, nullptr, nullptr);
  gtk_widget_allocate(box, wide_width, wide_height, -1, nullptr);
  CHECK_FALSE(gtk_widget_get_visible(scrollbar));

  int narrow_width = wide_width / 2;
  gtk_widget_allocate(box, narrow_width, wide_height, -1, nullptr);
  CHECK(gtk_widget_get_visible(scrollbar));

  int narrow_height = 0;
  gtk_widget_measure(box, GTK_ORIENTATION_VERTICAL, narrow_width, &narrow_height, nullptr, nullptr, nullptr);
  CHECK(narrow_height > wide_height);
  gtk_widget_allocate(box, narrow_width, narrow_height, -1, nullptr);
  CHECK(gtk_widget_get_height(viewport) >= gtk_widget_get_height(switcher));

  gtk_widget_allocate(box, wide_width, narrow_height, -1, nullptr);
  CHECK_FALSE(gtk_widget_get_visible(scrollbar));

  g_object_unref(box);
  g_object_unref(stack);
}

// -----------------------------------------------------------------------------
// Keep the entry usable without moving or recreating it when the layout changes.
// -----------------------------------------------------------------------------
TEST_CASE("Search entry moves to its own row at narrow widths", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for search row tests.");
  }

  GtkWidget *entry = gtk_entry_new();
  gtk_editable_set_width_chars(GTK_EDITABLE(entry), 24);
  gtk_editable_set_text(GTK_EDITABLE(entry), "kernel-devel");
  GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 7);
  gtk_box_append(GTK_BOX(controls), gtk_button_new_with_label("Rechercher"));
  gtk_box_append(GTK_BOX(controls), gtk_button_new_with_label("Options de recherche"));

  GtkWidget *row = ui_helpers_create_search_row(entry, controls);
  g_object_ref_sink(row);

  int minimum = 0;
  int natural = 0;
  gtk_widget_measure(row, GTK_ORIENTATION_HORIZONTAL, -1, &minimum, &natural, nullptr, nullptr);
  CHECK(minimum < natural);

  int wide_height = 0;
  gtk_widget_measure(row, GTK_ORIENTATION_VERTICAL, natural, &wide_height, nullptr, nullptr, nullptr);
  gtk_widget_allocate(row, natural, wide_height, -1, nullptr);
  graphene_rect_t entry_bounds {};
  graphene_rect_t controls_bounds {};
  REQUIRE(gtk_widget_compute_bounds(entry, row, &entry_bounds));
  REQUIRE(gtk_widget_compute_bounds(controls, row, &controls_bounds));
  CHECK(entry_bounds.origin.y == Catch::Approx(controls_bounds.origin.y));
  CHECK(entry_bounds.origin.x + entry_bounds.size.width < controls_bounds.origin.x);

  int narrow_height = 0;
  gtk_widget_measure(row, GTK_ORIENTATION_VERTICAL, minimum, &narrow_height, nullptr, nullptr, nullptr);
  CHECK(narrow_height > wide_height);

  int unconstrained_height = 0;
  gtk_widget_measure(row, GTK_ORIENTATION_VERTICAL, -1, &unconstrained_height, nullptr, nullptr, nullptr);
  CHECK(unconstrained_height == narrow_height);

  gtk_widget_allocate(row, minimum, narrow_height, -1, nullptr);
  REQUIRE(gtk_widget_compute_bounds(entry, row, &entry_bounds));
  REQUIRE(gtk_widget_compute_bounds(controls, row, &controls_bounds));
  CHECK(entry_bounds.size.width == Catch::Approx(minimum));
  CHECK(entry_bounds.origin.y + entry_bounds.size.height < controls_bounds.origin.y);
  CHECK(gtk_widget_get_parent(entry) == row);
  CHECK(std::string(gtk_editable_get_text(GTK_EDITABLE(entry))) == "kernel-devel");

  gtk_widget_allocate(row, natural, wide_height, -1, nullptr);
  REQUIRE(gtk_widget_compute_bounds(entry, row, &entry_bounds));
  REQUIRE(gtk_widget_compute_bounds(controls, row, &controls_bounds));
  CHECK(entry_bounds.origin.y == Catch::Approx(controls_bounds.origin.y));

  g_object_unref(row);
}

// -----------------------------------------------------------------------------
// Starting or stopping a search must not change the layout at the wrap threshold.
// -----------------------------------------------------------------------------
TEST_CASE("Search row width stays stable while searching", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for search row tests.");
  }

  GtkWidget *entry = gtk_entry_new();
  gtk_editable_set_width_chars(GTK_EDITABLE(entry), 24);
  GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 7);
  GtkWidget *button = ui_helpers_create_icon_button("edit-find-symbolic", "Rechercher", "Arrêt");
  GtkWidget *spinner = nullptr;
  gtk_box_append(GTK_BOX(controls), button);
  gtk_box_append(GTK_BOX(controls), widgets_create_spinner_slot(&spinner));
  CHECK_FALSE(gtk_widget_get_child_visible(spinner));

  GtkWidget *row = ui_helpers_create_search_row(entry, controls);
  g_object_ref_sink(row);

  int entry_minimum = 0;
  int entry_natural = 0;
  gtk_widget_measure(entry, GTK_ORIENTATION_HORIZONTAL, -1, &entry_minimum, &entry_natural, nullptr, nullptr);
  int natural = 0;
  gtk_widget_measure(row, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &natural, nullptr, nullptr);
  int width = natural - entry_natural + entry_minimum;
  int height = 0;
  gtk_widget_measure(row, GTK_ORIENTATION_VERTICAL, width, &height, nullptr, nullptr, nullptr);
  gtk_widget_allocate(row, width, height, -1, nullptr);
  graphene_rect_t original {};
  REQUIRE(gtk_widget_compute_bounds(button, row, &original));

  ui_helpers_set_icon_button(GTK_BUTTON(button), "process-stop-symbolic", "Arrêt");
  widgets_spinner_acquire(GTK_SPINNER(spinner));

  int active_natural = 0;
  int active_height = 0;
  gtk_widget_measure(row, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &active_natural, nullptr, nullptr);
  gtk_widget_measure(row, GTK_ORIENTATION_VERTICAL, width, &active_height, nullptr, nullptr, nullptr);
  CHECK(active_natural == natural);
  CHECK(active_height == height);
  gtk_widget_allocate(row, width, height, -1, nullptr);

  graphene_rect_t active {};
  REQUIRE(gtk_widget_compute_bounds(button, row, &active));
  CHECK(active.origin.x == Catch::Approx(original.origin.x));
  CHECK(active.origin.y == Catch::Approx(original.origin.y));
  CHECK(active.size.width == Catch::Approx(original.size.width));
  CHECK(gtk_spinner_get_spinning(GTK_SPINNER(spinner)));
  CHECK(gtk_widget_get_child_visible(spinner));

  widgets_spinner_release(GTK_SPINNER(spinner));
  ui_helpers_set_icon_button(GTK_BUTTON(button), "edit-find-symbolic", "Rechercher");
  CHECK_FALSE(gtk_spinner_get_spinning(GTK_SPINNER(spinner)));
  CHECK_FALSE(gtk_widget_get_child_visible(spinner));
  gtk_widget_measure(row, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &active_natural, nullptr, nullptr);
  CHECK(active_natural == natural);

  g_object_unref(row);
}

// -----------------------------------------------------------------------------
// Each details panel has its own widgets and file count.
// -----------------------------------------------------------------------------
TEST_CASE("Package details views keep their file counts separate", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for package details view tests.");
  }

  PackageDetailsView first;
  PackageDetailsView second;
  GtkWidget *first_panel = package_details_view_create(first);
  GtkWidget *second_panel = package_details_view_create(second);
  g_object_ref_sink(first_panel);
  g_object_ref_sink(second_panel);

  CHECK(first.details_stack != second.details_stack);
  CHECK(first.files_model != second.files_model);
  CHECK(gtk_stack_get_child_by_name(first.details_stack, "description") != nullptr);
  CHECK(gtk_stack_get_child_by_name(first.details_stack, "common") != nullptr);
  CHECK(gtk_stack_get_child_by_name(first.details_stack, "files") != nullptr);
  CHECK(gtk_stack_get_child_by_name(first.details_stack, "dependencies") != nullptr);
  CHECK(gtk_stack_get_child_by_name(first.details_stack, "changelog") != nullptr);
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(first.copy_description_button)));

  package_details_view_show_files(first, { "/usr/bin/example", "/usr/share/example" }, "No files.");
  std::string expected = dnfui_i18n_format_two_counts(2, 2, "%zu of %zu file", "%zu of %zu files");
  CHECK(std::string(gtk_label_get_text(first.files_count_label)) == expected);
  CHECK(std::string(gtk_label_get_text(second.files_count_label)).empty());
  CHECK(gtk_widget_get_visible(GTK_WIDGET(first.files_count_label)));
  CHECK(gtk_widget_get_sensitive(GTK_WIDGET(first.files_search_entry)));
  CHECK_FALSE(gtk_widget_get_visible(GTK_WIDGET(second.files_count_label)));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(second.files_search_entry)));

  g_object_unref(first_panel);
  g_object_unref(second_panel);
}

// -----------------------------------------------------------------------------
// Loading and error messages must not retain the previous package's filter.
// -----------------------------------------------------------------------------
TEST_CASE("Package details file messages reset filtering and counts", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for package details view tests.");
  }

  PackageDetailsView view;
  GtkWidget *panel = package_details_view_create(view);
  g_object_ref_sink(panel);

  package_details_view_show_files(view, { "/usr/bin/example", "/usr/share/example" }, "No files.");
  gtk_filter_list_model_set_incremental(view.filtered_files_model, FALSE);
  gtk_editable_set_text(GTK_EDITABLE(view.files_search_entry), "bin");
  g_signal_emit_by_name(view.files_search_entry, "search-changed");
  CHECK(g_list_model_get_n_items(G_LIST_MODEL(view.filtered_files_model)) == 1);
  CHECK(std::string(gtk_label_get_text(view.files_count_label)) ==
        dnfui_i18n_format_two_counts(1, 2, "%zu of %zu file", "%zu of %zu files"));

  package_details_view_show_files_message(view, "Loading files.");
  CHECK_FALSE(gtk_widget_get_visible(GTK_WIDGET(view.files_count_label)));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(view.files_search_entry)));
  CHECK(std::string(gtk_editable_get_text(GTK_EDITABLE(view.files_search_entry))).empty());
  CHECK(g_list_model_get_n_items(G_LIST_MODEL(view.filtered_files_model)) == 1);
  REQUIRE(g_list_model_get_n_items(G_LIST_MODEL(view.files_model)) == 1);
  CHECK(std::string(gtk_string_list_get_string(view.files_model, 0)) == "Loading files.");

  package_details_view_show_files(view, {}, "No files.");
  CHECK(gtk_widget_get_visible(GTK_WIDGET(view.files_count_label)));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(view.files_search_entry)));
  CHECK(std::string(gtk_label_get_text(view.files_count_label)) ==
        dnfui_i18n_format_two_counts(0, 0, "%zu of %zu file", "%zu of %zu files"));
  REQUIRE(g_list_model_get_n_items(G_LIST_MODEL(view.files_model)) == 1);
  CHECK(std::string(gtk_string_list_get_string(view.files_model, 0)) == "No files.");

  package_details_view_show_files(view, { "/path/with\nnewline" }, "No files.");
  CHECK(gtk_widget_get_sensitive(GTK_WIDGET(view.files_search_entry)));
  REQUIRE(g_list_model_get_n_items(G_LIST_MODEL(view.files_model)) == 1);
  CHECK(std::string(gtk_string_list_get_string(view.files_model, 0)) == "/path/with\nnewline");
  package_details_view_show_files_message(view, "Error loading files.");
  CHECK_FALSE(gtk_widget_get_visible(GTK_WIDGET(view.files_count_label)));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(view.files_search_entry)));
  REQUIRE(g_list_model_get_n_items(G_LIST_MODEL(view.files_model)) == 1);
  CHECK(std::string(gtk_string_list_get_string(view.files_model, 0)) == "Error loading files.");

  g_object_unref(panel);
}

// -----------------------------------------------------------------------------
// Selected package actions control both button availability and mark labels.
// -----------------------------------------------------------------------------
TEST_CASE("Resolved package actions update the transaction buttons", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for transaction button tests.");
  }

  PendingTransactionWidgets widgets;
  widgets.install_button = GTK_BUTTON(ui_helpers_create_icon_button("list-add-symbolic", ""));
  widgets.remove_button = GTK_BUTTON(ui_helpers_create_icon_button("user-trash-symbolic", ""));
  widgets.reinstall_button = GTK_BUTTON(ui_helpers_create_icon_button("document-revert-symbolic", ""));
  g_object_ref_sink(widgets.install_button);
  g_object_ref_sink(widgets.remove_button);
  g_object_ref_sink(widgets.reinstall_button);

  auto label = [](GtkButton *button) {
    GtkWidget *box = gtk_button_get_child(button);
    return std::string(gtk_label_get_text(GTK_LABEL(gtk_widget_get_last_child(box))));
  };

  PendingTransactionSelectionActions actions;
  actions.can_install = true;
  actions.can_remove = true;
  actions.can_reinstall = true;
  actions.rows.install_is_upgrade = true;
  pending_transaction_update_selection_buttons(widgets, actions);
  CHECK(gtk_widget_get_sensitive(GTK_WIDGET(widgets.install_button)));
  CHECK(gtk_widget_get_sensitive(GTK_WIDGET(widgets.remove_button)));
  CHECK(gtk_widget_get_sensitive(GTK_WIDGET(widgets.reinstall_button)));
  CHECK(label(widgets.install_button) == _("Mark for Upgrade"));

  actions.install_is_pending = true;
  pending_transaction_update_selection_buttons(widgets, actions);
  CHECK(label(widgets.install_button) == _("Unmark Upgrade"));

  actions.install_is_pending = false;
  actions.remove_is_pending = true;
  pending_transaction_update_selection_buttons(widgets, actions);
  CHECK(label(widgets.install_button) == _("Mark for Upgrade"));
  CHECK(label(widgets.remove_button) == _("Unmark Removal"));

  actions.remove_is_pending = false;
  actions.reinstall_is_pending = true;
  pending_transaction_update_selection_buttons(widgets, actions);
  CHECK(label(widgets.reinstall_button) == _("Unmark Reinstall"));

  actions = {};
  actions.can_install = true;
  actions.rows.install_is_downgrade = true;
  pending_transaction_update_selection_buttons(widgets, actions);
  CHECK(gtk_widget_get_sensitive(GTK_WIDGET(widgets.install_button)));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(widgets.remove_button)));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(widgets.reinstall_button)));
  CHECK(label(widgets.install_button) == _("Mark for Downgrade"));
  actions.install_is_pending = true;
  pending_transaction_update_selection_buttons(widgets, actions);
  CHECK(label(widgets.install_button) == _("Unmark Downgrade"));

  pending_transaction_update_selection_buttons(widgets, {});
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(widgets.install_button)));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(widgets.remove_button)));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(widgets.reinstall_button)));
  CHECK(label(widgets.install_button) == _("Mark for Install"));
  CHECK(label(widgets.remove_button) == _("Mark for Removal"));
  CHECK(label(widgets.reinstall_button) == _("Mark for Reinstall"));

  g_object_unref(widgets.install_button);
  g_object_unref(widgets.remove_button);
  g_object_unref(widgets.reinstall_button);
}
