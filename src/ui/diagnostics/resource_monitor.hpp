// -----------------------------------------------------------------------------
// resource_monitor.hpp
// Optional read-only resource monitoring window.
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

// -----------------------------------------------------------------------------
// Show the non-modal resource monitor or present the existing window.
// -----------------------------------------------------------------------------
void resource_monitor_show_window(GtkWindow *parent);

// -----------------------------------------------------------------------------
// Close the monitor if it is open.
// -----------------------------------------------------------------------------
void resource_monitor_close_window();
