// -----------------------------------------------------------------------------
// src/ui/common/widgets_internal.hpp
// Internal shared widget helpers
//
// Provides task lifetime and spinner helpers used by UI controllers.
// -----------------------------------------------------------------------------
#pragma once

#include <gtk/gtk.h>

struct MainWindowUiState;
struct PackageQueryView;

// -----------------------------------------------------------------------------
// Create a cancellable that is cancelled when the widget is destroyed.
// -----------------------------------------------------------------------------
GCancellable *widgets_make_task_cancellable_for(GtkWidget *w);
// -----------------------------------------------------------------------------
// Create a task that keeps MainWindowUiState alive until completion handling ends.
// -----------------------------------------------------------------------------
GTask *
widgets_task_new_for_main_window_ui_state(MainWindowUiState *widgets, GCancellable *c, GAsyncReadyCallback callback);
// -----------------------------------------------------------------------------
// Return true when an async widget task should skip completion handling.
// -----------------------------------------------------------------------------
bool widgets_task_should_skip_completion(GTask *task, MainWindowUiState *widgets);
// -----------------------------------------------------------------------------
// Create a slot that reserves space for the spinner while it is hidden.
// -----------------------------------------------------------------------------
GtkWidget *widgets_create_spinner_slot(GtkWidget **spinner);
// -----------------------------------------------------------------------------
// Increment the active task count for a spinner.
// -----------------------------------------------------------------------------
void widgets_spinner_acquire(PackageQueryView &view);
// -----------------------------------------------------------------------------
// Decrement the active task count for a spinner.
// -----------------------------------------------------------------------------
void widgets_spinner_release(PackageQueryView &view);

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
