// SPDX-License-Identifier: MIT
#include <catch2/catch_test_macros.hpp>

#include "test_gtk_utils.hpp"
#include "test_utils.hpp"
#include "test_package_table_utils.hpp"
#include "ui/package_table/package_table_view_internal.hpp"
#include "i18n.hpp"

#include <string>
#include <vector>

// -----------------------------------------------------------------------------
// The table reports selection and activation without starting application work.
// -----------------------------------------------------------------------------
TEST_CASE("Package table reports row interactions through callbacks", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for package table tests.");
  }

  TemporaryTestDirectory config_dir;
  ScopedEnvVar isolated_config("DNFUI_TEST_CONFIG_DIR", config_dir.path.c_str());
  reset_backend_globals();
  PackageTableTestState state;
  PackageTableView table(state.displayed_query, state.pending_actions);
  std::string selected_nevra;
  GtkWindow *window = GTK_WINDOW(gtk_window_new());
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_window_set_child(window, box);
  table.list_scroller = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
  table.quick_filter_bar = GTK_SEARCH_BAR(gtk_search_bar_new());
  table.quick_filter_entry = GTK_SEARCH_ENTRY(gtk_search_entry_new());
  table.count_label = GTK_LABEL(gtk_label_new(nullptr));
  gtk_search_bar_set_child(table.quick_filter_bar, GTK_WIDGET(table.quick_filter_entry));
  gtk_box_append(GTK_BOX(box), GTK_WIDGET(table.quick_filter_bar));
  gtk_box_append(GTK_BOX(box), GTK_WIDGET(table.list_scroller));
  gtk_box_append(GTK_BOX(box), GTK_WIDGET(table.count_label));

  std::string activated_nevra;
  table.callbacks.selection_changed = [&selected_nevra](const PackageTableRow *row) {
    selected_nevra = row ? row->row.nevra : "";
  };
  table.callbacks.row_activated = [&](const PackageTableRow &row) {
    CHECK(selected_nevra == row.row.nevra);
    activated_nevra = row.row.nevra;
  };

  PackageRow first;
  first.name = "example-first";
  first.nevra = "example-first-1-1.noarch";
  first.version = "1";
  first.release = "1";
  first.arch = "noarch";
  PackageRow second = first;
  second.name = "example-second";
  second.nevra = "example-second-1-1.noarch";
  const std::vector<PackageRow> rows { first, second };

  package_table_fill_package_view(&table, rows, selected_nevra);
  CHECK(selected_nevra.empty());
  auto *view = GTK_COLUMN_VIEW(gtk_scrolled_window_get_child(table.list_scroller));
  auto *selection = GTK_SINGLE_SELECTION(gtk_column_view_get_model(view));
  gtk_single_selection_set_selected(selection, 0);
  PackageTableRow selected;
  REQUIRE(package_table_get_selected_package(&table, selected));
  CHECK(selected_nevra == selected.row.nevra);

  // The pending list belongs to the caller. Refresh reads its current contents.
  auto selected_status = [selection]() {
    const PackageItem *item = package_item_from_object(G_OBJECT(gtk_single_selection_get_selected_item(selection)));
    REQUIRE(item != nullptr);
    return std::string(item->status_text);
  };
  CHECK(selected_status() == _("Available"));
  state.pending_actions = { { PendingAction::INSTALL, selected.row.nevra, selected.row.nevra } };
  package_table_refresh_statuses(&table);
  CHECK(selected_status() == _("Pending Install"));
  state.pending_actions.clear();
  package_table_refresh_statuses(&table);
  CHECK(selected_status() == _("Available"));

  g_signal_emit_by_name(view, "activate", 1u);
  REQUIRE(package_table_get_selected_package(&table, selected));
  CHECK(activated_nevra == selected.row.nevra);
  CHECK(selected_nevra == activated_nevra);

  package_table_fill_package_view(&table, rows, selected_nevra);
  REQUIRE(package_table_get_selected_package(&table, selected));
  CHECK(selected.row.nevra == activated_nevra);
  CHECK(selected_nevra == activated_nevra);

  view = GTK_COLUMN_VIEW(gtk_scrolled_window_get_child(table.list_scroller));
  selection = GTK_SINGLE_SELECTION(gtk_column_view_get_model(view));
  gtk_single_selection_set_selected(selection, GTK_INVALID_LIST_POSITION);
  CHECK(selected_nevra.empty());
  CHECK_FALSE(package_table_get_selected_package(&table, selected));
  package_table_fill_package_view(&table, rows, first.nevra);
  CHECK(selected_nevra == first.nevra);

  package_table_fill_package_view(&table, std::vector<PackageRow> { second }, first.nevra);
  CHECK(selected_nevra.empty());
  CHECK_FALSE(package_table_get_selected_package(&table, selected));
  package_table_fill_package_view(&table, rows, first.nevra);
  CHECK(selected_nevra == first.nevra);

  package_table_fill_package_view(&table, std::vector<PackageRow> {}, selected_nevra);
  CHECK(selected_nevra.empty());
  CHECK_FALSE(package_table_get_selected_package(&table, selected));

  gtk_window_destroy(window);
}

// -----------------------------------------------------------------------------
// Unmarking removes exact rows without replacing the table or losing its filter.
// -----------------------------------------------------------------------------
TEST_CASE("Pending table removes unmarked rows from the underlying model", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for package table tests.");
  }

  TemporaryTestDirectory config_dir;
  ScopedEnvVar isolated_config("DNFUI_TEST_CONFIG_DIR", config_dir.path.c_str());
  reset_backend_globals();
  PackageTableTestState state;
  state.displayed_query.kind = DisplayedPackageQueryKind::LIST_PENDING;
  PackageTableView table(state.displayed_query, state.pending_actions);
  GtkWindow *window = GTK_WINDOW(gtk_window_new());
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_window_set_child(window, box);
  table.list_scroller = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
  table.quick_filter_bar = GTK_SEARCH_BAR(gtk_search_bar_new());
  table.quick_filter_entry = GTK_SEARCH_ENTRY(gtk_search_entry_new());
  table.count_label = GTK_LABEL(gtk_label_new(nullptr));
  gtk_search_bar_set_child(table.quick_filter_bar, GTK_WIDGET(table.quick_filter_entry));
  gtk_box_append(GTK_BOX(box), GTK_WIDGET(table.quick_filter_bar));
  gtk_box_append(GTK_BOX(box), GTK_WIDGET(table.list_scroller));
  gtk_box_append(GTK_BOX(box), GTK_WIDGET(table.count_label));

  PackageRow first;
  first.name = "example-first";
  first.nevra = "example-first-1-1.noarch";
  first.version = "1";
  first.release = "1";
  first.arch = "noarch";
  PackageRow second = first;
  second.name = "example-second";
  second.nevra = "example-second-1-1.noarch";
  state.pending_actions = {
    { PendingAction::INSTALL, first.nevra, first.nevra },
    { PendingAction::REINSTALL, second.nevra, second.nevra },
  };
  package_table_fill_package_view(&table, std::vector<PackageRow> { first, second }, {});
  GtkWidget *view = gtk_scrolled_window_get_child(table.list_scroller);
  gtk_search_bar_set_search_mode(table.quick_filter_bar, TRUE);
  gtk_editable_set_text(GTK_EDITABLE(table.quick_filter_entry), "example-first");
  package_table_on_quick_filter_changed(GTK_EDITABLE(table.quick_filter_entry), &table);
  while (package_table_quick_filter_is_pending(&table)) {
    g_main_context_iteration(nullptr, TRUE);
  }
  REQUIRE(package_table_get_displayed_packages(&table).size() == 1);

  // Select the remaining row after incremental filtering has finished.
  auto *selection = GTK_SINGLE_SELECTION(gtk_column_view_get_model(GTK_COLUMN_VIEW(view)));
  gtk_single_selection_set_selected(selection, 0);
  PackageTableRow selected;
  REQUIRE(package_table_get_selected_package(&table, selected));
  REQUIRE(selected.row.nevra == first.nevra);

  // A filtered-out mark must also disappear from the underlying store.
  state.pending_actions.pop_back();
  package_table_remove_unmarked_rows(&table);
  CHECK(gtk_scrolled_window_get_child(table.list_scroller) == view);
  CHECK(std::string(gtk_editable_get_text(GTK_EDITABLE(table.quick_filter_entry))) == "example-first");
  REQUIRE(package_table_get_selected_package(&table, selected));
  CHECK(selected.row.nevra == first.nevra);

  gtk_editable_set_text(GTK_EDITABLE(table.quick_filter_entry), "");
  package_table_on_quick_filter_changed(GTK_EDITABLE(table.quick_filter_entry), &table);
  REQUIRE(package_table_get_displayed_packages(&table).size() == 1);
  state.pending_actions.clear();
  package_table_remove_unmarked_rows(&table);
  CHECK(package_table_get_displayed_packages(&table).empty());
  CHECK_FALSE(package_table_get_selected_package(&table, selected));
  gtk_window_destroy(window);
}
