// SPDX-License-Identifier: MIT
#include <catch2/catch_test_macros.hpp>

#include "test_gtk_utils.hpp"
#include "i18n.hpp"
#include "ui/package_query/package_query_view.hpp"

// -----------------------------------------------------------------------------
// Verify the real search controls supply the options for each search mode.
// -----------------------------------------------------------------------------
TEST_CASE("Package query view handles search modes and clearing text", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for package query view tests.");
  }

  PackageQueryView view;
  GtkWidget *row = package_query_view_create_search_row(view);
  g_object_ref_sink(row);

  GtkWidget *popover = GTK_WIDGET(gtk_menu_button_get_popover(view.options_button));
  REQUIRE(gtk_widget_is_ancestor(GTK_WIDGET(view.packages_mode), popover));
  REQUIRE(gtk_widget_is_ancestor(GTK_WIDGET(view.provides_mode), popover));
  REQUIRE(gtk_widget_is_ancestor(GTK_WIDGET(view.files_mode), popover));
  CHECK(gtk_popover_get_autohide(GTK_POPOVER(popover)));
  CHECK(gtk_check_button_get_active(view.packages_mode));
  CHECK_FALSE(gtk_check_button_get_active(view.provides_mode));
  CHECK_FALSE(gtk_check_button_get_active(view.files_mode));
  CHECK(std::string(gtk_menu_button_get_label(view.options_button)) == _("Options"));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(view.desc_checkbox)));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(view.exact_checkbox)));

  auto options = package_query_view_search_options(view);
  CHECK(options.mode == DnfBackendSearchMode::PACKAGES);
  CHECK(options.latest_only);
  CHECK_FALSE(options.search_in_description);
  CHECK_FALSE(options.exact_match);
  CHECK(std::string(gtk_entry_get_placeholder_text(view.entry)) == _("Search packages..."));

  gtk_check_button_set_active(view.desc_checkbox, TRUE);
  gtk_check_button_set_active(view.exact_checkbox, TRUE);
  gtk_check_button_set_active(view.latest_checkbox, FALSE);
  options = package_query_view_search_options(view);
  CHECK(options.search_in_description);
  CHECK(options.exact_match);
  CHECK_FALSE(options.latest_only);

  gtk_editable_set_text(GTK_EDITABLE(view.entry), "example");
  gtk_check_button_set_active(view.provides_mode, TRUE);
  CHECK_FALSE(gtk_check_button_get_active(view.packages_mode));
  CHECK(gtk_check_button_get_active(view.provides_mode));
  CHECK_FALSE(gtk_check_button_get_active(view.files_mode));
  CHECK(std::string(gtk_menu_button_get_label(view.options_button)) == _("Provides"));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(view.desc_checkbox)));
  CHECK_FALSE(gtk_widget_is_sensitive(GTK_WIDGET(view.exact_checkbox)));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(view.packages_mode)));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(view.provides_mode)));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(view.files_mode)));
  options = package_query_view_search_options(view);
  CHECK(options.mode == DnfBackendSearchMode::PROVIDES);
  CHECK_FALSE(options.search_in_description);
  CHECK_FALSE(options.exact_match);
  CHECK_FALSE(options.latest_only);
  CHECK(std::string(gtk_entry_get_placeholder_text(view.entry)) == _("Capability..."));

  gtk_check_button_set_active(view.files_mode, TRUE);
  CHECK_FALSE(gtk_check_button_get_active(view.packages_mode));
  CHECK_FALSE(gtk_check_button_get_active(view.provides_mode));
  CHECK(gtk_check_button_get_active(view.files_mode));
  CHECK(std::string(gtk_menu_button_get_label(view.options_button)) == _("Files"));
  options = package_query_view_search_options(view);
  CHECK(options.mode == DnfBackendSearchMode::FILES);
  CHECK_FALSE(options.search_in_description);
  CHECK_FALSE(options.exact_match);
  CHECK(std::string(gtk_entry_get_placeholder_text(view.entry)) == _("File path or filename..."));

  gtk_check_button_set_active(view.packages_mode, TRUE);
  CHECK(gtk_check_button_get_active(view.packages_mode));
  CHECK_FALSE(gtk_check_button_get_active(view.provides_mode));
  CHECK_FALSE(gtk_check_button_get_active(view.files_mode));
  CHECK(std::string(gtk_menu_button_get_label(view.options_button)) == _("Options"));
  gtk_editable_set_text(GTK_EDITABLE(view.entry), "");
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(view.desc_checkbox)));
  CHECK(gtk_widget_is_sensitive(GTK_WIDGET(view.exact_checkbox)));
  options = package_query_view_search_options(view);
  CHECK(options.search_in_description);
  CHECK(options.exact_match);
  CHECK(std::string(gtk_entry_get_placeholder_text(view.entry)) == _("Search packages..."));

  CHECK(gtk_entry_get_icon_name(view.entry, GTK_ENTRY_ICON_SECONDARY) == nullptr);
  gtk_editable_set_text(GTK_EDITABLE(view.entry), "example");
  const char *icon = gtk_entry_get_icon_name(view.entry, GTK_ENTRY_ICON_SECONDARY);
  REQUIRE(icon != nullptr);
  CHECK(std::string(icon) == "edit-clear-symbolic");
  g_signal_emit_by_name(view.entry, "icon-press", GTK_ENTRY_ICON_SECONDARY);
  CHECK(std::string(gtk_editable_get_text(GTK_EDITABLE(view.entry))).empty());
  CHECK(gtk_entry_get_icon_name(view.entry, GTK_ENTRY_ICON_SECONDARY) == nullptr);

  g_object_unref(row);
}

// -----------------------------------------------------------------------------
// Verify history deduplication, headings, and clearing through the view.
// -----------------------------------------------------------------------------
TEST_CASE("Package query view owns search history", "[gtk]")
{
  if (!test_gtk_display_available()) {
    SKIP("A GTK display is required for package query view tests.");
  }

  PackageQueryView view;
  GtkWidget *sidebar = package_query_view_create_history(view);
  g_object_ref_sink(sidebar);

  package_query_view_add_history(view, "");
  package_query_view_add_history(view, "first");
  package_query_view_add_history(view, "second");
  package_query_view_add_history(view, "first");

  auto *first = gtk_list_box_get_row_at_index(view.history_list, 0);
  auto *second = gtk_list_box_get_row_at_index(view.history_list, 1);
  REQUIRE(first != nullptr);
  REQUIRE(second != nullptr);
  CHECK(package_query_view_history_term(first) == "first");
  CHECK(package_query_view_history_term(second) == "second");
  CHECK(gtk_list_box_get_row_at_index(view.history_list, 2) == nullptr);
  CHECK(gtk_list_box_row_get_header(first) != nullptr);
  CHECK(gtk_list_box_row_get_header(second) == nullptr);

  package_query_view_clear_history(view);
  CHECK(gtk_list_box_get_row_at_index(view.history_list, 0) == nullptr);
  package_query_view_add_history(view, "first");
  first = gtk_list_box_get_row_at_index(view.history_list, 0);
  REQUIRE(first != nullptr);
  CHECK(package_query_view_history_term(first) == "first");
  CHECK(gtk_list_box_row_get_header(first) != nullptr);

  g_object_unref(sidebar);
}
