// -----------------------------------------------------------------------------
// src/ui/refresh/repository_refresh_controller.hpp
// Repository refresh controller
//
// Owns the Refresh Repositories button workflow and repository rebuild tasks.
// Generic task and spinner helpers stay in widgets_internal.hpp.
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

void repository_refresh_on_button_clicked(GtkButton *, gpointer user_data);
// Call on the GTK thread. Remains true until completion, including while stopping.
bool repository_refresh_is_running();
// Call on the GTK thread. True once cancellation has been requested.
bool repository_refresh_is_stopping();
// Request cancellation from Stop or main window cleanup without waiting for completion.
void repository_refresh_cancel_active();
// Worker callback for rebuilding package data after a transaction, not a forced metadata refresh.
void repository_refresh_on_rebuild_task(GTask *task, gpointer, gpointer, GCancellable *);
