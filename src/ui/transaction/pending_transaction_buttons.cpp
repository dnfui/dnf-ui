// -----------------------------------------------------------------------------
// src/ui/transaction/pending_transaction_buttons.cpp
// Render the selected package transaction buttons.
// -----------------------------------------------------------------------------
#include "ui/transaction/pending_transaction_view.hpp"

#include "i18n.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"

// -----------------------------------------------------------------------------
// Render the labels and icons from the resolved action state.
// -----------------------------------------------------------------------------
static void
update_action_button_labels(PendingTransactionWidgets &widgets, const PendingTransactionSelectionActions &actions)
{
  const char *mark_install = _("Mark for Install");
  const char *unmark_install = _("Unmark Install");
  if (actions.rows.install_is_upgrade) {
    mark_install = _("Mark for Upgrade");
    unmark_install = _("Unmark Upgrade");
  } else if (actions.rows.install_is_downgrade) {
    mark_install = _("Mark for Downgrade");
    unmark_install = _("Unmark Downgrade");
  }

  if (actions.install_is_pending) {
    ui_helpers_set_icon_button(widgets.install_button, "edit-clear-symbolic", unmark_install);
    ui_helpers_set_icon_button(widgets.remove_button, "user-trash-symbolic", _("Mark for Removal"));
    ui_helpers_set_icon_button_with_fallback(
        widgets.reinstall_button, "document-revert-symbolic", "view-refresh-symbolic", _("Mark for Reinstall"));
  } else if (actions.reinstall_is_pending) {
    ui_helpers_set_icon_button(widgets.install_button, "list-add-symbolic", mark_install);
    ui_helpers_set_icon_button(widgets.remove_button, "user-trash-symbolic", _("Mark for Removal"));
    ui_helpers_set_icon_button(widgets.reinstall_button, "edit-clear-symbolic", _("Unmark Reinstall"));
  } else if (actions.remove_is_pending) {
    ui_helpers_set_icon_button(widgets.install_button, "list-add-symbolic", mark_install);
    ui_helpers_set_icon_button(widgets.remove_button, "edit-clear-symbolic", _("Unmark Removal"));
    ui_helpers_set_icon_button_with_fallback(
        widgets.reinstall_button, "document-revert-symbolic", "view-refresh-symbolic", _("Mark for Reinstall"));
  } else {
    ui_helpers_set_icon_button(widgets.install_button, "list-add-symbolic", mark_install);
    ui_helpers_set_icon_button(widgets.remove_button, "user-trash-symbolic", _("Mark for Removal"));
    ui_helpers_set_icon_button_with_fallback(
        widgets.reinstall_button, "document-revert-symbolic", "view-refresh-symbolic", _("Mark for Reinstall"));
  }
}

// -----------------------------------------------------------------------------
// Update the selected package action buttons together.
// -----------------------------------------------------------------------------
void
pending_transaction_update_selection_buttons(PendingTransactionWidgets &widgets,
                                             const PendingTransactionSelectionActions &actions)
{
  gtk_widget_set_sensitive(GTK_WIDGET(widgets.install_button), actions.can_install);
  gtk_widget_set_sensitive(GTK_WIDGET(widgets.remove_button), actions.can_remove);
  gtk_widget_set_sensitive(GTK_WIDGET(widgets.reinstall_button), actions.can_reinstall);
  update_action_button_labels(widgets, actions);
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
