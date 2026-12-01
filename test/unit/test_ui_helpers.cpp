// -----------------------------------------------------------------------------
// test_ui_helpers.cpp
// Shared UI helper tests
// -----------------------------------------------------------------------------
#include <catch2/catch_test_macros.hpp>

#include "test_gtk_utils.hpp"
#include "ui/common/ui_helpers.hpp"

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
