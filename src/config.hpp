// -----------------------------------------------------------------------------
// src/config.hpp
// -----------------------------------------------------------------------------
#pragma once

#include <map>
#include <string>
#include <gtk/gtk.h>

// Return an empty map if the configuration file is missing or cannot be opened.
std::map<std::string, std::string> config_load_map();
// Use the default divider position if the saved value is missing or invalid.
int config_load_paned_position();
// IMPORTANT: Replace the entire configuration. Load the existing map before changing individual settings.
// Return false on write failure without replacing the previous file.
bool config_save_map(const std::map<std::string, std::string> &config);
void config_save_paned_position(GtkPaned *paned);
void config_load_window_geometry(GtkWindow *window);
void config_save_window_geometry(GtkWindow *window);
