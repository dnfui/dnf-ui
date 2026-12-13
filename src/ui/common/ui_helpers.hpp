// -----------------------------------------------------------------------------
// src/ui/common/ui_helpers.hpp
// Shared UI helper functions
//
// Provides small helpers for common labels, status messages, and action buttons.
// -----------------------------------------------------------------------------
#pragma once

#include <string>

#include <gtk/gtk.h>

// Keep the entry and controls on one row when they fit. Otherwise place the entry above the controls.
GtkWidget *ui_helpers_create_search_row(GtkWidget *entry, GtkWidget *controls);
// Wrap whole buttons onto new rows when the available width is too small.
GtkWidget *ui_helpers_create_button_flow();
// Preserve the button's natural size and keyboard focus behaviour.
void ui_helpers_append_flow_button(GtkFlowBox *flow, GtkWidget *button);
// Use a separate scrollbar row, visible only when the content needs horizontal scrolling.
GtkWidget *ui_helpers_create_horizontal_scroller(GtkWidget *child);
// Reserve enough width for both labels when alternate_label is supplied.
GtkWidget *
ui_helpers_create_icon_button(const char *icon_name, const char *label, const char *alternate_label = nullptr);
GtkWidget *
ui_helpers_create_icon_button_with_fallback(const char *icon_name, const char *fallback_icon_name, const char *label);
// IMPORTANT: Create the icon and label if needed. Do not replace the button's child externally after using this helper.
void ui_helpers_set_icon_button(GtkButton *button, const char *icon_name, const char *label);
void ui_helpers_set_icon_button_with_fallback(GtkButton *button,
                                              const char *icon_name,
                                              const char *fallback_icon_name,
                                              const char *label);
// Return a borrowed name. Prefer icon_name when available or when the theme cannot be checked.
// A supplied fallback is used if the preferred icon is missing, without checking the fallback itself.
const char *ui_helpers_icon_name_with_fallback(const char *icon_name, const char *fallback_icon_name);
// Return the bar and expose its selectable label for later status updates.
GtkWidget *ui_helpers_create_status_bar(GtkLabel **status_label);
// Use the label from ui_helpers_create_status_bar so its parent and associated icon can be updated together.
void ui_helpers_set_status(GtkLabel *label, const std::string &text, const std::string &color);
void ui_helpers_clear_duration_label(GtkLabel *label);
// Pass a start time from g_get_monotonic_time. Leave the label unchanged if the start time is not positive.
void
ui_helpers_show_duration_label(GtkLabel *label, const char *title, const char *fallback_title, gint64 started_at_us);
