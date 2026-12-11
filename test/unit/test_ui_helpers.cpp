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
#include "ui/details/package_details_state.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"
#include "ui/transaction/pending_transaction_view.hpp"
#include "ui/transaction/transaction_dialogs.hpp"
#include "transaction/transaction_preview.hpp"
#include "ui/window/window_action_availability.hpp"
#include "ui/common/widgets.hpp"

#include <memory>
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
  PackageQueryView view;
  GtkWidget *spinner = nullptr;
  gtk_box_append(GTK_BOX(controls), button);
  gtk_box_append(GTK_BOX(controls), widgets_create_spinner_slot(&spinner));
  view.spinner = GTK_SPINNER(spinner);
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
  widgets_spinner_acquire(view);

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

  widgets_spinner_release(view);
  ui_helpers_set_icon_button(GTK_BUTTON(button), "edit-find-symbolic", "Rechercher");
  CHECK_FALSE(gtk_spinner_get_spinning(GTK_SPINNER(spinner)));
  CHECK_FALSE(gtk_widget_get_child_visible(spinner));
  gtk_widget_measure(row, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &active_natural, nullptr, nullptr);
  CHECK(active_natural == natural);

  g_object_unref(row);
}

// -----------------------------------------------------------------------------
// Overlapping tasks share the spinner until the last task finishes.
// -----------------------------------------------------------------------------
TEST_CASE("Shared spinner stays visible until all tasks finish", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for spinner tests.");
  }

  PackageQueryView view;
  GtkWidget *spinner = nullptr;
  GtkWidget *slot = widgets_create_spinner_slot(&spinner);
  g_object_ref_sink(slot);
  view.spinner = GTK_SPINNER(spinner);

  CHECK(view.spinner_users == 0);
  CHECK_FALSE(gtk_spinner_get_spinning(view.spinner));
  CHECK_FALSE(gtk_widget_get_child_visible(spinner));

  widgets_spinner_acquire(view);
  widgets_spinner_acquire(view);
  CHECK(view.spinner_users == 2);
  CHECK(gtk_spinner_get_spinning(view.spinner));
  CHECK(gtk_widget_get_child_visible(spinner));

  widgets_spinner_release(view);
  CHECK(view.spinner_users == 1);
  CHECK(gtk_spinner_get_spinning(view.spinner));
  CHECK(gtk_widget_get_child_visible(spinner));

  widgets_spinner_release(view);
  widgets_spinner_release(view);
  CHECK(view.spinner_users == 0);
  CHECK_FALSE(gtk_spinner_get_spinning(view.spinner));
  CHECK_FALSE(gtk_widget_get_child_visible(spinner));

  widgets_spinner_acquire(view);
  CHECK(view.spinner_users == 1);
  CHECK(gtk_spinner_get_spinning(view.spinner));
  CHECK(gtk_widget_get_child_visible(spinner));
  widgets_spinner_release(view);

  g_object_unref(slot);
}

// -----------------------------------------------------------------------------
// The information tabs keep their description, metadata, website and copy state together.
// -----------------------------------------------------------------------------
TEST_CASE("Package details view presents package information and messages", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for package details view tests.");
  }

  PackageDetailsView view;
  GtkWidget *panel = package_details_view_create(view);
  g_object_ref_sink(panel);

  auto description_text = [&]() {
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(view.description_buffer, &start, &end);
    char *text = gtk_text_buffer_get_text(view.description_buffer, &start, &end, FALSE);
    std::string result = text;
    g_free(text);
    return result;
  };

  PackageInfoPresentation info;
  info.name = "example";
  info.summary = "An example package";
  info.description = "Package description";
  const std::string website = "https://example.org/?a=1&b=2";
  info.fields = {
    { "License", "A & B" },
    { "URL", website, true },
    { "Source & RPM", "<example>" },
  };

  // Rendering information must not change the separately managed status badge.
  gtk_widget_set_visible(view.details_status_box, TRUE);
  package_details_view_show_info(view, info);
  CHECK(gtk_widget_get_visible(view.description_header));
  CHECK(gtk_widget_get_sensitive(GTK_WIDGET(view.copy_description_button)));
  CHECK(std::string(gtk_label_get_text(view.description_name_label)) == info.name);
  CHECK(std::string(gtk_label_get_text(view.description_summary_label)) == info.summary);
  CHECK(description_text() == info.description);
  CHECK(gtk_widget_get_visible(GTK_WIDGET(view.details_grid)));
  CHECK_FALSE(gtk_widget_get_visible(GTK_WIDGET(view.details_message_label)));
  for (int row = 0; row < 3; ++row) {
    auto *name = GTK_LABEL(gtk_grid_get_child_at(view.details_grid, 0, row));
    auto *value = GTK_LABEL(gtk_grid_get_child_at(view.details_grid, 1, row));
    REQUIRE(name != nullptr);
    REQUIRE(value != nullptr);
    CHECK(std::string(gtk_label_get_text(name)) == info.fields[row].label);
    CHECK(gtk_label_get_use_markup(name));
    CHECK(std::string(gtk_label_get_text(value)) == info.fields[row].value);
    CHECK(gtk_label_get_selectable(value));
    CHECK(gtk_label_get_use_markup(value) == info.fields[row].is_website);
  }
  auto *source_label = GTK_LABEL(gtk_grid_get_child_at(view.details_grid, 0, 2));
  CHECK(std::string(gtk_label_get_label(source_label)) == "<b>Source &amp; RPM</b>");
  auto *website_label = GTK_LABEL(gtk_grid_get_child_at(view.details_grid, 1, 1));
  CHECK(std::string(gtk_label_get_label(website_label)) ==
        "<a href=\"https://example.org/?a=1&amp;b=2\">https://example.org/?a=1&amp;b=2</a>");
  CHECK(gtk_widget_get_visible(view.details_status_box));

  package_details_view_clear_info_header(view);
  CHECK_FALSE(gtk_widget_get_visible(view.description_header));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(view.copy_description_button)));
  CHECK(description_text() == info.description);
  CHECK(gtk_widget_get_visible(GTK_WIDGET(view.details_grid)));
  CHECK(gtk_grid_get_child_at(view.details_grid, 1, 2) != nullptr);

  const std::string non_web_address = "ftp://example.org/package";
  info.fields = { { "URL", non_web_address, true } };
  package_details_view_show_info(view, info);
  auto *non_web_label = GTK_LABEL(gtk_grid_get_child_at(view.details_grid, 1, 0));
  REQUIRE(non_web_label != nullptr);
  CHECK_FALSE(gtk_label_get_use_markup(non_web_label));
  CHECK(std::string(gtk_label_get_text(non_web_label)) == non_web_address);
  CHECK(gtk_grid_get_child_at(view.details_grid, 0, 1) == nullptr);

  package_details_view_show_info_message(view, "Fetching package info...");
  CHECK_FALSE(gtk_widget_get_visible(view.description_header));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(view.copy_description_button)));
  CHECK(description_text() == "Fetching package info...");
  CHECK(std::string(gtk_label_get_text(view.details_message_label)) == "Fetching package info...");
  CHECK(gtk_widget_get_visible(GTK_WIDGET(view.details_message_label)));
  CHECK_FALSE(gtk_widget_get_visible(GTK_WIDGET(view.details_grid)));
  CHECK(gtk_widget_get_first_child(GTK_WIDGET(view.details_grid)) == nullptr);

  PackageInfoPresentation empty_info;
  empty_info.full_text = "No information available.";
  package_details_view_show_info(view, empty_info);
  CHECK_FALSE(gtk_widget_get_visible(view.description_header));
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(view.copy_description_button)));
  CHECK(description_text() == empty_info.full_text);
  CHECK(std::string(gtk_label_get_text(view.details_message_label)) == empty_info.full_text);
  CHECK(gtk_widget_get_visible(GTK_WIDGET(view.details_message_label)));
  CHECK_FALSE(gtk_widget_get_visible(GTK_WIDGET(view.details_grid)));
  CHECK(gtk_widget_get_visible(view.details_status_box));

  g_object_unref(panel);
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

  auto wait_for_filter = [&view]() {
    const gint64 deadline = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (gtk_filter_list_model_get_pending(view.filtered_files_model) > 0 && g_get_monotonic_time() < deadline) {
      if (!g_main_context_iteration(nullptr, FALSE)) {
        g_usleep(1000);
      }
    }
    REQUIRE(gtk_filter_list_model_get_pending(view.filtered_files_model) == 0);
  };

  package_details_view_show_files(view, { "/usr/bin/example", "/usr/share/example" }, "No files.");
  gtk_editable_set_text(GTK_EDITABLE(view.files_search_entry), "bin");
  g_signal_emit_by_name(view.files_search_entry, "search-changed");
  wait_for_filter();
  CHECK(g_list_model_get_n_items(G_LIST_MODEL(view.filtered_files_model)) == 1);
  CHECK(std::string(gtk_label_get_text(view.files_count_label)) ==
        dnfui_i18n_format_two_counts(1, 2, "%zu of %zu file", "%zu of %zu files"));

  package_details_view_show_files_message(view, "Loading files.");
  wait_for_filter();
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
// Dependency messages and selection changes must remove links from the previous package.
// -----------------------------------------------------------------------------
TEST_CASE("Package details view clears dependency links with their text", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for package details view tests.");
  }

  PackageDetailsView view;
  GtkWidget *panel = package_details_view_create(view);
  g_object_ref_sink(panel);

  GtkTextTag *tag = gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(view.deps_buffer), "requirement-link");
  REQUIRE(tag != nullptr);
  auto has_link_at = [&](int offset) {
    GtkTextIter iter;
    gtk_text_buffer_get_iter_at_offset(view.deps_buffer, &iter, offset);
    return gtk_text_iter_has_tag(&iter, tag);
  };

  package_details_view_show_dependencies(view, "Requires: example", { { 10, 17, "example" } });
  REQUIRE(view.requirement_links.size() == 1);
  CHECK(view.requirement_links[0].requirement == "example");
  CHECK_FALSE(has_link_at(9));
  CHECK(has_link_at(10));
  CHECK(has_link_at(16));

  view.pressed_requirement_start = 10;
  package_details_view_show_dependencies(view, "Fetching dependencies...");
  CHECK(view.requirement_links.empty());
  CHECK(view.pressed_requirement_start == -1);
  CHECK_FALSE(has_link_at(10));

  package_details_view_show_dependencies(view, "Requires: other", { { 10, 15, "other" } });
  view.pressed_requirement_start = 10;
  package_details_view_clear_requirement_links(view);
  CHECK(view.requirement_links.empty());
  CHECK(view.pressed_requirement_start == -1);
  CHECK_FALSE(has_link_at(10));

  GtkTextIter start;
  GtkTextIter end;
  gtk_text_buffer_get_bounds(view.deps_buffer, &start, &end);
  char *text = gtk_text_buffer_get_text(view.deps_buffer, &start, &end, FALSE);
  CHECK(std::string(text) == "Requires: other");
  g_free(text);

  g_object_unref(panel);
}

// -----------------------------------------------------------------------------
// Section headings remain formatted when requirement links are cleared.
// -----------------------------------------------------------------------------
TEST_CASE("Package dependency headings preserve selectable text and links", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for package details view tests.");
  }

  PackageDetailsView view;
  GtkWidget *panel = package_details_view_create(view);
  g_object_ref_sink(panel);

  GtkTextTagTable *tags = gtk_text_buffer_get_tag_table(view.deps_buffer);
  GtkTextTag *heading_tag = gtk_text_tag_table_lookup(tags, "dependency-heading");
  GtkTextTag *link_tag = gtk_text_tag_table_lookup(tags, "requirement-link");
  REQUIRE(heading_tag != nullptr);
  REQUIRE(link_tag != nullptr);

  auto has_tag_at = [&](GtkTextTag *tag, int offset) {
    GtkTextIter iter;
    gtk_text_buffer_get_iter_at_offset(view.deps_buffer, &iter, offset);
    return gtk_text_iter_has_tag(&iter, tag);
  };

  const char *text = "Requires:\n  example\n  caf\u00e9\n\nProvides:\n  other\n\n";
  package_details_view_show_dependencies(view, text, { { 12, 19, "example" } }, { 0, 28 });
  CHECK(has_tag_at(heading_tag, 0));
  CHECK(has_tag_at(heading_tag, 8));
  CHECK_FALSE(has_tag_at(heading_tag, 12));
  CHECK(has_tag_at(link_tag, 12));
  CHECK(has_tag_at(link_tag, 18));
  CHECK_FALSE(has_tag_at(link_tag, 19));
  CHECK(has_tag_at(heading_tag, 28));
  CHECK(has_tag_at(heading_tag, 36));
  CHECK_FALSE(has_tag_at(heading_tag, 40));

  GtkTextIter start;
  GtkTextIter end;
  gtk_text_buffer_get_bounds(view.deps_buffer, &start, &end);
  char *displayed_text = gtk_text_buffer_get_text(view.deps_buffer, &start, &end, FALSE);
  CHECK(std::string(displayed_text) == text);
  g_free(displayed_text);

  package_details_view_clear_requirement_links(view);
  CHECK_FALSE(has_tag_at(link_tag, 12));
  CHECK(has_tag_at(heading_tag, 0));
  CHECK(has_tag_at(heading_tag, 28));

  package_details_view_show_dependencies(view, "Fetching dependencies...");
  CHECK_FALSE(has_tag_at(heading_tag, 0));
  CHECK_FALSE(has_tag_at(link_tag, 12));

  g_object_unref(panel);
}

// -----------------------------------------------------------------------------
// Selection clearing and panel reset have deliberately different presentation effects.
// -----------------------------------------------------------------------------
TEST_CASE("Details request reset preserves or replaces content as requested", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for package details view tests.");
  }

  PackageDetailsView view;
  PackageDetailsRequestState requests;
  GtkWidget *panel = package_details_view_create(view);
  g_object_ref_sink(panel);

  auto buffer_text = [](GtkTextBuffer *buffer) {
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    char *text = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
    std::string result = text;
    g_free(text);
    return result;
  };

  auto load_details = [&]() {
    requests.details_query_nevra = "example-1-1.noarch";
    requests.changelog_query_nevra = "example-2-1.noarch";
    requests.files_loaded_nevra = requests.details_query_nevra;
    requests.deps_loaded_nevra = requests.details_query_nevra;
    requests.changelog_loaded_nevra = requests.changelog_query_nevra;
    PackageInfoPresentation info;
    info.name = "example";
    info.fields = { { "Package ID", "Metadata" } };
    info.description = "Description";
    package_details_view_show_info(view, info);
    package_details_view_show_files(view, { "/usr/bin/example" }, "No files.");
    package_details_view_show_dependencies(view, "Requires: other", { { 10, 15, "other" } });
    gtk_text_buffer_set_text(view.changelog_buffer, "Changelog", -1);
    package_details_view_set_status_text(view, "Installed");
  };

  auto check_ids_cleared = [&]() {
    CHECK(requests.details_query_nevra.empty());
    CHECK(requests.changelog_query_nevra.empty());
    CHECK(requests.files_loaded_nevra.empty());
    CHECK(requests.deps_loaded_nevra.empty());
    CHECK(requests.changelog_loaded_nevra.empty());
    CHECK_FALSE(gtk_widget_get_visible(view.description_header));
    CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(view.copy_description_button)));
    CHECK_FALSE(gtk_widget_get_visible(view.details_status_box));
    CHECK(view.requirement_links.empty());
  };

  load_details();
  package_details_clear_selected_package_state(requests, view);
  check_ids_cleared();
  CHECK(buffer_text(view.description_buffer) == "Description");
  CHECK(gtk_widget_get_visible(GTK_WIDGET(view.details_grid)));
  auto *metadata = GTK_LABEL(gtk_grid_get_child_at(view.details_grid, 1, 0));
  REQUIRE(metadata != nullptr);
  CHECK(std::string(gtk_label_get_text(metadata)) == "Metadata");
  CHECK(buffer_text(view.deps_buffer) == "Requires: other");
  CHECK(buffer_text(view.changelog_buffer) == "Changelog");
  CHECK(std::string(gtk_string_list_get_string(view.files_model, 0)) == "/usr/bin/example");
  CHECK(view.files_total_count == 1);

  load_details();
  package_details_reset_details_view(requests, view);
  check_ids_cleared();
  CHECK(buffer_text(view.description_buffer) == _("Select a package for details."));
  CHECK(std::string(gtk_label_get_text(view.details_message_label)) == _("Select a package for details."));
  CHECK(gtk_widget_get_visible(GTK_WIDGET(view.details_message_label)));
  CHECK_FALSE(gtk_widget_get_visible(GTK_WIDGET(view.details_grid)));
  CHECK(gtk_widget_get_first_child(GTK_WIDGET(view.details_grid)) == nullptr);
  CHECK(buffer_text(view.deps_buffer) == _("Select a package to view dependencies."));
  CHECK(buffer_text(view.changelog_buffer) == _("Select a package to view its changelog."));
  CHECK(std::string(gtk_string_list_get_string(view.files_model, 0)) ==
        _("Select an installed package to view its file list."));
  CHECK_FALSE(view.files_total_count.has_value());
  CHECK_FALSE(gtk_widget_get_sensitive(GTK_WIDGET(view.files_search_entry)));

  g_object_unref(panel);
}

// -----------------------------------------------------------------------------
// Selected package actions determine the mark labels.
// -----------------------------------------------------------------------------
TEST_CASE("Resolved package actions update the transaction button labels", "[gtk]")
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
  pending_transaction_update_selection_labels(widgets, actions);
  CHECK(label(widgets.install_button) == _("Mark for Upgrade"));

  actions.install_is_pending = true;
  pending_transaction_update_selection_labels(widgets, actions);
  CHECK(label(widgets.install_button) == _("Unmark Upgrade"));

  actions.install_is_pending = false;
  actions.remove_is_pending = true;
  pending_transaction_update_selection_labels(widgets, actions);
  CHECK(label(widgets.install_button) == _("Mark for Upgrade"));
  CHECK(label(widgets.remove_button) == _("Unmark Removal"));

  actions.remove_is_pending = false;
  actions.reinstall_is_pending = true;
  pending_transaction_update_selection_labels(widgets, actions);
  CHECK(label(widgets.reinstall_button) == _("Unmark Reinstall"));

  actions.install_is_pending = true;
  actions.remove_is_pending = true;
  pending_transaction_update_selection_labels(widgets, actions);
  CHECK(label(widgets.install_button) == _("Unmark Upgrade"));
  CHECK(label(widgets.remove_button) == _("Mark for Removal"));
  CHECK(label(widgets.reinstall_button) == _("Mark for Reinstall"));

  actions.install_is_pending = false;
  pending_transaction_update_selection_labels(widgets, actions);
  CHECK(label(widgets.install_button) == _("Mark for Upgrade"));
  CHECK(label(widgets.remove_button) == _("Mark for Removal"));
  CHECK(label(widgets.reinstall_button) == _("Unmark Reinstall"));

  actions = {};
  actions.can_install = true;
  actions.rows.install_is_downgrade = true;
  pending_transaction_update_selection_labels(widgets, actions);
  CHECK(label(widgets.install_button) == _("Mark for Downgrade"));
  actions.install_is_pending = true;
  pending_transaction_update_selection_labels(widgets, actions);
  CHECK(label(widgets.install_button) == _("Unmark Downgrade"));

  pending_transaction_update_selection_labels(widgets, {});
  CHECK(label(widgets.install_button) == _("Mark for Install"));
  CHECK(label(widgets.remove_button) == _("Mark for Removal"));
  CHECK(label(widgets.reinstall_button) == _("Mark for Reinstall"));

  g_object_unref(widgets.install_button);
  g_object_unref(widgets.remove_button);
  g_object_unref(widgets.reinstall_button);
}

// -----------------------------------------------------------------------------
// An operation completing must not enable controls still blocked by another.
// -----------------------------------------------------------------------------
TEST_CASE("Window action availability combines operation and selection state", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for action availability tests.");
  }

  auto state = std::make_shared<MainWindowUiState>();
  MainWindowUiState &widgets = *state;
  GtkWindow *window = GTK_WINDOW(gtk_window_new());
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_window_set_child(window, box);
  auto add = [box](GtkWidget *child) {
    gtk_box_append(GTK_BOX(box), child);
    return child;
  };

  auto &query = widgets.query;
  add(package_query_view_create_search_row(query));
  query.history_list = GTK_LIST_BOX(add(gtk_list_box_new()));
  query.list_button = GTK_BUTTON(add(gtk_button_new()));
  query.list_packages_button = GTK_BUTTON(add(gtk_button_new()));
  query.list_upgradeable_button = GTK_BUTTON(add(gtk_button_new()));
  query.list_pending_button = GTK_BUTTON(add(gtk_button_new()));
  query.refresh_button = GTK_BUTTON(add(gtk_button_new()));
  widgets.table.list_scroller = GTK_SCROLLED_WINDOW(add(gtk_scrolled_window_new()));

  auto &buttons = widgets.transaction_widgets;
  buttons.install_button = GTK_BUTTON(add(gtk_button_new()));
  buttons.remove_button = GTK_BUTTON(add(gtk_button_new()));
  buttons.reinstall_button = GTK_BUTTON(add(gtk_button_new()));
  buttons.upgrade_all_button = GTK_BUTTON(add(gtk_button_new()));
  buttons.mark_listed_upgrades_button = GTK_BUTTON(add(gtk_button_new()));
  buttons.apply_button = GTK_BUTTON(add(gtk_button_new()));
  buttons.clear_pending_button = GTK_BUTTON(add(gtk_button_new()));

  auto &transaction = widgets.transaction_state;
  transaction.selection_can_install = true;
  transaction.selection_can_remove = true;
  transaction.actions.push_back({ PendingAction::INSTALL, "example-1-1.noarch", "example-1-1.noarch" });

  auto update = [&widgets](bool repository_busy = false, bool repository_stopping = false) {
    window_apply_action_availability(&widgets, repository_busy, repository_stopping);
  };
  auto sensitive = [](auto *widget) { return gtk_widget_get_sensitive(GTK_WIDGET(widget)); };

  update();
  CHECK(sensitive(query.entry));
  CHECK(sensitive(query.refresh_button));
  CHECK(sensitive(query.options_button));
  CHECK(sensitive(query.list_pending_button));
  CHECK(sensitive(buttons.install_button));
  CHECK(sensitive(buttons.remove_button));
  CHECK_FALSE(sensitive(buttons.reinstall_button));
  CHECK(sensitive(buttons.apply_button));
  CHECK(sensitive(buttons.clear_pending_button));
  gtk_check_button_set_active(query.provides_mode, TRUE);
  update();
  CHECK(sensitive(query.options_button));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(query.packages_mode)));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(query.provides_mode)));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(query.files_mode)));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(query.desc_checkbox)));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(query.exact_checkbox)));

  auto &request = widgets.query_state.active_request;
  CHECK(window_package_list_stop_button(&widgets, PackageListRequestKind::NONE) == nullptr);
  request.cancellable = g_cancellable_new();
  request.kind = PackageListRequestKind::LIST_UNNEEDED;
  update();
  CHECK(sensitive(query.list_button));
  CHECK_FALSE(sensitive(query.search_button));

  request.kind = PackageListRequestKind::LIST_PENDING;
  update();
  CHECK(sensitive(query.list_pending_button));
  CHECK_FALSE(sensitive(query.search_button));
  CHECK_FALSE(sensitive(query.list_button));
  CHECK_FALSE(sensitive(buttons.install_button));
  CHECK_FALSE(sensitive(buttons.apply_button));
  CHECK_FALSE(sensitive(buttons.clear_pending_button));

  request.kind = PackageListRequestKind::LIST_UPGRADEABLE;
  update();
  CHECK_FALSE(sensitive(query.entry));
  CHECK_FALSE(sensitive(query.options_button));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(query.packages_mode)));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(query.provides_mode)));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(query.files_mode)));
  CHECK_FALSE(sensitive(query.search_button));
  CHECK_FALSE(sensitive(query.list_button));
  CHECK_FALSE(sensitive(query.list_packages_button));
  CHECK(sensitive(query.list_upgradeable_button));
  CHECK_FALSE(sensitive(query.refresh_button));
  CHECK_FALSE(sensitive(buttons.mark_listed_upgrades_button));

  transaction.preview_request_in_progress = true;
  update();
  CHECK_FALSE(sensitive(buttons.apply_button));
  CHECK_FALSE(sensitive(buttons.clear_pending_button));
  CHECK_FALSE(sensitive(buttons.install_button));
  CHECK_FALSE(sensitive(query.list_pending_button));
  CHECK(sensitive(query.list_upgradeable_button));
  transaction.selection_can_remove = false;
  update();
  CHECK_FALSE(sensitive(buttons.remove_button));
  transaction.preview_request_in_progress = false;
  update();
  CHECK(sensitive(buttons.install_button));
  CHECK_FALSE(sensitive(buttons.remove_button));
  CHECK(sensitive(buttons.apply_button));
  CHECK_FALSE(sensitive(buttons.mark_listed_upgrades_button));

  transaction.preview_request_in_progress = true;
  g_object_unref(request.cancellable);
  request = {};
  update();
  CHECK(sensitive(query.entry));
  CHECK_FALSE(sensitive(buttons.apply_button));
  CHECK_FALSE(sensitive(buttons.mark_listed_upgrades_button));
  transaction.preview_request_in_progress = false;

  update(true);
  CHECK_FALSE(sensitive(query.entry));
  CHECK_FALSE(sensitive(widgets.table.list_scroller));
  CHECK_FALSE(sensitive(buttons.install_button));
  CHECK_FALSE(sensitive(buttons.apply_button));
  CHECK(sensitive(query.refresh_button));
  update(true, true);
  CHECK_FALSE(sensitive(query.refresh_button));
  update();
  CHECK(sensitive(query.refresh_button));
  CHECK(sensitive(buttons.install_button));

  transaction.apply_in_progress = true;
  update();
  CHECK_FALSE(sensitive(window));
  CHECK_FALSE(sensitive(buttons.apply_button));
  transaction.apply_in_progress = false;
  transaction.failed_apply_refresh_state = FailedApplyRefreshState::RELOADING;
  request.cancellable = g_cancellable_new();
  request.kind = PackageListRequestKind::SEARCH;
  update();
  CHECK(sensitive(window));
  CHECK_FALSE(sensitive(query.search_button));
  CHECK_FALSE(sensitive(buttons.apply_button));
  CHECK_FALSE(sensitive(widgets.table.list_scroller));
  g_object_unref(request.cancellable);
  request = {};
  transaction.failed_apply_refresh_state = FailedApplyRefreshState::IDLE;
  update(true);
  CHECK_FALSE(sensitive(query.entry));
  CHECK_FALSE(sensitive(buttons.apply_button));
  update();
  CHECK(sensitive(query.entry));
  CHECK(sensitive(widgets.table.list_scroller));
  CHECK(sensitive(buttons.mark_listed_upgrades_button));
  CHECK(sensitive(buttons.install_button));
  CHECK_FALSE(sensitive(buttons.reinstall_button));

  transaction.actions.clear();
  transaction.selection_can_install = false;
  transaction.selection_can_remove = false;
  update();
  CHECK_FALSE(sensitive(buttons.install_button));
  CHECK_FALSE(sensitive(buttons.remove_button));
  CHECK_FALSE(sensitive(buttons.apply_button));
  CHECK_FALSE(sensitive(buttons.clear_pending_button));

  // An automatic package reload can start and finish during repository Apply.
  window_set_repository_apply_in_progress(&widgets, true);
  CHECK_FALSE(sensitive(window));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(query.entry)));

  request.cancellable = g_cancellable_new();
  request.kind = PackageListRequestKind::LIST_PACKAGES;
  update();
  CHECK_FALSE(sensitive(window));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(query.list_packages_button)));

  g_object_unref(request.cancellable);
  request = {};
  update();
  CHECK_FALSE(sensitive(window));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(query.entry)));

  window_set_repository_apply_in_progress(&widgets, false);
  CHECK(sensitive(window));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(query.entry)));

  // Completing repository Apply must not unlock an active package Apply.
  window_set_repository_apply_in_progress(&widgets, true);
  transaction.apply_in_progress = true;
  update();
  window_set_repository_apply_in_progress(&widgets, false);
  CHECK_FALSE(sensitive(window));
  transaction.apply_in_progress = false;
  update();
  CHECK(sensitive(window));

  // A query started during preview can finish while confirmation is open.
  transaction.preview_request_in_progress = true;
  request.cancellable = g_cancellable_new();
  request.kind = PackageListRequestKind::SEARCH;
  update();
  transaction.preview_request_in_progress = false;
  update();
  transaction_dialogs_show_summary_dialog(&widgets, TransactionPreview {}, nullptr, nullptr);
  CHECK(transaction.confirmation_dialog_open);
  CHECK_FALSE(sensitive(window));

  g_object_unref(request.cancellable);
  request = {};
  update();
  CHECK_FALSE(sensitive(window));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(query.entry)));

  GtkWindow *dialog = nullptr;
  GListModel *windows = gtk_window_get_toplevels();
  for (guint index = 0; index < g_list_model_get_n_items(windows); ++index) {
    GtkWindow *candidate = GTK_WINDOW(g_list_model_get_item(windows, index));
    if (gtk_window_get_transient_for(candidate) == window) {
      dialog = candidate;
      break;
    }
    g_object_unref(candidate);
  }
  REQUIRE(dialog != nullptr);
  gtk_window_destroy(dialog);
  g_object_run_dispose(G_OBJECT(dialog));
  g_object_unref(dialog);
  CHECK_FALSE(transaction.confirmation_dialog_open);
  CHECK(sensitive(window));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(query.entry)));

  gtk_window_destroy(window);
}

// -----------------------------------------------------------------------------
// Status changes update both the background class and the trailing icon.
// -----------------------------------------------------------------------------
TEST_CASE("Status bar displays the current message severity", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for status bar tests.");
  }

  GtkLabel *label = nullptr;
  GtkWidget *bar = ui_helpers_create_status_bar(&label);
  g_object_ref_sink(bar);

  REQUIRE(GTK_IS_LABEL(label));
  CHECK(gtk_widget_get_parent(GTK_WIDGET(label)) == bar);
  GtkWidget *icon = gtk_widget_get_last_child(bar);
  REQUIRE(GTK_IS_IMAGE(icon));
  CHECK(gtk_widget_get_next_sibling(GTK_WIDGET(label)) == icon);
  CHECK(gtk_widget_has_css_class(bar, "status-bar"));

  const char *classes[] = { "status-working", "status-warning", "status-error", "status-success", "status-neutral" };
  struct StatusCase {
    const char *color;
    const char *css_class;
    const char *icon_name;
  };
  const StatusCase cases[] = {
    { "blue", "status-working", "dialog-information-symbolic" },
    { "yellow", "status-warning", "dialog-warning-symbolic" },
    { "red", "status-error", "dialog-error-symbolic" },
    { "green", "status-success", "object-select-symbolic" },
    { "gray", "status-neutral", nullptr },
  };

  for (const auto &status : cases) {
    ui_helpers_set_status(label, "Example status", status.color);
    CHECK(std::string(gtk_label_get_text(label)) == "Example status");
    for (const char *css_class : classes) {
      CHECK(gtk_widget_has_css_class(bar, css_class) == (std::string(css_class) == status.css_class));
    }
    CHECK(gtk_widget_get_visible(icon) == (status.icon_name != nullptr));
    if (status.icon_name) {
      REQUIRE(gtk_image_get_icon_name(GTK_IMAGE(icon)) != nullptr);
      CHECK(std::string(gtk_image_get_icon_name(GTK_IMAGE(icon))) == status.icon_name);
    }
  }

  g_object_unref(bar);
}
