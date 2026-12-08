// -----------------------------------------------------------------------------
// src/ui/transaction/pending_transaction_buttons.cpp
// Render the selected package transaction buttons.
// -----------------------------------------------------------------------------
#include "ui/transaction/pending_transaction_view.hpp"

#include "i18n.hpp"
#include "ui/common/ui_helpers.hpp"
#include "ui/transaction/pending_transaction_action_rows.hpp"

// -----------------------------------------------------------------------------
// Return the label for marking or unmarking an install-side action.
// -----------------------------------------------------------------------------
const char *
pending_transaction_install_action_label(const PendingTransactionSelectionActions &actions)
{
  if (actions.rows.install_is_upgrade) {
    return actions.install_is_pending ? _("Unmark Upgrade") : _("Mark for Upgrade");
  }
  if (actions.rows.install_is_downgrade) {
    return actions.install_is_pending ? _("Unmark Downgrade") : _("Mark for Downgrade");
  }
  return actions.install_is_pending ? _("Unmark Install") : _("Mark for Install");
}

// -----------------------------------------------------------------------------
// Render the labels and icons from the resolved action state.
// -----------------------------------------------------------------------------
void
pending_transaction_update_selection_labels(PendingTransactionWidgets &widgets,
                                            const PendingTransactionSelectionActions &actions)
{
  const char *install_label = pending_transaction_install_action_label(actions);

  // Show only one unmark action, with install taking priority over reinstall and removal.
  const bool reinstall_pending = !actions.install_is_pending && actions.reinstall_is_pending;
  const bool remove_pending = !actions.install_is_pending && !reinstall_pending && actions.remove_is_pending;

  ui_helpers_set_icon_button(
      widgets.install_button, actions.install_is_pending ? "edit-clear-symbolic" : "list-add-symbolic", install_label);
  ui_helpers_set_icon_button(widgets.remove_button,
                             remove_pending ? "edit-clear-symbolic" : "user-trash-symbolic",
                             remove_pending ? _("Unmark Removal") : _("Mark for Removal"));

  if (reinstall_pending) {
    ui_helpers_set_icon_button(widgets.reinstall_button, "edit-clear-symbolic", _("Unmark Reinstall"));
  } else {
    ui_helpers_set_icon_button_with_fallback(
        widgets.reinstall_button, "document-revert-symbolic", "view-refresh-symbolic", _("Mark for Reinstall"));
  }
}

// -----------------------------------------------------------------------------
// EOF
// -----------------------------------------------------------------------------
