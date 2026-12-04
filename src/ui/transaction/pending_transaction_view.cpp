// -----------------------------------------------------------------------------
// pending_transaction_view.cpp
// Pending transaction tab helpers
//
// Keeps the Pending Actions tab rendering and small pending action list helpers
// out of the package button controller.
// -----------------------------------------------------------------------------
#include "ui/transaction/pending_transaction_view.hpp"
#include "ui/window/window_action_availability.hpp"

#include "i18n.hpp"
#include "ui/package_query/package_query_controller.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/common/widgets.hpp"
#include "ui/transaction/pending_transaction_state.hpp"

// Button payload used to jump from one pending action back to its package row.
struct PendingJumpButtonData {
  MainWindowUiState *widgets;
  std::string nevra;
  PendingAction::Type action_type;
  bool installonly;
};

// -----------------------------------------------------------------------------
// Free data owned by one pending action jump button.
// -----------------------------------------------------------------------------
static void
pending_jump_button_data_free(gpointer p)
{
  PendingJumpButtonData *d = static_cast<PendingJumpButtonData *>(p);
  delete d;
}

// -----------------------------------------------------------------------------
// Show the current pending count or preview progress in the Apply button.
// -----------------------------------------------------------------------------
void
pending_transaction_update_apply_label(MainWindowUiState *widgets)
{
  if (!widgets || !widgets->transaction_widgets.apply_button) {
    return;
  }

  if (widgets->transaction_state.preview_request_in_progress) {
    ui_helpers_set_icon_button(
        widgets->transaction_widgets.apply_button, "system-run-symbolic", _("Preparing Preview..."));
    return;
  }

  size_t pending_count = widgets->transaction_state.actions.size();
  bool has_pending = pending_count > 0;
  std::string apply_label = _("Apply Transactions");
  if (has_pending) {
    apply_label += " (" + std::to_string(pending_count) + ")";
  }

  ui_helpers_set_icon_button(widgets->transaction_widgets.apply_button, "system-run-symbolic", apply_label.c_str());
}

// -----------------------------------------------------------------------------
// Rebuild the Pending Actions tab from the current pending actions.
// -----------------------------------------------------------------------------
void
pending_transaction_refresh_pending_tab(MainWindowUiState *widgets)
{
  // Remove existing rows.
  while (GtkListBoxRow *row = gtk_list_box_get_row_at_index(widgets->transaction_widgets.pending_list, 0)) {
    gtk_list_box_remove(widgets->transaction_widgets.pending_list, GTK_WIDGET(row));
  }

  // Add one row for each pending action.
  for (const auto &a : widgets->transaction_state.actions) {
    std::string prefix;
    const char *icon_name = nullptr;
    const char *fallback_icon_name = nullptr;
    switch (a.type) {
    case PendingAction::INSTALL:
      prefix = _("Install: ");
      icon_name = "list-add-symbolic";
      fallback_icon_name = "document-new-symbolic";
      break;
    case PendingAction::UPGRADE:
      prefix = _("Upgrade: ");
      icon_name = "software-update-available-symbolic";
      fallback_icon_name = "view-refresh-symbolic";
      break;
    case PendingAction::DOWNGRADE:
      prefix = _("Downgrade: ");
      icon_name = "go-down-symbolic";
      fallback_icon_name = "pan-down-symbolic";
      break;
    case PendingAction::REINSTALL:
      prefix = _("Reinstall: ");
      icon_name = "document-revert-symbolic";
      fallback_icon_name = "view-refresh-symbolic";
      break;
    case PendingAction::REMOVE:
      prefix = _("Remove: ");
      icon_name = "user-trash-symbolic";
      fallback_icon_name = "list-remove-symbolic";
      break;
    }
    std::string line = prefix + a.nevra;
    if (!a.upgrade_name.empty()) {
      line = dnfui_i18n_format(_("Upgrade %s (architecture chosen by DNF)"), a.upgrade_name.c_str());
    }

    GtkWidget *button = ui_helpers_create_icon_button_with_fallback(icon_name, fallback_icon_name, line.c_str());
    gtk_widget_add_css_class(button, "flat");
    gtk_widget_set_hexpand(button, TRUE);
    gtk_widget_set_halign(gtk_button_get_child(GTK_BUTTON(button)), GTK_ALIGN_START);

    PendingJumpButtonData *data = new PendingJumpButtonData { widgets, a.nevra, a.type, a.installonly };
    g_signal_connect_data(
        button,
        "clicked",
        G_CALLBACK(+[](GtkButton *, gpointer user_data) {
          PendingJumpButtonData *data = static_cast<PendingJumpButtonData *>(user_data);
          if (!data) {
            return;
          }

          if (data->widgets) {
            const bool exact_installonly_action = data->action_type == PendingAction::INSTALL && data->installonly;
            package_query_show_exact_package(data->widgets, data->nevra, exact_installonly_action);
          }
        }),
        data,
        +[](gpointer data, GClosure *) { pending_jump_button_data_free(data); },
        GConnectFlags(0));

    gtk_list_box_append(widgets->transaction_widgets.pending_list, button);
  }
  pending_transaction_update_apply_label(widgets);
  window_update_action_availability(widgets);
}

// -----------------------------------------------------------------------------
// Remove one pending action by package ID.
// -----------------------------------------------------------------------------
bool
pending_transaction_remove_action(MainWindowUiState *widgets, const std::string &nevra)
{
  for (size_t i = 0; i < widgets->transaction_state.actions.size(); ++i) {
    if (widgets->transaction_state.actions[i].nevra == nevra) {
      widgets->transaction_state.actions.erase(widgets->transaction_state.actions.begin() + i);
      return true;
    }
  }
  return false;
}

// -----------------------------------------------------------------------------
// Return the pending action type for one package ID.
// -----------------------------------------------------------------------------
bool
pending_transaction_get_action_type(MainWindowUiState *widgets, const std::string &nevra, PendingAction::Type &out_type)
{
  for (const auto &a : widgets->transaction_state.actions) {
    if (a.nevra == nevra) {
      out_type = a.type;
      return true;
    }
  }
  return false;
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
