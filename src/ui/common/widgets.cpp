// -----------------------------------------------------------------------------
// src/ui/common/widgets.cpp
// Shared widget task helpers
//
// Keeps small GTK task lifetime and spinner helpers shared by controller files.
// Repository refresh workflow lives in repository_refresh_controller.cpp.
// -----------------------------------------------------------------------------
#include "ui/common/widgets.hpp"

#include "ui/common/widgets_internal.hpp"

namespace {

constexpr const char *kTaskMainWindowUiStateHoldKey = "dnfui-task-main-window-ui-state-hold";
constexpr const char *kSpinnerIdlePage = "idle";

// -----------------------------------------------------------------------------
// Keep the shared widget state alive while a task can still use it.
// -----------------------------------------------------------------------------
static void
hold_main_window_ui_state_for_task(GTask *task, MainWindowUiState *widgets)
{
  if (!task || !widgets) {
    return;
  }

  auto *held_widgets = new std::shared_ptr<MainWindowUiState>(widgets->shared_from_this());
  g_object_set_data_full(G_OBJECT(task), kTaskMainWindowUiStateHoldKey, held_widgets, [](gpointer p) {
    delete static_cast<std::shared_ptr<MainWindowUiState> *>(p);
  });
}

// -----------------------------------------------------------------------------
// Count active spinner users so one task cannot hide another task's spinner.
// -----------------------------------------------------------------------------
static GQuark
spinner_quark()
{
  static GQuark q = 0;
  if (G_UNLIKELY(q == 0)) {
    q = g_quark_from_static_string("spinner-count");
  }

  return q;
}

}

// -----------------------------------------------------------------------------
// Shared cancellable helper used by background widget tasks.
// -----------------------------------------------------------------------------
GCancellable *
widgets_make_task_cancellable_for(GtkWidget *w)
{
  GCancellable *c = g_cancellable_new();
  if (w) {
    g_signal_connect_object(w, "destroy", G_CALLBACK(g_cancellable_cancel), c, G_CONNECT_SWAPPED);
  }
  return c;
}

// -----------------------------------------------------------------------------
// Create a task that keeps MainWindowUiState alive until its completion callback returns.
// -----------------------------------------------------------------------------
GTask *
widgets_task_new_for_main_window_ui_state(MainWindowUiState *widgets, GCancellable *c, GAsyncReadyCallback callback)
{
  GTask *task = g_task_new(nullptr, c, callback, widgets);
  hold_main_window_ui_state_for_task(task, widgets);
  return task;
}

// -----------------------------------------------------------------------------
// Return true when a task result should not update the window.
// -----------------------------------------------------------------------------
bool
widgets_task_should_skip_completion(GTask *task, MainWindowUiState *widgets)
{
  if (!widgets || widgets->window_state.destroyed) {
    return true;
  }

  GCancellable *c = task ? g_task_get_cancellable(task) : nullptr;
  return c && g_cancellable_is_cancelled(c);
}

// -----------------------------------------------------------------------------
// Create a slot that reserves space for the spinner while it is hidden.
// -----------------------------------------------------------------------------
GtkWidget *
widgets_create_spinner_slot(GtkWidget **spinner)
{
  GtkWidget *slot = gtk_stack_new();
  gtk_stack_add_named(GTK_STACK(slot), gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), kSpinnerIdlePage);
  *spinner = gtk_spinner_new();
  gtk_stack_add_child(GTK_STACK(slot), *spinner);
  return slot;
}

// -----------------------------------------------------------------------------
// Show the spinner for one active task.
// -----------------------------------------------------------------------------
void
widgets_spinner_acquire(GtkSpinner *spinner)
{
  if (!spinner) {
    return;
  }

  GQuark q = spinner_quark();
  int count = GPOINTER_TO_INT(g_object_get_qdata(G_OBJECT(spinner), q));
  count++;
  g_object_set_qdata(G_OBJECT(spinner), q, GINT_TO_POINTER(count));

  if (count == 1) {
    gtk_spinner_start(spinner);
    GtkWidget *widget = GTK_WIDGET(spinner);
    gtk_stack_set_visible_child(GTK_STACK(gtk_widget_get_parent(widget)), widget);
  }
}

// -----------------------------------------------------------------------------
// Release one active task's spinner slot.
// -----------------------------------------------------------------------------
void
widgets_spinner_release(GtkSpinner *spinner)
{
  if (!spinner) {
    return;
  }

  GQuark q = spinner_quark();
  int count = GPOINTER_TO_INT(g_object_get_qdata(G_OBJECT(spinner), q));
  if (count > 0) {
    count--;
    g_object_set_qdata(G_OBJECT(spinner), q, GINT_TO_POINTER(count));
  }

  if (count == 0) {
    gtk_spinner_stop(spinner);
    GtkWidget *slot = gtk_widget_get_parent(GTK_WIDGET(spinner));
    gtk_stack_set_visible_child_name(GTK_STACK(slot), kSpinnerIdlePage);
    g_object_set_qdata(G_OBJECT(spinner), q, nullptr);
  }
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
