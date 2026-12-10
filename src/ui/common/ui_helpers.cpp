// -----------------------------------------------------------------------------
// src/ui/common/ui_helpers.cpp
// Shared UI helpers
// Creates icon buttons, updates status text, and formats common labels.
// -----------------------------------------------------------------------------
#include "ui/common/ui_helpers.hpp"

#include "i18n.hpp"

#include <algorithm>

namespace {

constexpr const char *ICON_BUTTON_IMAGE_KEY = "dnfui-icon-button-image";
constexpr const char *ICON_BUTTON_LABEL_KEY = "dnfui-icon-button-label";
constexpr const char *STATUS_ICON_KEY = "dnfui-status-icon";

static bool
icon_theme_has_icon(const char *icon_name)
{
  if (!icon_name || icon_name[0] == '\0') {
    return false;
  }

  GdkDisplay *display = gdk_display_get_default();
  if (!display) {
    return true;
  }

  GtkIconTheme *theme = gtk_icon_theme_get_for_display(display);
  if (!theme) {
    return true;
  }

  return gtk_icon_theme_has_icon(theme, icon_name);
}

} // namespace

// -----------------------------------------------------------------------------
// Resolve an icon name against the current GTK icon theme.
// -----------------------------------------------------------------------------
const char *
ui_helpers_icon_name_with_fallback(const char *icon_name, const char *fallback_icon_name)
{
  if (icon_theme_has_icon(icon_name)) {
    return icon_name;
  }

  if (fallback_icon_name && fallback_icon_name[0] != '\0') {
    return fallback_icon_name;
  }

  return icon_name;
}

namespace {

constexpr int SEARCH_ROW_SPACING = 7;

struct DnfuiSearchRow {
  GtkWidget parent_instance;
};

struct DnfuiSearchRowClass {
  GtkWidgetClass parent_class;
};

G_DEFINE_TYPE(DnfuiSearchRow, dnfui_search_row, GTK_TYPE_WIDGET)

struct SearchRowWidths {
  int entry_minimum;
  int entry_natural;
  int controls_minimum;
  int controls_natural;
};

// -----------------------------------------------------------------------------
// Use the entry's requested width and the actual translated control widths.
// -----------------------------------------------------------------------------
static SearchRowWidths
search_row_measure_widths(GtkWidget *entry, GtkWidget *controls)
{
  SearchRowWidths widths {};
  gtk_widget_measure(
      entry, GTK_ORIENTATION_HORIZONTAL, -1, &widths.entry_minimum, &widths.entry_natural, nullptr, nullptr);
  gtk_widget_measure(
      controls, GTK_ORIENTATION_HORIZONTAL, -1, &widths.controls_minimum, &widths.controls_natural, nullptr, nullptr);
  return widths;
}

static bool
search_row_is_stacked(const SearchRowWidths &widths, int width)
{
  return width < widths.entry_minimum + SEARCH_ROW_SPACING + widths.controls_natural;
}

static GtkSizeRequestMode
search_row_get_request_mode(GtkWidget *)
{
  return GTK_SIZE_REQUEST_HEIGHT_FOR_WIDTH;
}

// -----------------------------------------------------------------------------
// Request enough height for either one row or two rows at the available width.
// -----------------------------------------------------------------------------
static void
search_row_measure(GtkWidget *widget,
                   GtkOrientation orientation,
                   int for_size,
                   int *minimum,
                   int *natural,
                   int *minimum_baseline,
                   int *natural_baseline)
{
  GtkWidget *entry = gtk_widget_get_first_child(widget);
  GtkWidget *controls = gtk_widget_get_last_child(widget);
  SearchRowWidths widths = search_row_measure_widths(entry, controls);

  *minimum_baseline = -1;
  *natural_baseline = -1;

  if (orientation == GTK_ORIENTATION_HORIZONTAL) {
    *minimum = std::max(widths.entry_minimum, widths.controls_minimum);
    *natural = widths.entry_natural + SEARCH_ROW_SPACING + widths.controls_natural;
    return;
  }

  int width = for_size;
  if (width < 0) {
    width = std::max(widths.entry_minimum, widths.controls_minimum);
  }

  bool stacked = search_row_is_stacked(widths, width);
  int entry_width = stacked ? width : width - SEARCH_ROW_SPACING - widths.controls_natural;
  int controls_width = stacked ? width : widths.controls_natural;

  int entry_minimum = 0;
  int entry_natural = 0;
  int controls_minimum = 0;
  int controls_natural = 0;
  gtk_widget_measure(entry, GTK_ORIENTATION_VERTICAL, entry_width, &entry_minimum, &entry_natural, nullptr, nullptr);
  gtk_widget_measure(
      controls, GTK_ORIENTATION_VERTICAL, controls_width, &controls_minimum, &controls_natural, nullptr, nullptr);

  if (stacked) {
    *minimum = entry_minimum + SEARCH_ROW_SPACING + controls_minimum;
    *natural = entry_natural + SEARCH_ROW_SPACING + controls_natural;
  } else {
    *minimum = std::max(entry_minimum, controls_minimum);
    *natural = std::max(entry_natural, controls_natural);
  }
}

// -----------------------------------------------------------------------------
// Keep both widgets parented while changing their positions during layout.
// -----------------------------------------------------------------------------
static void
search_row_size_allocate(GtkWidget *widget, int width, int height, int)
{
  GtkWidget *entry = gtk_widget_get_first_child(widget);
  GtkWidget *controls = gtk_widget_get_last_child(widget);
  SearchRowWidths widths = search_row_measure_widths(entry, controls);

  GtkAllocation entry_allocation {};
  GtkAllocation controls_allocation {};
  if (search_row_is_stacked(widths, width)) {
    int entry_height = 0;
    gtk_widget_measure(entry, GTK_ORIENTATION_VERTICAL, width, &entry_height, nullptr, nullptr, nullptr);
    entry_allocation = { 0, 0, width, entry_height };
    controls_allocation = {
      0, entry_height + SEARCH_ROW_SPACING, width, std::max(0, height - entry_height - SEARCH_ROW_SPACING)
    };
  } else {
    int entry_width = width - SEARCH_ROW_SPACING - widths.controls_natural;
    bool rtl = gtk_widget_get_direction(widget) == GTK_TEXT_DIR_RTL;
    entry_allocation = { rtl ? widths.controls_natural + SEARCH_ROW_SPACING : 0, 0, entry_width, height };
    controls_allocation = { rtl ? 0 : entry_width + SEARCH_ROW_SPACING, 0, widths.controls_natural, height };
  }

  gtk_widget_size_allocate(entry, &entry_allocation, -1);
  gtk_widget_size_allocate(controls, &controls_allocation, -1);
}

static void
search_row_dispose(GObject *object)
{
  GtkWidget *widget = GTK_WIDGET(object);
  while (GtkWidget *child = gtk_widget_get_first_child(widget)) {
    gtk_widget_unparent(child);
  }
  G_OBJECT_CLASS(dnfui_search_row_parent_class)->dispose(object);
}

static void
dnfui_search_row_class_init(DnfuiSearchRowClass *klass)
{
  G_OBJECT_CLASS(klass)->dispose = search_row_dispose;
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(klass);
  widget_class->get_request_mode = search_row_get_request_mode;
  widget_class->measure = search_row_measure;
  widget_class->size_allocate = search_row_size_allocate;
  gtk_widget_class_set_accessible_role(widget_class, GTK_ACCESSIBLE_ROLE_GROUP);
}

static void
dnfui_search_row_init(DnfuiSearchRow *row)
{
  gtk_widget_set_focusable(GTK_WIDGET(row), FALSE);
}

} // namespace

// -----------------------------------------------------------------------------
// Place the entry above the controls when both no longer fit on one row.
// -----------------------------------------------------------------------------
GtkWidget *
ui_helpers_create_search_row(GtkWidget *entry, GtkWidget *controls)
{
  GtkWidget *row = GTK_WIDGET(g_object_new(dnfui_search_row_get_type(), nullptr));
  gtk_widget_set_parent(entry, row);
  gtk_widget_set_parent(controls, row);
  return row;
}

// -----------------------------------------------------------------------------
// Create a toolbar that wraps whole buttons onto new rows.
// -----------------------------------------------------------------------------
GtkWidget *
ui_helpers_create_button_flow()
{
  GtkWidget *flow = gtk_flow_box_new();
  gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
  gtk_flow_box_set_activate_on_single_click(GTK_FLOW_BOX(flow), FALSE);
  gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flow), 1);
  gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 6);
  gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 7);
  gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 5);
  gtk_widget_set_halign(flow, GTK_ALIGN_START);
  gtk_widget_set_focusable(flow, FALSE);
  gtk_widget_add_css_class(flow, "button-flow");
  return flow;
}

// -----------------------------------------------------------------------------
// Keep the button at its natural size and let it receive keyboard focus directly.
// -----------------------------------------------------------------------------
void
ui_helpers_append_flow_button(GtkFlowBox *flow, GtkWidget *button)
{
  gtk_widget_set_halign(button, GTK_ALIGN_START);
  gtk_widget_set_valign(button, GTK_ALIGN_CENTER);

  GtkWidget *child = gtk_flow_box_child_new();
  gtk_widget_set_focusable(child, FALSE);
  gtk_flow_box_child_set_child(GTK_FLOW_BOX_CHILD(child), button);
  // Let flow box keyboard navigation skip disabled buttons.
  g_object_bind_property(button, "sensitive", child, "sensitive", G_BINDING_SYNC_CREATE);
  gtk_flow_box_append(flow, child);
}

// -----------------------------------------------------------------------------
// Give the scrollbar its own row so it cannot clip the scrolled content.
// -----------------------------------------------------------------------------
GtkWidget *
ui_helpers_create_horizontal_scroller(GtkWidget *child)
{
  GtkWidget *scroller = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
  gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroller), TRUE);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), child);

  GtkAdjustment *adjustment = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(scroller));
  GtkWidget *scrollbar = gtk_scrollbar_new(GTK_ORIENTATION_HORIZONTAL, adjustment);
  gtk_widget_set_visible(scrollbar, FALSE);
  auto update_scrollbar = +[](GtkAdjustment *adjustment, GtkWidget *scrollbar) {
    double content_width = gtk_adjustment_get_upper(adjustment) - gtk_adjustment_get_lower(adjustment);
    gtk_widget_set_visible(scrollbar, content_width > gtk_adjustment_get_page_size(adjustment));
  };
  g_signal_connect_object(adjustment, "changed", G_CALLBACK(update_scrollbar), scrollbar, G_CONNECT_DEFAULT);

  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_box_append(GTK_BOX(box), scroller);
  gtk_box_append(GTK_BOX(box), scrollbar);
  return box;
}

// -----------------------------------------------------------------------------
// Create a button containing an icon and label.
// -----------------------------------------------------------------------------
GtkWidget *
ui_helpers_create_icon_button(const char *icon_name, const char *label, const char *alternate_label)
{
  GtkWidget *button = gtk_button_new();
  ui_helpers_set_icon_button(GTK_BUTTON(button), icon_name, label);

  if (alternate_label) {
    // Reserve room for both labels, including changes to fonts and themes.
    GtkWidget *box = gtk_button_get_child(GTK_BUTTON(button));
    GtkWidget *label_widget = GTK_WIDGET(g_object_get_data(G_OBJECT(button), ICON_BUTTON_LABEL_KEY));
    GtkWidget *stack = gtk_stack_new();
    gtk_stack_set_hhomogeneous(GTK_STACK(stack), TRUE);
    gtk_widget_set_valign(stack, GTK_ALIGN_CENTER);

    g_object_ref(label_widget);
    gtk_box_remove(GTK_BOX(box), label_widget);
    gtk_stack_add_child(GTK_STACK(stack), label_widget);
    g_object_unref(label_widget);
    gtk_stack_add_child(GTK_STACK(stack), gtk_label_new(label));
    gtk_stack_add_child(GTK_STACK(stack), gtk_label_new(alternate_label));
    gtk_stack_set_visible_child(GTK_STACK(stack), label_widget);
    gtk_box_append(GTK_BOX(box), stack);
  }

  return button;
}

// -----------------------------------------------------------------------------
// Create a button with an icon fallback for themes that miss the preferred icon.
// -----------------------------------------------------------------------------
GtkWidget *
ui_helpers_create_icon_button_with_fallback(const char *icon_name, const char *fallback_icon_name, const char *label)
{
  return ui_helpers_create_icon_button(ui_helpers_icon_name_with_fallback(icon_name, fallback_icon_name), label);
}

// -----------------------------------------------------------------------------
// Update the icon and label shown in an existing action button.
// -----------------------------------------------------------------------------
void
ui_helpers_set_icon_button(GtkButton *button, const char *icon_name, const char *label)
{
  if (!button) {
    return;
  }

  GtkWidget *image = GTK_WIDGET(g_object_get_data(G_OBJECT(button), ICON_BUTTON_IMAGE_KEY));
  GtkWidget *label_widget = GTK_WIDGET(g_object_get_data(G_OBJECT(button), ICON_BUTTON_LABEL_KEY));

  if (!image || !label_widget) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_halign(box, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(box, GTK_ALIGN_CENTER);

    image = gtk_image_new();
    gtk_widget_set_valign(image, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(box), image);

    label_widget = gtk_label_new(nullptr);
    gtk_widget_set_valign(label_widget, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(box), label_widget);

    gtk_button_set_child(button, box);
    g_object_set_data(G_OBJECT(button), ICON_BUTTON_IMAGE_KEY, image);
    g_object_set_data(G_OBJECT(button), ICON_BUTTON_LABEL_KEY, label_widget);
  }

  const bool has_icon = icon_name && icon_name[0] != '\0';
  gtk_image_set_from_icon_name(GTK_IMAGE(image), has_icon ? icon_name : nullptr);
  gtk_widget_set_visible(image, has_icon);
  gtk_label_set_text(GTK_LABEL(label_widget), label ? label : "");
}

// -----------------------------------------------------------------------------
// Update the icon and label with a fallback icon.
// -----------------------------------------------------------------------------
void
ui_helpers_set_icon_button_with_fallback(GtkButton *button,
                                         const char *icon_name,
                                         const char *fallback_icon_name,
                                         const char *label)
{
  ui_helpers_set_icon_button(button, ui_helpers_icon_name_with_fallback(icon_name, fallback_icon_name), label);
}

// -----------------------------------------------------------------------------
// Create a status bar with selectable text and a trailing status icon.
// -----------------------------------------------------------------------------
GtkWidget *
ui_helpers_create_status_bar(GtkLabel **status_label)
{
  GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_add_css_class(bar, "status-bar");

  GtkWidget *label = gtk_label_new(_("Ready."));
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_label_set_selectable(GTK_LABEL(label), TRUE);
  gtk_label_set_wrap(GTK_LABEL(label), TRUE);
  gtk_widget_set_hexpand(label, TRUE);
  gtk_box_append(GTK_BOX(bar), label);

  GtkWidget *icon = gtk_image_new();
  gtk_image_set_pixel_size(GTK_IMAGE(icon), 16);
  gtk_widget_set_valign(icon, GTK_ALIGN_CENTER);
  gtk_widget_set_visible(icon, FALSE);
  gtk_box_append(GTK_BOX(bar), icon);
  g_object_set_data(G_OBJECT(label), STATUS_ICON_KEY, icon);

  *status_label = GTK_LABEL(label);
  return bar;
}

// -----------------------------------------------------------------------------
// Update the status text, background and icon together.
// -----------------------------------------------------------------------------
void
ui_helpers_set_status(GtkLabel *label, const std::string &text, const std::string &color)
{
  GtkWidget *widget = gtk_widget_get_parent(GTK_WIDGET(label));
  GtkImage *icon = GTK_IMAGE(g_object_get_data(G_OBJECT(label), STATUS_ICON_KEY));
  gtk_widget_remove_css_class(widget, "status-success");
  gtk_widget_remove_css_class(widget, "status-warning");
  gtk_widget_remove_css_class(widget, "status-error");
  gtk_widget_remove_css_class(widget, "status-working");
  gtk_widget_remove_css_class(widget, "status-neutral");

  const char *icon_name = nullptr;
  if (color == "green") {
    gtk_widget_add_css_class(widget, "status-success");
    icon_name = "object-select-symbolic";
  } else if (color == "yellow") {
    gtk_widget_add_css_class(widget, "status-warning");
    icon_name = "dialog-warning-symbolic";
  } else if (color == "red") {
    gtk_widget_add_css_class(widget, "status-error");
    icon_name = "dialog-error-symbolic";
  } else if (color == "blue") {
    gtk_widget_add_css_class(widget, "status-working");
    icon_name = "dialog-information-symbolic";
  } else if (color == "gray") {
    gtk_widget_add_css_class(widget, "status-neutral");
  }

  gtk_label_set_text(label, text.c_str());
  gtk_image_set_from_icon_name(icon, icon_name);
  gtk_widget_set_visible(GTK_WIDGET(icon), icon_name != nullptr);
}

// -----------------------------------------------------------------------------
// Hide a timing label.
// -----------------------------------------------------------------------------
void
ui_helpers_clear_duration_label(GtkLabel *label)
{
  if (!label) {
    return;
  }

  gtk_label_set_text(label, "");
  gtk_widget_set_visible(GTK_WIDGET(label), FALSE);
}

// -----------------------------------------------------------------------------
// Show elapsed time in a timing label.
// -----------------------------------------------------------------------------
void
ui_helpers_show_duration_label(GtkLabel *label, const char *title, const char *fallback_title, gint64 started_at_us)
{
  if (!label || started_at_us <= 0) {
    return;
  }

  gint64 elapsed_us = g_get_monotonic_time() - started_at_us;
  if (elapsed_us < 0) {
    elapsed_us = 0;
  }

  const double elapsed_seconds = static_cast<double>(elapsed_us) / 1000000.0;
  const char *display_title = title;
  if (!display_title || display_title[0] == '\0') {
    display_title = fallback_title ? fallback_title : "";
  }
  std::string text = dnfui_i18n_format(_("%s: %.1f s"), display_title, elapsed_seconds);
  gtk_label_set_text(label, text.c_str());
  gtk_widget_set_visible(GTK_WIDGET(label), TRUE);
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
