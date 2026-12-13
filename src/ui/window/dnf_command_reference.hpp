// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------
// DNF5 command reference dialog
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

// Show copyable command examples without executing them. Keep only one reference window open.
void dnf_command_reference_show(GtkWindow *parent);
// Call during main window destruction because the reference is an independent window.
void dnf_command_reference_close_window();
