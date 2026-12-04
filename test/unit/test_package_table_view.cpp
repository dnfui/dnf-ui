#include <catch2/catch_test_macros.hpp>

#include "test_gtk_utils.hpp"
#include "test_utils.hpp"
#include "ui/common/widgets.hpp"
#include "ui/package_table/package_table_view.hpp"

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
  MainWindowUiState widgets;
  GtkWindow *window = GTK_WINDOW(gtk_window_new());
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_window_set_child(window, box);
  auto &results = widgets.results;
  results.list_scroller = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
  results.quick_filter_bar = GTK_SEARCH_BAR(gtk_search_bar_new());
  results.quick_filter_entry = GTK_SEARCH_ENTRY(gtk_search_entry_new());
  results.count_label = GTK_LABEL(gtk_label_new(nullptr));
  gtk_search_bar_set_child(results.quick_filter_bar, GTK_WIDGET(results.quick_filter_entry));
  gtk_box_append(GTK_BOX(box), GTK_WIDGET(results.quick_filter_bar));
  gtk_box_append(GTK_BOX(box), GTK_WIDGET(results.list_scroller));
  gtk_box_append(GTK_BOX(box), GTK_WIDGET(results.count_label));

  std::string activated_nevra;
  results.table_callbacks.selection_changed = [&results](const PackageTableRow *row) {
    results.selected_nevra = row ? row->row.nevra : "";
  };
  results.table_callbacks.row_activated = [&](const PackageTableRow &row) {
    CHECK(results.selected_nevra == row.row.nevra);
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

  package_table_fill_package_view(&widgets, rows);
  CHECK(results.selected_nevra.empty());
  auto *view = GTK_COLUMN_VIEW(gtk_scrolled_window_get_child(results.list_scroller));
  auto *selection = GTK_SINGLE_SELECTION(gtk_column_view_get_model(view));
  gtk_single_selection_set_selected(selection, 0);
  PackageTableRow selected;
  REQUIRE(package_table_get_selected_package(&widgets, selected));
  CHECK(results.selected_nevra == selected.row.nevra);

  g_signal_emit_by_name(view, "activate", 1u);
  REQUIRE(package_table_get_selected_package(&widgets, selected));
  CHECK(activated_nevra == selected.row.nevra);
  CHECK(results.selected_nevra == activated_nevra);

  package_table_fill_package_view(&widgets, rows);
  REQUIRE(package_table_get_selected_package(&widgets, selected));
  CHECK(selected.row.nevra == activated_nevra);
  CHECK(results.selected_nevra == activated_nevra);

  view = GTK_COLUMN_VIEW(gtk_scrolled_window_get_child(results.list_scroller));
  selection = GTK_SINGLE_SELECTION(gtk_column_view_get_model(view));
  gtk_single_selection_set_selected(selection, GTK_INVALID_LIST_POSITION);
  CHECK(results.selected_nevra.empty());
  CHECK_FALSE(package_table_get_selected_package(&widgets, selected));
  gtk_single_selection_set_selected(selection, 0);
  REQUIRE_FALSE(results.selected_nevra.empty());

  package_table_fill_package_view(&widgets, std::vector<PackageRow> {});
  CHECK(results.selected_nevra.empty());
  CHECK_FALSE(package_table_get_selected_package(&widgets, selected));

  gtk_window_destroy(window);
}
