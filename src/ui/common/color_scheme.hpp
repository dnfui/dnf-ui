// SPDX-License-Identifier: MIT
#pragma once

#include <gtk/gtk.h>

// Follow GNOME's color preference when its settings are available.
// Respect explicit GTK_THEME overrides and leave other desktops alone.
void setup_color_scheme(GtkApplication *app);
