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

// Return a new reference owned by the caller. Cancel it when w is destroyed, if w is supplied.
GCancellable *widgets_make_task_cancellable_for(GtkWidget *w);
// IMPORTANT: Call on the GTK thread so completion returns there.
// MainWindowUiState must already be owned by a std::shared_ptr.
// The returned task owns a reference to the window state until the task is freed, but not to its GTK widgets.
// The caller owns the returned GTask reference.
GTask *
widgets_task_new_for_main_window_ui_state(MainWindowUiState *widgets, GCancellable *c, GAsyncReadyCallback callback);
// IMPORTANT: Do not display results after cancellation or window destruction.
// Callers may still need to finish request bookkeeping when a cancelled task completes.
bool widgets_task_should_skip_completion(GTask *task, MainWindowUiState *widgets);
// Return a container that keeps the spinner's space reserved even when it is hidden.
GtkWidget *widgets_create_spinner_slot(GtkWidget **spinner);
// Acquire once per task and release on completion, including cancellation, while the window is alive.
// Call both functions on the GTK thread. The spinner remains visible until all users release it.
void widgets_spinner_acquire(PackageQueryView &view);
void widgets_spinner_release(PackageQueryView &view);
