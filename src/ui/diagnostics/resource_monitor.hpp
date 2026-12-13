// -----------------------------------------------------------------------------
// resource_monitor.hpp
// Optional read-only resource monitoring window.
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

// Present a single non-modal monitor that remains usable while the main window is busy.
void resource_monitor_show_window(GtkWindow *parent);

// Call during main window destruction because the monitor is an independent window.
void resource_monitor_close_window();
